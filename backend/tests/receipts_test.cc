#include "moneymate/Database.h"
#include "moneymate/Errors.h"
#include "moneymate/ExpenseService.h"
#include "moneymate/GroupRepository.h"
#include "moneymate/ReceiptStorageService.h"

#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>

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

    std::int64_t createExpense(std::int64_t payer, std::int64_t group_id)
    {
        return moneymate::ExpenseService()
            .create(payer, group_id, {"Receipt test", "", 100, payer, {{payer, 100}}})["id"]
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
            require(error.status() == status, "unexpected error status for " + code);
            require(error.code() == code, "unexpected error code: " + error.code());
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

    std::string receiptPath(std::int64_t expense_id)
    {
        const auto rows = moneymate::Database::instance().client()->execSqlSync(
            "SELECT receipt_path FROM expenses WHERE id = ?", expense_id);
        return rows[0]["receipt_path"].isNull() ? "<null>" : rows[0]["receipt_path"].as<std::string>();
    }

    void setReceiptPath(std::int64_t expense_id, const std::string &path)
    {
        moneymate::Database::instance().client()->execSqlSync(
            "UPDATE expenses SET receipt_path = ? WHERE id = ?", path, expense_id);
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

    std::string readFile(const std::filesystem::path &path)
    {
        std::ifstream input(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    }
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-receipts-" + std::to_string(getpid()));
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
        const auto expense = createExpense(1, group.id);
        const auto second_expense = createExpense(2, group.id);
        const auto other_expense = createExpense(4, other_group.id);

        const auto root = directory / "receipts";
        const moneymate::ReceiptStorageService storage(root);

        // Round trip: any member uploads, any member downloads the exact bytes.
        const auto uploaded = storage.upload(2, group.id, expense, file("lunch.png", "image/png", kPng));
        require(uploaded.getMemberNames() ==
                    std::vector<std::string>({"content_type", "expense_id", "group_id", "size_bytes"}),
                "upload response has unexpected fields");
        require(uploaded["content_type"].asString() == "image/png" &&
                    uploaded["size_bytes"].asUInt64() == kPng.size() &&
                    uploaded["expense_id"].asInt64() == expense,
                "upload response is wrong");
        const auto stored = receiptPath(expense);
        require(isGeneratedName(stored, "png"), "stored path is not a generated relative name: " + stored);
        require(uploaded.toStyledString().find(stored) == std::string::npos &&
                    uploaded.toStyledString().find(root.string()) == std::string::npos,
                "upload response exposes the storage path");
        require(filesIn(root) == std::set<std::string>{stored}, "upload left extra files behind");

        auto downloaded = storage.download(3, group.id, expense);
        require(downloaded.content == kPng && downloaded.content_type == "image/png" &&
                    downloaded.download_name == "receipt-" + std::to_string(expense) + ".png",
                "downloaded receipt is wrong");

        // Uploading again replaces the receipt and removes the old file.
        storage.upload(1, group.id, expense, file("scan.PDF", "application/pdf", kPdf));
        const auto replaced = receiptPath(expense);
        require(isGeneratedName(replaced, "pdf") && filesIn(root) == std::set<std::string>{replaced},
                "replacement did not remove the old file");
        downloaded = storage.download(1, group.id, expense);
        require(downloaded.content == kPdf && downloaded.content_type == "application/pdf",
                "replacement download is wrong");
        storage.upload(1, group.id, expense, file("photo.jpeg", "image/jpeg", kJpeg));
        require(isGeneratedName(receiptPath(expense), "jpg"), ".jpeg was not stored as .jpg");

        // Membership and expense/group scoping.
        expectError([&] { storage.upload(4, group.id, expense, file("a.png", "image/png", kPng)); },
                    drogon::k403Forbidden, "not_group_member");
        expectError([&] { storage.download(4, group.id, expense); },
                    drogon::k403Forbidden, "not_group_member");
        expectError([&] { storage.upload(1, group.id, other_expense, file("a.png", "image/png", kPng)); },
                    drogon::k404NotFound, "expense_not_found");
        expectError([&] { storage.download(1, group.id, other_expense); },
                    drogon::k404NotFound, "expense_not_found");
        expectError([&] { storage.download(1, group.id, 999999); },
                    drogon::k404NotFound, "expense_not_found");
        expectError([&] { storage.download(1, 999999, expense); },
                    drogon::k404NotFound, "group_not_found");
        expectError([&] { storage.download(1, group.id, second_expense); },
                    drogon::k404NotFound, "receipt_not_found");

        // Upload validation.
        auto wrong_field = file("a.png", "image/png", kPng);
        wrong_field.field_name = "receipt";
        expectError([&] { storage.upload(1, group.id, second_expense, wrong_field); },
                    drogon::k400BadRequest, "invalid_file_field");
        expectError([&] { storage.upload(1, group.id, second_expense, file("a.png", "image/png", "")); },
                    drogon::k400BadRequest, "empty_file");
        const std::string oversized =
            kPng + std::string(moneymate::ReceiptStorageService::kMaxReceiptBytes, 'x');
        expectError([&] { storage.upload(1, group.id, second_expense, file("a.png", "image/png", oversized)); },
                    drogon::k413RequestEntityTooLarge, "receipt_too_large");
        const std::string exactly_max =
            kPng + std::string(moneymate::ReceiptStorageService::kMaxReceiptBytes - kPng.size(), 'x');
        storage.upload(1, group.id, second_expense, file("max.png", "image/png", exactly_max));
        expectError([&] { storage.upload(1, group.id, second_expense, file("a.gif", "", "GIF89a")); },
                    drogon::k415UnsupportedMediaType, "unsupported_receipt_type");
        expectError([&] { storage.upload(1, group.id, second_expense, file("a.svg", "image/svg+xml", "<svg/>")); },
                    drogon::k415UnsupportedMediaType, "unsupported_receipt_type");
        for (const std::string name : {"a.jpg", "a", "a.", "png", "a.png.exe"})
        {
            expectError([&] { storage.upload(1, group.id, second_expense, file(name, "image/png", kPng)); },
                        drogon::k400BadRequest, "receipt_extension_mismatch");
        }
        expectError([&] { storage.upload(1, group.id, second_expense, file("a.png", "image/png", kJpeg)); },
                    drogon::k400BadRequest, "receipt_content_mismatch");
        expectError([&] { storage.upload(1, group.id, second_expense, file("a.pdf", "application/pdf", "<html>")); },
                    drogon::k400BadRequest, "receipt_content_mismatch");

        // Client filenames are never used as paths.
        writeFile(directory / "outside.png", "outside");
        for (const std::string name : {"../outside.png", "../../outside.png", "/etc/outside.png",
                                       "..%2F..%2Foutside.png", "..\\..\\outside.png",
                                       "%2e%2e/outside.png"})
        {
            storage.upload(1, group.id, second_expense, file(name, "image/png", kPng));
            const auto path = receiptPath(second_expense);
            require(isGeneratedName(path, "png"), "client filename leaked into stored path: " + name);
            require(readFile(directory / "outside.png") == "outside", "upload wrote outside the root");
        }
        for (const auto &name : filesIn(root))
            require(isGeneratedName(name, "png") || isGeneratedName(name, "jpg"),
                    "unexpected file in upload root: " + name);

        // Tampered database paths never escape the upload root.
        const auto good_path = receiptPath(second_expense);
        for (const std::string tampered : {"../outside.png", (directory / "outside.png").string(),
                                           "%2e%2e%2foutside.png", "sub/" + good_path,
                                           "./" + good_path, good_path + "/", ""})
        {
            setReceiptPath(second_expense, tampered);
            expectError([&] { storage.download(1, group.id, second_expense); },
                        drogon::k404NotFound, "receipt_not_found");
        }

        // A symlink with a valid-looking name is refused instead of followed.
        writeFile(directory / "secret.png", kPng + "secret");
        const std::string link_name(32, 'd');
        std::filesystem::create_symlink(directory / "secret.png", root / (link_name + ".png"));
        setReceiptPath(second_expense, link_name + ".png");
        expectError([&] { storage.download(1, group.id, second_expense); },
                    drogon::k404NotFound, "receipt_not_found");
        std::filesystem::remove(root / (link_name + ".png"));
        setReceiptPath(second_expense, good_path);

        // A name collision never overwrites an existing receipt; a fresh name is used.
        const std::string taken(32, 'a');
        writeFile(root / (taken + ".png"), "existing receipt");
        std::deque<std::string> names{std::string(32, 'c'), taken, std::string(32, 'b')};
        const moneymate::ReceiptStorageService colliding(root, [&]
                                                         {
                                                             auto name = names.front();
                                                             names.pop_front();
                                                             return name;
                                                         });
        colliding.upload(1, group.id, second_expense, file("a.png", "image/png", kPng));
        require(receiptPath(second_expense) == std::string(32, 'b') + ".png",
                "collision did not retry with a fresh name");
        require(readFile(root / (taken + ".png")) == "existing receipt", "collision overwrote a file");
        std::filesystem::remove(root / (taken + ".png"));

        // A failed database update leaves no orphan file and keeps the old receipt.
        const auto before_files = filesIn(root);
        const auto before_path = receiptPath(second_expense);
        database.client()->execSqlSync(
            "CREATE TRIGGER fail_receipt_update BEFORE UPDATE OF receipt_path ON expenses "
            "BEGIN SELECT RAISE(ABORT, 'forced receipt failure'); END");
        expectFailure([&] { storage.upload(1, group.id, second_expense, file("a.png", "image/png", kPng)); },
                      "forced database failure did not fail the upload");
        database.client()->execSqlSync("DROP TRIGGER fail_receipt_update");
        require(filesIn(root) == before_files, "failed database update left an orphan file");
        require(receiptPath(second_expense) == before_path, "failed upload changed receipt_path");

        // A failed disk write leaves receipt_path unchanged.
        writeFile(directory / "not-a-directory", "x");
        const moneymate::ReceiptStorageService broken(directory / "not-a-directory");
        expectFailure([&] { broken.upload(1, group.id, second_expense, file("a.png", "image/png", kPng)); },
                      "upload to an unusable directory did not fail");
        require(receiptPath(second_expense) == before_path, "failed disk write changed receipt_path");

        // A concurrent change between reading and updating receipt_path is detected.
        int calls = 0;
        const moneymate::ReceiptStorageService racing(root, [&]
                                                      {
                                                          if (++calls == 2)
                                                              setReceiptPath(second_expense, std::string(32, 'e') + ".png");
                                                          return std::string(32, calls == 1 ? '1' : '2');
                                                      });
        expectError([&] { racing.upload(1, group.id, second_expense, file("a.png", "image/png", kPng)); },
                    drogon::k409Conflict, "receipt_conflict");
        require(filesIn(root) == before_files, "conflicting upload left an orphan file");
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
