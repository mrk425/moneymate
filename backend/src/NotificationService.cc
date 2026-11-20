#include "moneymate/NotificationService.h"

#include "moneymate/Errors.h"
#include "moneymate/NotificationRepository.h"

#include <trantor/utils/Logger.h>

namespace moneymate {
namespace {

Json::Value notificationJson(const NotificationRecord& record) {
    Json::Value value(Json::objectValue);
    value["id"] = Json::Int64(record.id);
    value["type"] = record.type;
    value["message"] = record.message;
    value["is_read"] = record.is_read;
    value["created_at"] = record.created_at;
    return value;
}

}  // namespace

Json::Value NotificationService::createForUser(
    std::int64_t user_id,
    const std::string& type,
    const std::string& message,
    const std::optional<std::string>& dedupe_key) const {
    const auto record = NotificationRepository().create(user_id, type, message, dedupe_key);
    LOG_INFO << "notification.created user_id=" << user_id << " notification_id=" << record.id
             << " type=" << type;
    return notificationJson(record);
}

Json::Value NotificationService::list(std::int64_t user_id,
                                      std::int64_t page,
                                      std::int64_t page_size) const {
    Json::Value result(Json::objectValue);
    result["items"] = Json::Value(Json::arrayValue);
    for (const auto& record : NotificationRepository().listForUser(user_id, page, page_size)) {
        result["items"].append(notificationJson(record));
    }
    result["page"] = Json::Int64(page);
    result["page_size"] = Json::Int64(page_size);
    return result;
}

Json::Value NotificationService::markRead(std::int64_t user_id,
                                          std::int64_t notification_id) const {
    const auto record = NotificationRepository().markRead(user_id, notification_id);
    if (!record) {
        throw DomainError(drogon::k404NotFound, "notification_not_found", "Notification not found");
    }
    return notificationJson(*record);
}

}  // namespace moneymate
