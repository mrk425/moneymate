//
//  SessionStore.swift
//  MoneyMate
//
//  Tracks whether someone is signed in, and who.
//

import Foundation
import Observation

@MainActor
@Observable
final class SessionStore {
    enum State: Equatable {
        case restoring
        case signedOut
        case signedIn(User)
        // The server couldn't be reached; the saved token is kept for Retry.
        case offline(message: String)
    }

    private(set) var state: State

    @ObservationIgnored private var token: String?
    @ObservationIgnored private let api: APIClient
    @ObservationIgnored private let tokenStore: TokenStore

    init(api: APIClient = APIClient(), tokenStore: TokenStore = TokenStore(), state: State = .restoring) {
        self.api = api
        self.tokenStore = tokenStore
        self.state = state
    }

    var user: User? {
        if case .signedIn(let user) = state { return user }
        return nil
    }

    func restore() async {
        guard let savedToken = token ?? tokenStore.load() else {
            state = .signedOut
            return
        }

        state = .restoring
        do {
            let user = try await api.profile(token: savedToken)
            token = savedToken
            state = .signedIn(user)
        } catch APIError.unauthorized {
            signOut()
        } catch {
            token = savedToken
            state = .offline(message: Self.message(for: error))
        }
    }

    func signIn(email: String, password: String, remember: Bool) async throws {
        let session = try await api.login(LoginRequest(email: email, password: password))
        start(session, persist: remember)
    }

    func register(name: String, email: String, password: String) async throws {
        let session = try await api.register(RegisterRequest(name: name, email: email, password: password))
        start(session, persist: true)
    }

    // The backend has no logout route; forgetting the token is enough.
    func signOut() {
        token = nil
        tokenStore.delete()
        state = .signedOut
    }

    private func start(_ session: AuthSession, persist: Bool) {
        token = session.token
        if persist {
            tokenStore.save(session.token)
        } else {
            tokenStore.delete()
        }
        state = .signedIn(session.user)
    }

    static func message(for error: Error) -> String {
        (error as? APIError)?.userMessage ?? "Something went wrong. Please try again."
    }
}
