/*
This file validates and stores receipt files for group expenses and proof files for
settlements (story #21), and reads them back for authorized members. Both kinds of file
follow the same rules and live in the same upload directory.

Safety rules:
- only JPEG, PNG and PDF up to 5 MB, with a matching extension and file signature
- the client's filename is never used as a path; the server picks a random name
- only a bare relative filename is stored in the database, never an absolute path
- files are written to a temporary name, then linked into place without overwriting
- disk and database stay consistent: a failed write or update removes the new file
- downloads re-check membership and refuse anything that is not a plain stored file
*/

#include "moneymate/ReceiptStorageService.h"

#include "moneymate/Errors.h"
#include "moneymate/ExpenseRepository.h"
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
#include <system_error>

namespace moneymate
{
    namespace
    {
        struct ReceiptType {
            const char *content_type;
            const char *stored_extension;
            std::array<const char *, 2> accepted_extensions; // Unused slots are nullptr.
            std::string_view signature;
        };

        const std::array<ReceiptType, 3> &receiptTypes()
        {
            static const std::array<ReceiptType, 3> types{{
                {"image/jpeg", "jpg", {"jpg", "jpeg"}, std::string_view("\xFF\xD8\xFF", 3)},
                {"image/png", "png", {"png", nullptr}, std::string_view("\x89PNG\r\n\x1A\n", 8)},
                {"application/pdf", "pdf", {"pdf", nullptr}, std::string_view("%PDF-", 5)},
            }};
            return types;
        }

        const ReceiptType *typeForContentType(const std::string &content_type)
        {
            for (const auto &type : receiptTypes())
                if (content_type == type.content_type)
                    return &type;
            return nullptr;
        }

        const ReceiptType *typeForStoredExtension(std::string_view extension)
        {
            for (const auto &type : receiptTypes())
                if (extension == type.stored_extension)
                    return &type;
            return nullptr;
        }

        std::string lowercaseExtension(const std::string &filename)
        {
            // Only the final component matters; the rest of the client path is ignored.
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

        // How error messages name the file. Error codes are the same for both kinds.
        struct FileWording {
            const char *noun;   // "receipt"
            const char *plural; // "Receipts"
        };
        constexpr FileWording kReceiptWording{"receipt", "Receipts"};
        constexpr FileWording kProofWording{"proof", "Proof files"};

        const ReceiptType &validateUpload(const ReceiptUpload &upload,
                                          const FileWording &wording = kReceiptWording)
        {
            if (upload.field_name != ReceiptStorageService::kFieldName)
            {
                throw DomainError(drogon::k400BadRequest, "invalid_file_field",
                                  std::string("Upload the ") + wording.noun + " in the 'file' form field");
            }
            if (upload.content.empty())
                throw DomainError(drogon::k400BadRequest, "empty_file",
                                  std::string("The ") + wording.noun + " file is empty");
            if (upload.content.size() > ReceiptStorageService::kMaxReceiptBytes)
            {
                throw DomainError(drogon::k413RequestEntityTooLarge, "receipt_too_large",
                                  std::string(wording.plural) + " must be at most 5 MB");
            }
            const auto *type = typeForContentType(upload.content_type);
            if (!type)
            {
                throw DomainError(drogon::k415UnsupportedMediaType, "unsupported_receipt_type",
                                  std::string(wording.plural) + " must be JPEG, PNG, or PDF");
            }
            const auto extension = lowercaseExtension(upload.filename);
            if (std::none_of(type->accepted_extensions.begin(), type->accepted_extensions.end(),
                             [&](const char *accepted) { return accepted && extension == accepted; }))
            {
                throw DomainError(drogon::k400BadRequest, "receipt_extension_mismatch",
                                  "The file extension does not match its content type");
            }
            if (upload.content.substr(0, type->signature.size()) != type->signature)
            {
                throw DomainError(drogon::k400BadRequest, "receipt_content_mismatch",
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
        // database (for example "../x" or "/etc/passwd") is treated as missing.
        const ReceiptType *typeForStoredName(const std::string &stored_name)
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
                throwErrno("open receipt temporary file");
            std::size_t written = 0;
            while (written < content.size())
            {
                const auto result = ::write(file.get(), content.data() + written,
                                            content.size() - written);
                if (result < 0)
                {
                    if (errno == EINTR)
                        continue;
                    throwErrno("write receipt temporary file");
                }
                written += static_cast<std::size_t>(result);
            }
            if (::fsync(file.get()) != 0)
                throwErrno("sync receipt temporary file");
            if (::close(file.release()) != 0)
                throwErrno("close receipt temporary file");
        }

        void removeQuietly(const std::filesystem::path &path)
        {
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
        }

        std::filesystem::path &defaultRoot()
        {
            static std::filesystem::path root = std::filesystem::absolute("data/uploads/receipts");
            return root;
        }

        Json::Value uploadJson(std::int64_t group_id, std::int64_t expense_id,
                               const ReceiptType &type, std::size_t size)
        {
            Json::Value value(Json::objectValue);
            value["group_id"] = Json::Int64(group_id);
            value["expense_id"] = Json::Int64(expense_id);
            value["content_type"] = type.content_type;
            value["size_bytes"] = Json::UInt64(size);
            return value;
        }

        std::optional<std::string> requireExpense(std::int64_t group_id, std::int64_t expense_id)
        {
            auto receipt_path = ExpenseRepository().findReceiptPath(group_id, expense_id);
            if (!receipt_path)
            {
                throw DomainError(drogon::k404NotFound, "expense_not_found",
                                  "Expense not found in this group");
            }
            return *receipt_path;
        }

        DomainError receiptNotFound()
        {
            return DomainError(drogon::k404NotFound, "receipt_not_found",
                               "This expense has no receipt");
        }

        DomainError proofNotFound()
        {
            return DomainError(drogon::k404NotFound, "proof_not_found", "This settlement has no proof");
        }

        // Writes the content under a fresh generated name and returns that name.
        std::string storeFile(const std::filesystem::path &root,
                              const std::function<std::string()> &name_generator,
                              std::string_view content, const ReceiptType &type)
        {
            std::filesystem::create_directories(root);
            const auto temporary = root / (".upload-" + name_generator() + ".tmp");
            std::string stored_name;
            try
            {
                writeTemporaryFile(temporary, content);
                // link() fails with EEXIST instead of overwriting, so a name collision can never
                // replace another stored file. Retry with a fresh name in that case.
                for (int attempt = 0;; ++attempt)
                {
                    stored_name = name_generator() + "." + type.stored_extension;
                    if (::link(temporary.c_str(), (root / stored_name).c_str()) == 0)
                        break;
                    if (errno != EEXIST || attempt == 4)
                        throwErrno("link receipt file");
                }
            }
            catch (...)
            {
                removeQuietly(temporary);
                throw;
            }
            removeQuietly(temporary);
            return stored_name;
        }

        // Reads a stored file back, or throws `missing` if it isn't a valid stored file.
        ReceiptDownload readStoredFile(const std::filesystem::path &root,
                                       const std::optional<std::string> &stored_path,
                                       const std::string &download_stem, const DomainError &missing)
        {
            if (!stored_path)
                throw missing;
            const auto *type = typeForStoredName(*stored_path);
            if (!type)
                throw missing;

            // The stored name has no directories, and O_NOFOLLOW refuses a symlink at that name,
            // so the opened file is always a real file directly inside the upload root.
            FileDescriptor file(::open((root / *stored_path).c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
            if (file.get() < 0)
                throw missing;
            struct stat info{};
            if (::fstat(file.get(), &info) != 0 || !S_ISREG(info.st_mode) ||
                info.st_size <= 0 ||
                static_cast<std::size_t>(info.st_size) > ReceiptStorageService::kMaxReceiptBytes)
            {
                throw missing;
            }

            ReceiptDownload result{std::string(static_cast<std::size_t>(info.st_size), '\0'),
                                   type->content_type,
                                   download_stem + "." + type->stored_extension};
            std::size_t read_total = 0;
            while (read_total < result.content.size())
            {
                const auto count = ::read(file.get(), result.content.data() + read_total,
                                          result.content.size() - read_total);
                if (count < 0 && errno == EINTR)
                    continue;
                if (count <= 0)
                    throwErrno("read receipt file");
                read_total += static_cast<std::size_t>(count);
            }
            return result;
        }
    } // namespace

    void ReceiptStorageService::configureRoot(const std::filesystem::path &root)
    {
        defaultRoot() = std::filesystem::absolute(root);
    }

    const std::filesystem::path &ReceiptStorageService::configuredRoot()
    {
        return defaultRoot();
    }

    ReceiptStorageService::ReceiptStorageService(std::filesystem::path root,
                                                 std::function<std::string()> name_generator)
        : root_(std::move(root)),
          name_generator_(name_generator ? std::move(name_generator)
                                         : std::function<std::string()>(randomName))
    {
    }

    Json::Value ReceiptStorageService::upload(std::int64_t requester_user_id,
                                              std::int64_t group_id,
                                              std::int64_t expense_id,
                                              const ReceiptUpload &upload) const
    {
        GroupAuthorizationService().requireMember(group_id, requester_user_id);
        const auto previous_path = requireExpense(group_id, expense_id);
        const auto &type = validateUpload(upload);
        const auto stored_name = storeFile(root_, name_generator_, upload.content, type);

        bool updated = false;
        try
        {
            updated = ExpenseRepository().replaceReceiptPath(group_id, expense_id, previous_path,
                                                             stored_name);
        }
        catch (...)
        {
            removeQuietly(root_ / stored_name);
            throw;
        }
        if (!updated)
        {
            removeQuietly(root_ / stored_name);
            throw DomainError(drogon::k409Conflict, "receipt_conflict",
                              "The receipt changed during upload; try again");
        }

        // The old file is no longer referenced. Only remove it if it is a name we generated.
        if (previous_path && typeForStoredName(*previous_path))
            removeQuietly(root_ / *previous_path);
        return uploadJson(group_id, expense_id, type, upload.content.size());
    }

    ReceiptDownload ReceiptStorageService::download(std::int64_t requester_user_id,
                                                    std::int64_t group_id,
                                                    std::int64_t expense_id) const
    {
        GroupAuthorizationService().requireMember(group_id, requester_user_id);
        const auto stored_path = requireExpense(group_id, expense_id);
        return readStoredFile(root_, stored_path, "receipt-" + std::to_string(expense_id),
                              receiptNotFound());
    }

    Json::Value ReceiptStorageService::uploadSettlementProof(std::int64_t requester_user_id,
                                                             std::int64_t group_id,
                                                             std::int64_t settlement_id,
                                                             const ReceiptUpload &upload) const
    {
        GroupAuthorizationService().requireMember(group_id, requester_user_id);
        SettlementRepository settlements;
        const auto settlement = settlements.findProof(group_id, settlement_id);
        if (!settlement)
        {
            throw DomainError(drogon::k404NotFound, "settlement_not_found",
                              "Settlement not found in this group");
        }
        // The person who paid is the one with the transfer screenshot.
        if (settlement->from_user_id != requester_user_id)
        {
            throw DomainError(drogon::k422UnprocessableEntity, "sender_mismatch",
                              "Only the person who paid can attach proof");
        }
        const auto &type = validateUpload(upload, kProofWording);
        const auto stored_name = storeFile(root_, name_generator_, upload.content, type);

        bool updated = false;
        try
        {
            updated = settlements.replaceProofPath(group_id, settlement_id, settlement->proof_path,
                                                   stored_name);
        }
        catch (...)
        {
            removeQuietly(root_ / stored_name);
            throw;
        }
        if (!updated)
        {
            removeQuietly(root_ / stored_name);
            throw DomainError(drogon::k409Conflict, "proof_conflict",
                              "The proof changed during upload; try again");
        }
        if (settlement->proof_path && typeForStoredName(*settlement->proof_path))
            removeQuietly(root_ / *settlement->proof_path);

        Json::Value value(Json::objectValue);
        value["group_id"] = Json::Int64(group_id);
        value["settlement_id"] = Json::Int64(settlement_id);
        value["content_type"] = type.content_type;
        value["size_bytes"] = Json::UInt64(upload.content.size());
        return value;
    }

    ReceiptDownload ReceiptStorageService::downloadSettlementProof(std::int64_t requester_user_id,
                                                                   std::int64_t group_id,
                                                                   std::int64_t settlement_id) const
    {
        GroupAuthorizationService().requireMember(group_id, requester_user_id);
        const auto settlement = SettlementRepository().findProof(group_id, settlement_id);
        if (!settlement)
        {
            throw DomainError(drogon::k404NotFound, "settlement_not_found",
                              "Settlement not found in this group");
        }
        return readStoredFile(root_, settlement->proof_path,
                              "settlement-" + std::to_string(settlement_id) + "-proof", proofNotFound());
    }

} // namespace moneymate
