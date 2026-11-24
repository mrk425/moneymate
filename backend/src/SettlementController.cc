/*
This file handles settlement HTTP requests, including JSON validation, requester lookup,
service calls, created responses, and standardized error handling.
*/

#include "moneymate/SettlementController.h"

#include "moneymate/Errors.h"
#include "moneymate/SettlementProofService.h"
#include "moneymate/SettlementService.h"
#include "moneymate/Validation.h"

#include <drogon/MultiPart.h>

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string>

namespace moneymate
{
    namespace
    {
        std::int64_t positiveQueryParameter(const drogon::HttpRequestPtr &request,
                                            const std::string &name,
                                            std::int64_t fallback)
        {
            const auto &parameters = request->getParameters();
            const auto found = parameters.find(name);
            if (found == parameters.end())
                return fallback;
            try
            {
                std::size_t consumed = 0;
                const auto parsed = std::stoll(found->second, &consumed);
                if (consumed != found->second.size() || parsed < 1)
                    throw std::invalid_argument("invalid");
                return parsed;
            }
            catch (const std::exception &)
            {
                throw DomainError(drogon::k400BadRequest, "invalid_pagination",
                                  name + " must be a positive integer");
            }
        }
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
                throw DomainError(drogon::k400BadRequest, "missing_file", "A proof file is required");
            if (files.size() > 1)
                throw DomainError(drogon::k400BadRequest, "too_many_files",
                                  "Upload exactly one proof file");
            const auto &file = files.front();
            return {file.getItemName(), file.getFileName(), contentTypeName(file.getContentType()),
                    file.fileContent()};
        }
    } // namespace

    void SettlementController::list(const drogon::HttpRequestPtr &request,
                                    std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                    std::int64_t group_id)
    {
        try
        {
            const auto page = positiveQueryParameter(request, "page", 1);
            const auto requested_page_size = positiveQueryParameter(request, "page_size", 50);
            const auto page_size = std::min<std::int64_t>(requested_page_size, 100);
            if (page > std::numeric_limits<std::int64_t>::max() / page_size)
            {
                throw DomainError(drogon::k400BadRequest, "invalid_pagination",
                                  "Pagination offset is too large");
            }
            callback(jsonResponse(
                SettlementService().list(requesterId(request), group_id, page, page_size)));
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

    void SettlementController::create(const drogon::HttpRequestPtr &request,
                                      std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                      std::int64_t group_id)
    {
        try
        {
            const auto json = request->getJsonObject();
            if (!json)
                throw DomainError(drogon::k400BadRequest, "invalid_json", "Expected a JSON object");
            callback(jsonResponse(SettlementService().create(requesterId(request), group_id,
                                                             validateSettlementCreate(*json)),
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

    void SettlementController::uploadProof(
        const drogon::HttpRequestPtr &request,
        std::function<void(const drogon::HttpResponsePtr &)> &&callback,
        std::int64_t group_id,
        std::int64_t settlement_id)
    {
        try
        {
            const auto file = singleFilePart(request);
            SettlementProofService proofs(SettlementProofService::configuredRoot());
            callback(jsonResponse(
                proofs.upload(requesterId(request), group_id, settlement_id, file),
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

    void SettlementController::downloadProof(
        const drogon::HttpRequestPtr &request,
        std::function<void(const drogon::HttpResponsePtr &)> &&callback,
        std::int64_t group_id,
        std::int64_t settlement_id)
    {
        try
        {
            SettlementProofService proofs(SettlementProofService::configuredRoot());
            auto proof = proofs.download(requesterId(request), group_id, settlement_id);
            auto response = drogon::HttpResponse::newHttpResponse();
            response->setStatusCode(drogon::k200OK);
            response->setContentTypeString(proof.content_type);
            response->setBody(std::move(proof.content));
            response->addHeader("Content-Disposition",
                                "attachment; filename=\"" + proof.download_name + "\"");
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
