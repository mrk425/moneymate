#include "moneymate/Database.h"
#include "moneymate/Errors.h"
#include "moneymate/GroupRepository.h"
#include "moneymate/SettlementProofService.h"
#include "moneymate/SettlementService.h"

#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include <unistd.h>

namespace
{
    const std::string kPng = std::string("\x89PNG\r\n\x1A\n", 8) + "png-body";
    const std::string kJpeg = std::string("\xFF\xD8\xFF\xE0", 4) + "jpeg-body";
    const std::string kPdf = "%PDF-1.7\nbody";

    void require(bool condition, const std::string &message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    void insertUser(std::int64_t id)
    {
        moneymate::Database::instance().client()->execSqlSync(
            "INSERT INTO users(id, name, email, username, password_hash, preferences, created_at) "
            "VALUES (?, ?, ?, ?, 'unused', '{}', strftime('%Y-%m-%dT%H:%M:%SZ', 'now'))",
            id, "Person " + std::to_string(id), "user" + std::to_string(id) + "@example.com",
            "person_" + std::to_string(id));
    }

    std::int64_t settle(std::int64_t from_user, std::int64_t to_user, std::int64_t group_id,
                        std::int64_t cents)
    {
        return moneymate::SettlementService()
            .create(from_user, group_id, {from_user, to_user, cents})["id"]
            .asInt64();
    }

    moneymate::ReceiptUpload file(const std::string &filename,
                                  const std::string &content_type,
                                  const std::string &content)
    {
        return {"file", filename, content_type, content};
    }

    void expectError(const std::function<void()> &operation,
                     drogon::HttpStatusCode status,
                     const std::string &code)
    {
        try
        {
            operation();
        }
        catch (const moneymate::DomainError &error)
        {
            require(error.status() == status, "unexpected status for " + code);
            require(error.code() == code, "expected " + code + " but got " + error.code());
            return;
        }
        throw std::runtime_error("expected error was not thrown: " + code);
    }

    void expectFailure(const std::function<void()> &operation, const std::string &message)
    {
        try
        {
            operation();
        }
        catch (const std::exception &)
        {
            return;
        }
        throw std::runtime_error(message);
    }

    std::set<std::string> filesIn(const std::filesystem::path &directory)
    {
        std::set<std::string> names;
        if (std::filesystem::exists(directory))
            for (const auto &entry : std::filesystem::directory_iterator(directory))
                names.insert(entry.path().filename().string());
        return names;
    }

    std::string storedName(std::int64_t settlement_id)
    {
        const auto rows = moneymate::Database::instance().client()->execSqlSync(
            "SELECT stored_name FROM settlement_proofs WHERE settlement_id = ?", settlement_id);
        return rows.empty() ? "<none>" : rows[0]["stored_name"].as<std::string>();
    }

    void setStoredName(std::int64_t settlement_id, const std::string &name)
    {
        moneymate::Database::instance().client()->execSqlSync(
            "UPDATE settlement_proofs SET stored_name = ? WHERE settlement_id = ?",
            name, settlement_id);
    }

    bool isGeneratedName(const std::string &name, const std::string &extension)
    {
        if (name.size() != 33 + extension.size() || name.substr(32) != "." + extension)
            return false;
        return name.find_first_not_of("0123456789abcdef") == 32;
    }

    void writeFile(const std::filesystem::path &path, const std::string &content)
    {
        std::ofstream(path, std::ios::binary) << content;
    }
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-settlement-proofs-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    try
    {
        auto &database = moneymate::Database::instance();
        database.initialize(directory / "test.sqlite3", argv[1]);
        for (std::int64_t id = 1; id <= 4; ++id)
            insertUser(id);

        moneymate::GroupRepository groups;
        const auto group = groups.create("Shared", 1);
        groups.addMember(group.id, 2);
        groups.addMember(group.id, 3);
        const auto other_group = groups.create("Other", 4);

        const moneymate::SettlementService settlements;
        const auto first = settle(1, 2, group.id, 500);
        const auto second = settle(2, 1, group.id, 250);
        const auto elsewhere = settle(4, 4 == 4 ? 4 : 0, other_group.id, 100);
        (void)elsewhere;

        // ---- history ----------------------------------------------------------------
        auto history = settlements.list(3, group.id, 1, 50);
        require(history["items"].size() == 2, "history should list both settlements");
        // Newest first: `second` was inserted after `first`.
        require(history["items"][0]["id"].asInt64() == second &&
                    history["items"][1]["id"].asInt64() == first,
                "history is not newest-first");
        require(history["items"][0]["has_proof"].asBool() == false,
                "a settlement with no proof reports has_proof");
        require(history["page"].asInt64() == 1 && history["page_size"].asInt64() == 50,
                "history omits pagination echo");
        require(settlements.list(3, group.id, 2, 1)["items"].size() == 1,
                "second page should hold one settlement");
        require(settlements.list(3, group.id, 99, 50)["items"].empty(),
                "a page past the end should be empty");
        // A group's history never leaks into another group's.
        require(settlements.list(4, other_group.id, 1, 50)["items"].size() == 1,
                "other group sees the wrong number of settlements");
        expectError([&] { settlements.list(4, group.id, 1, 50); },
                    drogon::k403Forbidden, "not_group_member");

        // ---- proof round trip -------------------------------------------------------
        const auto root = directory / "settlement-proofs";
        const moneymate::SettlementProofService proofs(root);

        const auto uploaded = proofs.upload(1, group.id, first, file("paid.png", "image/png", kPng));
        require(uploaded["content_type"].asString() == "image/png" &&
                    uploaded["size_bytes"].asUInt64() == kPng.size() &&
                    uploaded["settlement_id"].asInt64() == first,
                "upload response is wrong");
        const auto stored = storedName(first);
        require(isGeneratedName(stored, "png"), "stored name is not generated: " + stored);
        require(uploaded.toStyledString().find(root.string()) == std::string::npos,
                "upload response exposes the storage path");

        // Any member may read it, not just the payer.
        auto downloaded = proofs.download(3, group.id, first);
        require(downloaded.content == kPng && downloaded.content_type == "image/png" &&
                    downloaded.download_name == "settlement-" + std::to_string(first) + ".png",
                "downloaded proof is wrong");

        // The history now reports the proof without exposing the file.
        history = settlements.list(2, group.id, 1, 50);
        require(history["items"][1]["id"].asInt64() == first &&
                    history["items"][1]["has_proof"].asBool() == true,
                "history did not pick up the uploaded proof");
        require(history.toStyledString().find(stored) == std::string::npos,
                "history leaks the stored filename");

        // ---- who may do what --------------------------------------------------------
        // Only the member who paid may attach a proof.
        expectError([&] { proofs.upload(2, group.id, first, file("a.png", "image/png", kPng)); },
                    drogon::k403Forbidden, "not_settlement_sender");
        expectError([&] { proofs.upload(3, group.id, first, file("a.png", "image/png", kPng)); },
                    drogon::k403Forbidden, "not_settlement_sender");
        // Non-members are refused before anything else is checked.
        expectError([&] { proofs.upload(4, group.id, first, file("a.png", "image/png", kPng)); },
                    drogon::k403Forbidden, "not_group_member");
        expectError([&] { proofs.download(4, group.id, first); },
                    drogon::k403Forbidden, "not_group_member");
        // A settlement id from another group reads as missing, not as someone else's data.
        expectError([&] { proofs.download(1, group.id, elsewhere); },
                    drogon::k404NotFound, "settlement_not_found");
        expectError([&] { proofs.upload(1, group.id, elsewhere, file("a.png", "image/png", kPng)); },
                    drogon::k404NotFound, "settlement_not_found");
        expectError([&] { proofs.download(1, group.id, 999999); },
                    drogon::k404NotFound, "settlement_not_found");
        // A settlement that has no proof.
        expectError([&] { proofs.download(1, group.id, second); },
                    drogon::k404NotFound, "proof_not_found");

        // ---- replacement ------------------------------------------------------------
        proofs.upload(1, group.id, first, file("scan.PDF", "application/pdf", kPdf));
        const auto replaced = storedName(first);
        require(isGeneratedName(replaced, "pdf") && replaced != stored, "proof was not replaced");
        require(filesIn(root) == std::set<std::string>{replaced},
                "replacement did not remove the old file");
        require(proofs.download(1, group.id, first).content == kPdf, "replacement download is wrong");
        proofs.upload(1, group.id, first, file("photo.jpeg", "image/jpeg", kJpeg));
        require(isGeneratedName(storedName(first), "jpg"), ".jpeg was not stored as .jpg");

        // ---- upload validation ------------------------------------------------------
        auto wrong_field = file("a.png", "image/png", kPng);
        wrong_field.field_name = "proof";
        expectError([&] { proofs.upload(2, group.id, second, wrong_field); },
                    drogon::k400BadRequest, "invalid_file_field");
        expectError([&] { proofs.upload(2, group.id, second, file("a.png", "image/png", "")); },
                    drogon::k400BadRequest, "empty_file");
        const std::string oversized =
            kPng + std::string(moneymate::ReceiptStorageService::kMaxReceiptBytes, 'x');
        expectError([&] { proofs.upload(2, group.id, second, file("a.png", "image/png", oversized)); },
                    drogon::k413RequestEntityTooLarge, "proof_too_large");
        expectError([&] { proofs.upload(2, group.id, second, file("a.gif", "", "GIF89a")); },
                    drogon::k415UnsupportedMediaType, "unsupported_proof_type");
        for (const std::string name : {"a.jpg", "a", "a.", "png", "a.png.exe"})
        {
            expectError([&] { proofs.upload(2, group.id, second, file(name, "image/png", kPng)); },
                        drogon::k400BadRequest, "proof_extension_mismatch");
        }
        expectError([&] { proofs.upload(2, group.id, second, file("a.png", "image/png", kJpeg)); },
                    drogon::k400BadRequest, "proof_content_mismatch");

        // ---- the client filename is never used as a path ----------------------------
        writeFile(directory / "outside.png", "outside");
        for (const std::string name : {"../outside.png", "/etc/outside.png", "..\\..\\outside.png"})
        {
            proofs.upload(2, group.id, second, file(name, "image/png", kPng));
            require(isGeneratedName(storedName(second), "png"),
                    "client filename leaked into the stored name: " + name);
        }
        require(std::filesystem::file_size(directory / "outside.png") == 7,
                "upload wrote outside the proof root");

        // ---- a tampered database name never escapes the root ------------------------
        const auto good_name = storedName(second);
        for (const auto &tampered : std::vector<std::string>{
                 "../outside.png", (directory / "outside.png").string(), "sub/" + good_name,
                 "./" + good_name, good_name + "/", " "})
        {
            setStoredName(second, tampered);
            expectError([&] { proofs.download(2, group.id, second); },
                        drogon::k404NotFound, "proof_not_found");
        }

        // A symlink with a valid-looking name is refused instead of followed.
        writeFile(directory / "secret.png", kPng + "secret");
        const std::string link_name(32, 'd');
        std::filesystem::create_symlink(directory / "secret.png", root / (link_name + ".png"));
        setStoredName(second, link_name + ".png");
        expectError([&] { proofs.download(2, group.id, second); },
                    drogon::k404NotFound, "proof_not_found");
        std::filesystem::remove(root / (link_name + ".png"));
        setStoredName(second, good_name);

        // ---- a name collision never overwrites an existing proof --------------------
        const std::string taken(32, 'a');
        writeFile(root / (taken + ".png"), "existing proof");
        std::deque<std::string> names{std::string(32, 'c'), taken, std::string(32, 'b')};
        const moneymate::SettlementProofService colliding(root, [&]
                                                          {
                                                              auto name = names.front();
                                                              names.pop_front();
                                                              return name;
                                                          });
        colliding.upload(2, group.id, second, file("a.png", "image/png", kPng));
        require(storedName(second) == std::string(32, 'b') + ".png",
                "collision did not retry with a fresh name");
        require(std::filesystem::file_size(root / (taken + ".png")) == 14,
                "collision overwrote an existing file");
        std::filesystem::remove(root / (taken + ".png"));

        // ---- a failed database write leaves no orphan file --------------------------
        const auto before_files = filesIn(root);
        const auto before_name = storedName(second);
        database.client()->execSqlSync(
            "CREATE TRIGGER fail_proof_write BEFORE UPDATE OF stored_name ON settlement_proofs "
            "BEGIN SELECT RAISE(ABORT, 'forced proof failure'); END");
        expectFailure([&] { proofs.upload(2, group.id, second, file("a.png", "image/png", kPng)); },
                      "forced database failure did not fail the upload");
        database.client()->execSqlSync("DROP TRIGGER fail_proof_write");
        require(filesIn(root) == before_files, "failed database write left an orphan file");
        require(storedName(second) == before_name, "failed upload changed the stored name");

        // ---- a failed disk write leaves the stored name unchanged -------------------
        writeFile(directory / "not-a-directory", "x");
        const moneymate::SettlementProofService broken(directory / "not-a-directory");
        expectFailure([&] { broken.upload(2, group.id, second, file("a.png", "image/png", kPng)); },
                      "upload to an unusable directory did not fail");
        require(storedName(second) == before_name, "failed disk write changed the stored name");
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        std::filesystem::remove_all(directory);
        return 1;
    }
    std::filesystem::remove_all(directory);
    return 0;
}
