//
//  APIModels.swift
//  MoneyMate
//
//  Request and response shapes for the backend's auth and profile routes.
//  The server uses snake_case JSON; APIClient converts it to camelCase.
//

import Foundation

/// The account returned by register, login, and GET /api/v1/profile.
/// `preferences` is also sent by the server but isn't used by the app yet.
nonisolated struct User: Decodable, Equatable, Sendable {
    let id: Int64
    let name: String
    let email: String
    let createdAt: String
}

#if DEBUG
extension User {
    static let preview = User(id: 1, name: "Taylor Edwards", email: "taylor@example.com",
                              createdAt: "2026-10-05T12:00:00Z")
}
#endif

/// Returned by register (201) and login (200).
nonisolated struct AuthSession: Decodable, Sendable {
    let token: String
    let tokenType: String
    let expiresInSeconds: Int
    let user: User
}

/// Body for POST /api/v1/auth/register. The server rejects any extra fields,
/// so the sign-up form's confirm-password value must never be added here.
nonisolated struct RegisterRequest: Encodable, Sendable {
    let name: String
    let email: String
    let password: String
}

/// Body for POST /api/v1/auth/login.
nonisolated struct LoginRequest: Encodable, Sendable {
    let email: String
    let password: String
}

/// Every server error looks like `{ "error": { "code": "...", "message": "..." } }`.
nonisolated struct APIErrorEnvelope: Decodable, Sendable {
    nonisolated struct Body: Decodable, Sendable {
        let code: String
        let message: String
    }

    let error: Body
}
