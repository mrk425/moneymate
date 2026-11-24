/*
This file validates and stores the optional proof photo attached to a settlement, and reads
it back for group members (story #21).

Safety rules, matching the receipt storage service:
- only JPEG, PNG and PDF up to 5 MB, with a matching extension and file signature
- the client's filename is never used as a path; the server picks a random name
- only a bare relative filename is stored in the database, never an absolute path
- files are written to a temporary name, then linked into place without overwriting
- a failed database write removes the new file, so disk and database stay consistent
- downloads re-check membership and refuse anything that is not a plain stored file

Who may do what:
- only the settlement's sender may attach a proof, since they are the one who paid
- any group member may read it, because the balance it explains is shared
*/

#include "moneymate/SettlementProofService.h"

#include "moneymate/Errors.h"
#include "moneymate/GroupAuthorizationService.h"
#include "moneymate/SettlementRepository.h"

#include <openssl/rand.h>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <system_error>

namespace moneymate
{
    namespace
    {
        struct ProofType {
            const char *content_type;
            const char *stored_extension;
            std::array<const char *, 2> accepted_extensions; // Unused slots are nullptr.
            std::string_view signature;
        };

        const std::array<ProofType, 3> &proofTypes()
        {
            static const std::array<ProofType, 3> types{{
                {"image/jpeg", "jpg", {"jpg", "jpeg"}, std::string_view("\xFF\xD8\xFF", 3)},
                {"image/png", "png", {"png", nullptr}, std::string_view("\x89PNG\r\n\x1A\n", 8)},
                {"application/pdf", "pdf", {"pdf", nullptr}, std::string_view("%PDF-", 5)},
            }};
            return types;
        }

        const ProofType *typeForContentType(const std::string &content_type)
        {
            for (const auto &type : proofTypes())
                if (content_type == type.content_type)
                    return &type;
            return nullptr;
        }

        const ProofType *typeForStoredExtension(std::string_view extension)
        {
            for (const auto &type : proofTypes())
                if (extension == type.stored_extension)
                    return &type;
            return nullptr;
        }

        std::string lowercaseExtension(const std::string &filename)
        {
            const auto slash = filename.find_last_of("/\\");
            const auto base = slash == std::string::npos ? filename : filename.substr(slash + 1);
            const auto dot = base.rfind('.');
            if (dot == std::string::npos || dot + 1 == base.size())
                return "";
            auto extension = base.substr(dot + 1);
            std::transform(extension.begin(), extension.end(), extension.begin(),
                           [](unsigned char character)
                           { return static_cast<char>(std::tolower(character)); });
            return extension;
        }

        const ProofType &validateUpload(const ReceiptUpload &upload)
        {
            if (upload.field_name != ReceiptStorageService::kFieldName)
            {
                throw DomainError(drogon::k400BadRequest, "invalid_file_field",
                                  "Upload the proof in the 'file' form field");
            }
            if (upload.content.empty())
                throw DomainError(drogon::k400BadRequest, "empty_file", "The proof file is empty");
            if (upload.content.size() > ReceiptStorageService::kMaxReceiptBytes)
            {
                throw DomainError(drogon::k413RequestEntityTooLarge, "proof_too_large",
                                  "Proof photos must be at most 5 MB");
            }
            const auto *type = typeForContentType(upload.content_type);
            if (!type)
            {
                throw DomainError(drogon::k415UnsupportedMediaType, "unsupported_proof_type",
                                  "Proof photos must be JPEG, PNG, or PDF");
            }
            const auto extension = lowercaseExtension(upload.filename);
            if (std::none_of(type->accepted_extensions.begin(), type->accepted_extensions.end(),
                             [&](const char *accepted) { return accepted && extension == accepted; }))
            {
                throw DomainError(drogon::k400BadRequest, "proof_extension_mismatch",
                                  "The file extension does not match its content type");
            }
            if (upload.content.substr(0, type->signature.size()) != type->signature)
            {
                throw DomainError(drogon::k400BadRequest, "proof_content_mismatch",
                                  "The file content does not match its content type");
            }
            return *type;
        }

        std::string randomName()
        {
            std::array<unsigned char, 16> bytes{};
            if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1)
                throw std::runtime_error("secure random generation failed");
            static constexpr char hex[] = "0123456789abcdef";
            std::string name;
            name.reserve(bytes.size() * 2);
            for (const auto byte : bytes)
            {
                name.push_back(hex[byte >> 4]);
                name.push_back(hex[byte & 0x0F]);
            }
            return name;
        }

        // Stored names are always <32 lowercase hex>.<jpg|png|pdf>. Anything else in the
        // database is treated as missing rather than opened.
        const ProofType *typeForStoredName(const std::string &stored_name)
        {
            const auto dot = stored_name.find('.');
            if (dot != 32)
                return nullptr;
            const bool hex_stem = std::all_of(stored_name.begin(), stored_name.begin() + 32,
                                              [](char character)
                                              {
                                                  return (character >= '0' && character <= '9') ||
                                                         (character >= 'a' && character <= 'f');
                                              });
            if (!hex_stem)
                return nullptr;
            return typeForStoredExtension(std::string_view(stored_name).substr(dot + 1));
        }

        class FileDescriptor
        {
          public:
            explicit FileDescriptor(int fd) : fd_(fd) {}
            FileDescriptor(const FileDescriptor &) = delete;
            FileDescriptor &operator=(const FileDescriptor &) = delete;
            ~FileDescriptor()
            {
                if (fd_ >= 0)
                    ::close(fd_);
            }
            int get() const { return fd_; }
            int release()
            {
                const auto fd = fd_;
                fd_ = -1;
                return fd;
            }

          private:
            int fd_;
        };

        [[noreturn]] void throwErrno(const char *operation)
        {
            throw std::system_error(errno, std::generic_category(), operation);
        }

        void writeTemporaryFile(const std::filesystem::path &path, std::string_view content)
        {
            FileDescriptor file(::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600));
            if (file.get() < 0)
                throwErrno("open proof temporary file");
            std::size_t written = 0;
            while (written < content.size())
            {
                const auto result = ::write(file.get(), content.data() + written,
                                            content.size() - written);
                if (result < 0)
                {
                    if (errno == EINTR)
                        continue;
                    throwErrno("write proof temporary file");
                }
                written += static_cast<std::size_t>(result);
            }
            if (::fsync(file.get()) != 0)
                throwErrno("sync proof temporary file");
            if (::close(file.release()) != 0)
                throwErrno("close proof temporary file");
        }

        void removeQuietly(const std::filesystem::path &path)
        {
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
        }

        std::filesystem::path &defaultRoot()
        {
            static std::filesystem::path root =
                std::filesystem::absolute("data/uploads/settlement-proofs");
            return root;
        }

        DomainError proofNotFound()
        {
            return DomainError(drogon::k404NotFound, "proof_not_found",
                               "This settlement has no proof photo");
        }

        // Shared by both endpoints: the settlement must exist in this group, and the caller
        // must be a member of it.
        SettlementProofOwner requireSettlement(std::int64_t requester_user_id,
                                               std::int64_t group_id,
                                               std::int64_t settlement_id)
        {
            GroupAuthorizationService().requireMember(group_id, requester_user_id);
            auto owner = SettlementRepository().findProofOwner(group_id, settlement_id);
            if (!owner)
            {
                throw DomainError(drogon::k404NotFound, "settlement_not_found",
                                  "Settlement not found in this group");
            }
            return *owner;
        }
    } // namespace

    void SettlementProofService::configureRoot(const std::filesystem::path &root)
    {
        defaultRoot() = std::filesystem::absolute(root);
    }

    const std::filesystem::path &SettlementProofService::configuredRoot()
    {
        return defaultRoot();
    }

    SettlementProofService::SettlementProofService(std::filesystem::path root,
                                                   std::function<std::string()> name_generator)
        : root_(std::move(root)),
          name_generator_(name_generator ? std::move(name_generator)
                                         : std::function<std::string()>(randomName))
    {
    }

    Json::Value SettlementProofService::upload(std::int64_t requester_user_id,
                                               std::int64_t group_id,
                                               std::int64_t settlement_id,
                                               const ReceiptUpload &upload) const
    {
        const auto owner = requireSettlement(requester_user_id, group_id, settlement_id);
        if (owner.from_user_id != requester_user_id)
        {
            throw DomainError(drogon::k403Forbidden, "not_settlement_sender",
                              "Only the member who paid can attach proof of a settlement");
        }
        const auto &type = validateUpload(upload);

        std::filesystem::create_directories(root_);
        const auto temporary = root_ / (".upload-" + name_generator_() + ".tmp");
        std::string stored_name;
        try
        {
            writeTemporaryFile(temporary, upload.content);
            // link() fails with EEXIST instead of overwriting, so a name collision can never
            // replace another settlement's proof. Retry with a fresh name in that case.
            for (int attempt = 0;; ++attempt)
            {
                stored_name = name_generator_() + "." + type.stored_extension;
                if (::link(temporary.c_str(), (root_ / stored_name).c_str()) == 0)
                    break;
                if (errno != EEXIST || attempt == 4)
                    throwErrno("link proof file");
            }
        }
        catch (...)
        {
            removeQuietly(temporary);
            throw;
        }
        removeQuietly(temporary);

        std::optional<std::string> replaced;
        try
        {
            replaced = SettlementRepository().replaceProof(
                settlement_id, stored_name, type.content_type,
                static_cast<std::int64_t>(upload.content.size()), requester_user_id);
        }
        catch (...)
        {
            removeQuietly(root_ / stored_name);
            throw;
        }

        // The replaced file is no longer referenced. Only remove it if it is a name we generated.
        if (replaced && typeForStoredName(*replaced))
            removeQuietly(root_ / *replaced);

        Json::Value value(Json::objectValue);
        value["group_id"] = Json::Int64(group_id);
        value["settlement_id"] = Json::Int64(settlement_id);
        value["content_type"] = type.content_type;
        value["size_bytes"] = Json::UInt64(upload.content.size());
        return value;
    }

    ReceiptDownload SettlementProofService::download(std::int64_t requester_user_id,
                                                     std::int64_t group_id,
                                                     std::int64_t settlement_id) const
    {
        requireSettlement(requester_user_id, group_id, settlement_id);
        const auto proof = SettlementRepository().findProof(group_id, settlement_id);
        if (!proof)
            throw proofNotFound();
        const auto *type = typeForStoredName(proof->stored_name);
        if (!type)
            throw proofNotFound();

        // The stored name has no directories, and O_NOFOLLOW refuses a symlink at that name,
        // so the opened file is always a real file directly inside the proof root.
        FileDescriptor file(
            ::open((root_ / proof->stored_name).c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
        if (file.get() < 0)
            throw proofNotFound();
        struct stat info{};
        if (::fstat(file.get(), &info) != 0 || !S_ISREG(info.st_mode) || info.st_size <= 0 ||
            static_cast<std::size_t>(info.st_size) > ReceiptStorageService::kMaxReceiptBytes)
        {
            throw proofNotFound();
        }

        ReceiptDownload result{std::string(static_cast<std::size_t>(info.st_size), '\0'),
                               type->content_type,
                               "settlement-" + std::to_string(settlement_id) + "." +
                                   type->stored_extension};
        std::size_t read_total = 0;
        while (read_total < result.content.size())
        {
            const auto count = ::read(file.get(), result.content.data() + read_total,
                                      result.content.size() - read_total);
            if (count < 0 && errno == EINTR)
                continue;
            if (count <= 0)
                throwErrno("read proof file");
            read_total += static_cast<std::size_t>(count);
        }
        return result;
    }

} // namespace moneymate
