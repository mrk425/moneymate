/*
This file handles receipt HTTP requests: it parses the multipart upload into a plain
ReceiptUpload, calls the storage service, and sends downloads with safe headers.
*/

#include "moneymate/ReceiptController.h"

#include "moneymate/Errors.h"
#include "moneymate/ReceiptStorageService.h"

#include <drogon/MultiPart.h>

namespace moneymate
{
    namespace
    {
        std::int64_t requesterId(const drogon::HttpRequestPtr &request)
        {
            return request->attributes()->get<std::int64_t>("user_id");
        }

        // Drogon parses each part's Content-Type into an enum; map back only allowed types.
        std::string contentTypeName(drogon::ContentType type)
        {
            switch (type)
            {
                case drogon::CT_IMAGE_JPG:
                    return "image/jpeg";
                case drogon::CT_IMAGE_PNG:
                    return "image/png";
                case drogon::CT_APPLICATION_PDF:
                    return "application/pdf";
                default:
                    return "";
            }
        }

        ReceiptUpload singleFilePart(const drogon::HttpRequestPtr &request)
        {
            drogon::MultiPartParser parser;
            if (parser.parse(request) != 0)
            {
                throw DomainError(drogon::k400BadRequest, "invalid_multipart",
                                  "Expected a multipart/form-data body");
            }
            const auto &files = parser.getFiles();
            if (files.empty())
                throw DomainError(drogon::k400BadRequest, "missing_file", "A receipt file is required");
            if (files.size() > 1)
            {
                throw DomainError(drogon::k400BadRequest, "too_many_files",
                                  "Upload exactly one receipt file");
            }
            const auto &file = files.front();
            return {file.getItemName(), file.getFileName(), contentTypeName(file.getContentType()),
                    file.fileContent()};
        }
    } // namespace

    void ReceiptController::upload(const drogon::HttpRequestPtr &request,
                                   std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                   std::int64_t group_id,
                                   std::int64_t expense_id)
    {
        try
        {
            const auto file = singleFilePart(request);
            ReceiptStorageService storage(ReceiptStorageService::configuredRoot());
            callback(jsonResponse(storage.upload(requesterId(request), group_id, expense_id, file),
                                  drogon::k201Created));
        }
        catch (const DomainError &error)
        {
            callback(errorResponse(error));
        }
        catch (const std::exception &)
        {
            callback(internalErrorResponse());
        }
    }

    void ReceiptController::download(const drogon::HttpRequestPtr &request,
                                     std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                     std::int64_t group_id,
                                     std::int64_t expense_id)
    {
        try
        {
            ReceiptStorageService storage(ReceiptStorageService::configuredRoot());
            auto receipt = storage.download(requesterId(request), group_id, expense_id);
            auto response = drogon::HttpResponse::newHttpResponse();
            response->setStatusCode(drogon::k200OK);
            response->setContentTypeString(receipt.content_type);
            response->setBody(std::move(receipt.content));
            response->addHeader("Content-Disposition",
                                "attachment; filename=\"" + receipt.download_name + "\"");
            response->addHeader("X-Content-Type-Options", "nosniff");
            response->addHeader("Cache-Control", "private, no-store");
            callback(response);
        }
        catch (const DomainError &error)
        {
            callback(errorResponse(error));
        }
        catch (const std::exception &)
        {
            callback(internalErrorResponse());
        }
    }

} // namespace moneymate
