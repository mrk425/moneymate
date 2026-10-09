//
//  APIClient.swift
//  MoneyMate
//
//  Sends HTTP requests to the MoneyMate backend and decodes the JSON replies.
//  Protected routes get `Authorization: Bearer <token>`.
//  Never log passwords or tokens from here.
//

import Foundation

nonisolated enum APIError: Error, Equatable {
    /// The bearer token is missing, invalid, or expired. The caller should sign out.
    case unauthorized
    /// The server answered with an error envelope.
    case server(status: Int, code: String, message: String)
    /// The server couldn't be reached (not running, wrong address, no network).
    case network
    /// The reply wasn't the JSON we expected.
    case invalidResponse

    /// Text that is safe to show in the UI.
    var userMessage: String {
        switch self {
        case .unauthorized:
            return "Your session has expired. Please log in again."
        case .server(_, "invalid_credentials", _):
            return "Incorrect email or password."
        case .server(_, "email_in_use", _):
            return "An account with this email already exists."
        case .server(_, _, let message):
            return message
        case .network:
            return "Can't reach the MoneyMate server. Make sure it's running, then try again."
        case .invalidResponse:
            return "The server sent an unexpected response. Please try again."
        }
    }
}

nonisolated struct APIClient: Sendable {
    var baseURL: URL = APIConfig.baseURL
    var session: URLSession = .shared

    static let decoder: JSONDecoder = {
        let decoder = JSONDecoder()
        decoder.keyDecodingStrategy = .convertFromSnakeCase
        return decoder
    }()

    static let encoder: JSONEncoder = {
        let encoder = JSONEncoder()
        encoder.keyEncodingStrategy = .convertToSnakeCase
        return encoder
    }()

    // MARK: - Routes

    /// POST /api/v1/auth/register
    func register(_ request: RegisterRequest) async throws -> AuthSession {
        try await send("POST", "/api/v1/auth/register", body: Self.encoder.encode(request))
    }

    /// POST /api/v1/auth/login
    func login(_ request: LoginRequest) async throws -> AuthSession {
        try await send("POST", "/api/v1/auth/login", body: Self.encoder.encode(request))
    }

    /// GET /api/v1/profile (requires a token)
    func profile(token: String) async throws -> User {
        try await send("GET", "/api/v1/profile", token: token)
    }

    // MARK: - Plumbing

    private func send<Response: Decodable>(
        _ method: String,
        _ path: String,
        body: Data? = nil,
        token: String? = nil
    ) async throws -> Response {
        var request = URLRequest(url: baseURL.appending(path: path))
        request.httpMethod = method
        request.timeoutInterval = 15
        request.setValue("application/json", forHTTPHeaderField: "Accept")
        if let body {
            request.httpBody = body
            request.setValue("application/json", forHTTPHeaderField: "Content-Type")
        }
        if let token {
            request.setValue("Bearer \(token)", forHTTPHeaderField: "Authorization")
        }

        let data: Data
        let response: URLResponse
        do {
            (data, response) = try await session.data(for: request)
        } catch is URLError {
            throw APIError.network
        }

        guard let http = response as? HTTPURLResponse else {
            throw APIError.invalidResponse
        }
        guard (200..<300).contains(http.statusCode) else {
            throw Self.error(status: http.statusCode, data: data)
        }

        do {
            return try Self.decoder.decode(Response.self, from: data)
        } catch {
            throw APIError.invalidResponse
        }
    }

    /// Turns a non-2xx reply into an APIError.
    /// A 401 for a bad token means "sign out"; a 401 for a wrong password
    /// (`invalid_credentials`) is a normal form error.
    static func error(status: Int, data: Data) -> APIError {
        guard let envelope = try? decoder.decode(APIErrorEnvelope.self, from: data) else {
            return status == 401 ? .unauthorized : .invalidResponse
        }
        let code = envelope.error.code
        if status == 401 && (code == "missing_token" || code == "invalid_token") {
            return .unauthorized
        }
        return .server(status: status, code: code, message: envelope.error.message)
    }
}
