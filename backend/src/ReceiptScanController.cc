/*
This file handles receipt scanning: it saves the uploaded photo to a scratch file, asks
the PaddleOCR worker for text boxes (retrying once after 1 s), turns them into lines and
items, and always deletes the scratch file afterwards. Nothing is stored in the database.
*/

#include "moneymate/ReceiptScanController.h"

#include "moneymate/Errors.h"
#include "moneymate/OcrWorker.h"
#include "moneymate/ReceiptParser.h"

#include <drogon/MultiPart.h>
#include <drogon/drogon.h>
#include <drogon/utils/Utilities.h>
#include <json/json.h>
#include <trantor/utils/Logger.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <fstream>
#include <memory>
#include <mutex>

namespace moneymate
{
    namespace
    {
        const char *kUnavailableMessage =
            "Receipt scanning is temporarily unavailable (the scanner is under heavy load). "
            "Please try again in a moment, or add items manually below.";

        std::mutex &scanDirMutex()
        {
            static std::mutex mutex;
            return mutex;
        }
        std::filesystem::path &scanDir()
        {
            static std::filesystem::path dir = std::filesystem::absolute("data/uploads/scans");
            return dir;
        }

        using Callback = std::function<void(const drogon::HttpResponsePtr &)>;

        std::string lowercase(std::string text)
        {
            std::transform(text.begin(), text.end(), text.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return text;
        }

        // Extension of the client's file name, e.g. ".jpg"; empty if it has none or it
        // contains anything other than letters and digits.
        std::string originalExtension(const std::string &filename)
        {
            const auto extension = std::filesystem::path(filename).extension().string();
            if (extension.size() < 2 || extension.size() > 10)
                return "";
            const bool safe = std::all_of(extension.begin() + 1, extension.end(),
                                          [](unsigned char c) { return std::isalnum(c) != 0; });
            return safe ? extension : "";
        }

        bool isImageContentType(drogon::ContentType type)
        {
            switch (type)
            {
                case drogon::CT_IMAGE_PNG:
                case drogon::CT_IMAGE_JPG:
                case drogon::CT_IMAGE_GIF:
                case drogon::CT_IMAGE_XICON:
                case drogon::CT_IMAGE_ICNS:
                case drogon::CT_IMAGE_BMP:
                case drogon::CT_IMAGE_WEBP:
                case drogon::CT_IMAGE_AVIF:
                case drogon::CT_IMAGE_SVG_XML:
                case drogon::CT_IMAGE_APNG:
                case drogon::CT_IMAGE_TIFF:
                case drogon::CT_IMAGE_JP2:
                case drogon::CT_IMAGE_X_MNG:
                case drogon::CT_IMAGE_X_TGA:
                    return true;
                default:
                    return false;
            }
        }

        bool isAcceptedImage(const drogon::HttpFile &file)
        {
            const auto extension = lowercase(originalExtension(file.getFileName()));
            return isImageContentType(file.getContentType()) || extension == ".jpg" ||
                   extension == ".jpeg" || extension == ".png" || extension == ".webp";
        }

        // jsoncpp's default 17 significant digits print 4.99 as 4.9900000000000002.
        drogon::HttpResponsePtr scanResponse(const std::vector<ReceiptItem> &items, const std::string &raw_text)
        {
            Json::Value body(Json::objectValue);
            body["items"] = Json::Value(Json::arrayValue);
            for (const auto &item : items)
            {
                Json::Value entry(Json::objectValue);
                entry["name"] = item.name;
                entry["price"] = item.price;
                entry["unit_note"] = item.unit_note ? Json::Value(*item.unit_note) : Json::Value(Json::nullValue);
                body["items"].append(entry);
            }
            body["raw_text"] = raw_text;

            Json::StreamWriterBuilder builder;
            builder["indentation"] = "";
            builder.settings_["precision"] = 15;
            auto response = drogon::HttpResponse::newHttpResponse();
            response->setStatusCode(drogon::k200OK);
            response->setContentTypeCode(drogon::CT_APPLICATION_JSON);
            response->setBody(Json::writeString(builder, body));
            return response;
        }

        void removeScratch(const std::filesystem::path &path)
        {
            std::error_code error;
            std::filesystem::remove(path, error);
            if (error)
                LOG_WARN << "Could not delete scanned receipt " << path << ": " << error.message();
        }

        // Deletes the scratch file (whatever the outcome), then responds. OCR is finished
        // by now, and deleting first means no file outlives the response.
        void finish(const Callback &callback, const std::filesystem::path &path, const drogon::HttpResponsePtr &response)
        {
            removeScratch(path);
            callback(response);
        }

        void runScan(std::shared_ptr<Callback> callback, std::filesystem::path path, bool is_retry)
        {
            OcrWorker::extract(path.string(), [callback, path, is_retry](auto boxes, std::string error) {
                if (boxes)
                {
                    const auto raw_text = buildLinesFromBoxes(*boxes);
                    finish(*callback, path, scanResponse(parseReceiptItems(raw_text), raw_text));
                    return;
                }
                LOG_WARN << "Receipt scan " << (is_retry ? "retry" : "attempt") << " failed: " << error;
                if (is_retry)
                {
                    finish(*callback, path,
                           errorResponse(drogon::k503ServiceUnavailable, "scanner_unavailable", kUnavailableMessage));
                    return;
                }
                // Wait (without blocking a thread) so a crashed worker can respawn, then retry once.
                drogon::app().getLoop()->runAfter(ReceiptScanController::kRetryDelaySeconds,
                                                  [callback, path] { runScan(callback, path, true); });
            });
        }
    } // namespace

    void ReceiptScanController::configureScanDir(const std::filesystem::path &dir)
    {
        std::lock_guard lock(scanDirMutex());
        scanDir() = std::filesystem::absolute(dir);
    }

    void ReceiptScanController::scan(const drogon::HttpRequestPtr &request, Callback &&callback)
    {
        std::filesystem::path path;
        try
        {
            drogon::MultiPartParser parser;
            if (parser.parse(request) != 0)
                throw DomainError(drogon::k400BadRequest, "invalid_multipart", "Expected a multipart/form-data body");

            const drogon::HttpFile *image = nullptr;
            for (const auto &file : parser.getFiles())
            {
                if (file.getItemName() != "image")
                    continue;
                if (image)
                    throw DomainError(drogon::k400BadRequest, "too_many_files", "Upload exactly one receipt image");
                image = &file;
            }
            if (!image)
                throw DomainError(drogon::k400BadRequest, "missing_image", "A receipt image is required");
            if (!isAcceptedImage(*image))
            {
                throw DomainError(drogon::k400BadRequest, "invalid_image_type",
                                  "Only image files (JPEG, PNG or WebP) can be scanned");
            }
            if (image->fileLength() > kMaxImageBytes)
                throw DomainError(drogon::k413RequestEntityTooLarge, "image_too_large",
                                  "Receipt images must be 5 MB or smaller");

            const auto attributes = request->attributes();
            const std::string owner = attributes->find("user_id")
                                          ? std::to_string(attributes->get<std::int64_t>("user_id"))
                                          : "anon";
            const auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(
                                    std::chrono::system_clock::now().time_since_epoch())
                                    .count();
            {
                std::lock_guard lock(scanDirMutex());
                path = scanDir() / (owner + "-" + std::to_string(millis) + "-" + drogon::utils::getUuid() +
                                    originalExtension(image->getFileName()));
            }

            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            const auto content = image->fileContent();
            out.write(content.data(), static_cast<std::streamsize>(content.size()));
            out.close();
            if (!out)
                throw std::runtime_error("could not write scan upload");
        }
        catch (const DomainError &error)
        {
            if (!path.empty())
                removeScratch(path);
            callback(errorResponse(error));
            return;
        }
        catch (const std::exception &error)
        {
            LOG_ERROR << "Receipt scan upload failed: " << error.what();
            if (!path.empty())
                removeScratch(path);
            callback(internalErrorResponse());
            return;
        }

        runScan(std::make_shared<Callback>(std::move(callback)), path, false);
    }

} // namespace moneymate
