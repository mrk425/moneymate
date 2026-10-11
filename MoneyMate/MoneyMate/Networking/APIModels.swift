//
//  APIModels.swift
//  MoneyMate
//
//  Wire types for the C++ backend (backend/src). Field names mirror the JSON
//  the server produces in UserRepository.cc (publicUser) and AuthService.cc (session).
//  CodingKeys are explicit on purpose: the backend uses snake_case and a
//  blanket key strategy would mangle names like `faceIDLock`.
//

import Foundation

/// The user object returned by register, login, and GET/PUT /api/v1/profile.
struct APIUser: Codable, Equatable, Identifiable {
    let id: Int64
    let name: String
    let email: String
    let preferences: UserPreferences
    let createdAt: String

    enum CodingKeys: String, CodingKey {
        case id, name, email, preferences
        case createdAt = "created_at"
    }
}

/// Response of POST /api/v1/auth/register and /api/v1/auth/login.
struct AuthSession: Decodable {
    let token: String
    let tokenType: String
    let expiresInSeconds: Int
    let user: APIUser

    enum CodingKeys: String, CodingKey {
        case token, user
        case tokenType = "token_type"
        case expiresInSeconds = "expires_in_seconds"
    }
}

/// App settings stored in the backend's free-form `preferences` JSON object.
/// New accounts start with `{}`, so every field falls back to a default,
/// and a missing or wrongly typed value never fails the whole decode.
struct UserPreferences: Codable, Equatable {
    static let monthStartDays = 1...28

    var currency = "USD"
    var monthStartDay = 1
    var budgetAlerts = true
    var weeklySummary = false
    var billReminders = true
    var faceIDLock = false

    enum CodingKeys: String, CodingKey {
        case currency
        case monthStartDay = "month_start_day"
        case budgetAlerts = "budget_alerts"
        case weeklySummary = "weekly_summary"
        case billReminders = "bill_reminders"
        case faceIDLock = "face_id_lock"
    }

    init() {}

    init(from decoder: Decoder) throws {
        let container = try decoder.container(keyedBy: CodingKeys.self)
        let defaults = UserPreferences()
        currency = (try? container.decodeIfPresent(String.self, forKey: .currency)) ?? defaults.currency
        let day = (try? container.decodeIfPresent(Int.self, forKey: .monthStartDay)) ?? defaults.monthStartDay
        monthStartDay = Self.monthStartDays.contains(day) ? day : defaults.monthStartDay
        budgetAlerts = (try? container.decodeIfPresent(Bool.self, forKey: .budgetAlerts)) ?? defaults.budgetAlerts
        weeklySummary = (try? container.decodeIfPresent(Bool.self, forKey: .weeklySummary)) ?? defaults.weeklySummary
        billReminders = (try? container.decodeIfPresent(Bool.self, forKey: .billReminders)) ?? defaults.billReminders
        faceIDLock = (try? container.decodeIfPresent(Bool.self, forKey: .faceIDLock)) ?? defaults.faceIDLock
    }
}

// MARK: - Request bodies
// The backend rejects unknown fields (Validation.cc requireOnlyFields), so these
// contain exactly the accepted keys. Optional properties are omitted when nil.

struct RegisterRequest: Encodable {
    let name: String
    let email: String
    let password: String
}

struct LoginRequest: Encodable {
    let email: String
    let password: String
}

struct ProfileUpdateRequest: Encodable {
    var name: String?
    var preferences: UserPreferences?
}

/// Error body produced by Errors.cc: {"error": {"code": "...", "message": "..."}}.
struct APIErrorEnvelope: Decodable {
    struct Body: Decodable {
        let code: String
        let message: String
    }

    let error: Body
}
