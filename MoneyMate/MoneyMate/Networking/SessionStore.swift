//
//  SessionStore.swift
//  MoneyMate
//
//  Owns the signed-in user and bearer token, and is the only place the UI
//  talks to the backend through. Injected into the view tree from MoneyMateApp.
//

import Foundation
import Observation

@Observable
final class SessionStore {
    enum State: Equatable {
        /// A saved token exists and is being checked against GET /api/v1/profile.
        case restoring
        case signedOut
        case signedIn(APIUser)
        /// A saved token exists but the server couldn't be reached to check it.
        case unavailable(String)
    }

    private(set) var state: State
    private var token: String?
    private let api: APIClient
    private let usesKeychain: Bool

    var user: APIUser? {
        if case .signedIn(let user) = state { return user }
        return nil
    }

    init(api: APIClient = APIClient()) {
        self.api = api
        usesKeychain = true
        let savedToken = TokenStore.load()
        token = savedToken
        state = savedToken == nil ? .signedOut : .restoring
    }

    /// Store for SwiftUI previews. Never touches the Keychain or the network on its own.
    init(previewUser: APIUser?) {
        api = APIClient()
        usesKeychain = false
        token = previewUser == nil ? nil : "preview"
        state = previewUser.map(State.signedIn) ?? .signedOut
    }

    /// Validates a saved token on launch. A 401 means it expired or the account is gone.
    func restore() async {
        guard let token else {
            state = .signedOut
            return
        }
        state = .restoring
        do {
            let user = try await api.profile(token: token)
            guard self.token == token else { return }
            state = .signedIn(user)
        } catch let error as APIError where error.isUnauthorized {
            if self.token == token { signOut() }
        } catch {
            guard self.token == token else { return }
            state = .unavailable(error.localizedDescription)
        }
    }

    /// `remember` keeps the token in the Keychain so the next launch is already signed in.
    func signIn(email: String, password: String, remember: Bool) async throws {
        begin(try await api.login(email: email, password: password), remember: remember)
    }

    func register(name: String, email: String, password: String) async throws {
        begin(try await api.register(name: name, email: email, password: password), remember: true)
    }

    /// Sends only the fields that are non-nil; the backend keeps the others as they are.
    func updateProfile(name: String? = nil, preferences: UserPreferences? = nil) async throws {
        guard let token else { throw APIError.notSignedIn }
        do {
            let updated = try await api.updateProfile(token: token, name: name, preferences: preferences)
            // Ignore a late response that arrives after the user signed out.
            guard self.token == token else { return }
            state = .signedIn(updated)
        } catch let error as APIError where error.isUnauthorized {
            if self.token == token { signOut() }
            throw error
        }
    }

    func signOut() {
        token = nil
        if usesKeychain { TokenStore.delete() }
        state = .signedOut
    }

    private func begin(_ session: AuthSession, remember: Bool) {
        token = session.token
        if usesKeychain {
            if remember { TokenStore.save(session.token) } else { TokenStore.delete() }
        }
        state = .signedIn(session.user)
    }
}

extension APIUser {
    static let preview = APIUser(id: 1, name: "Taylor Example", email: "taylor@example.com",
                                 preferences: UserPreferences(), createdAt: "2026-10-01T12:00:00Z")
}
