//
//  APIClient.swift
//  MoneyMate
//
//  Thin async/await client for the MoneyMate C++ backend.
//  Endpoints (see backend/include/moneymate/*Controller.h):
//    POST /api/v1/auth/register   {name, email, password}  -> 201 AuthSession
//    POST /api/v1/auth/login      {email, password}        -> 200 AuthSession
//    GET  /api/v1/profile         Bearer token             -> 200 APIUser
//    PUT  /api/v1/profile         {name?, preferences?}    -> 200 APIUser
//

import Foundation

enum APIConfiguration {
    /// Matches the backend defaults (MONEYMATE_BIND_HOST=127.0.0.1, MONEYMATE_PORT=8080),
    /// which the iOS Simulator can reach directly.
    static let defaultBaseURL = "http://127.0.0.1:8080"

    /// Set MONEYMATE_API_URL in the scheme's environment variables to use another
    /// server, e.g. your Mac's LAN address when running on a physical device.
    static var baseURL: String {
        let override = ProcessInfo.processInfo.environment["MONEYMATE_API_URL"] ?? ""
        let value = override.isEmpty ? defaultBaseURL : override
        return value.hasSuffix("/") ? String(value.dropLast()) : value
    }
}

enum APIError: LocalizedError, Equatable {
    /// The server answered with its standard error envelope (or a bare HTTP error).
    case server(status: Int, code: String, message: String)
    /// The server could not be reached.
    case unreachable(baseURL: String)
    /// The server answered with something that isn't the expected JSON.
    case invalidResponse
    case invalidURL
    case notSignedIn

    var isUnauthorized: Bool {
        if case .server(status: 401, _, _) = self { return true }
        return false
    }

    var errorDescription: String? {
        switch self {
        case .server(_, _, let message):
            message
        case .unreachable(let baseURL):
            "Can't reach the MoneyMate server at \(baseURL). Make sure the backend is running."
        case .invalidResponse:
            "The server sent an unexpected response."
        case .invalidURL:
            "The server address is invalid."
        case .notSignedIn:
            "You're not signed in."
        }
    }
}

struct APIClient {
    var baseURL = APIConfiguration.baseURL
    var session = URLSession.shared

    func register(name: String, email: String, password: String) async throws -> AuthSession {
        try await send("POST", "/api/v1/auth/register",
                       body: RegisterRequest(name: name, email: email, password: password))
    }

    func login(email: String, password: String) async throws -> AuthSession {
        try await send("POST", "/api/v1/auth/login", body: LoginRequest(email: email, password: password))
    }

    func profile(token: String) async throws -> APIUser {
        try await send("GET", "/api/v1/profile", token: token)
    }

    func updateProfile(token: String, name: String? = nil, preferences: UserPreferences? = nil) async throws -> APIUser {
        try await send("PUT", "/api/v1/profile",
                       body: ProfileUpdateRequest(name: name, preferences: preferences), token: token)
    }

    // MARK: - Transport

    private func send<Response: Decodable>(_ method: String,
                                           _ path: String,
                                           body: (any Encodable)? = nil,
                                           token: String? = nil) async throws -> Response {
        guard let url = URL(string: baseURL + path) else { throw APIError.invalidURL }
        var request = URLRequest(url: url)
        request.httpMethod = method
        // Generous on purpose: the backend's bcrypt hashing is slow in a Debug build on a busy Mac.
        request.timeoutInterval = 30
        request.setValue("application/json", forHTTPHeaderField: "Accept")
        if let body {
            request.setValue("application/json", forHTTPHeaderField: "Content-Type")
            request.httpBody = try JSONEncoder().encode(body)
        }
        if let token {
            request.setValue("Bearer \(token)", forHTTPHeaderField: "Authorization")
        }

        let data: Data
        let response: URLResponse
        do {
            (data, response) = try await session.data(for: request)
        } catch let error as URLError where error.code != .cancelled {
            throw APIError.unreachable(baseURL: baseURL)
        }
        guard let http = response as? HTTPURLResponse else { throw APIError.invalidResponse }
        return try Self.decode(Response.self, status: http.statusCode, data: data)
    }

    /// Maps a raw HTTP status + body to either the decoded value or an `APIError`.
    static func decode<Response: Decodable>(_ type: Response.Type, status: Int, data: Data) throws -> Response {
        let decoder = JSONDecoder()
        guard (200..<300).contains(status) else {
            if let envelope = try? decoder.decode(APIErrorEnvelope.self, from: data) {
                throw APIError.server(status: status, code: envelope.error.code, message: envelope.error.message)
            }
            throw APIError.server(status: status, code: "http_\(status)",
                                  message: HTTPURLResponse.localizedString(forStatusCode: status).capitalized)
        }
        do {
            return try decoder.decode(Response.self, from: data)
        } catch {
            throw APIError.invalidResponse
        }
    }
}
