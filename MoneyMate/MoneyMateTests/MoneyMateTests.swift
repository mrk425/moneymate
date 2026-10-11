//
//  MoneyMateTests.swift
//  MoneyMateTests
//
//  Created by Tejeshwaran Gunasekaran on 9/28/26.
//
//  Checks the app's wire types against the JSON the C++ backend actually
//  produces and accepts (backend/src/*.cc, backend/tests/integration.py).
//

import Foundation
import Testing
@testable import MoneyMate

@MainActor
struct APIContractTests {

    private func json(_ data: Data) throws -> [String: Any] {
        try #require(JSONSerialization.jsonObject(with: data) as? [String: Any])
    }

    @Test func decodesSessionFromRegisterAndLogin() throws {
        let body = Data("""
        {"token":"abc.def.ghi","token_type":"Bearer","expires_in_seconds":86400,
         "user":{"id":7,"name":"Taylor","email":"taylor@example.com","preferences":{},
                 "created_at":"2026-10-08T12:00:00Z"}}
        """.utf8)
        let session = try APIClient.decode(AuthSession.self, status: 201, data: body)
        #expect(session.token == "abc.def.ghi")
        #expect(session.expiresInSeconds == 86400)
        #expect(session.user.id == 7)
        #expect(session.user.createdAt == "2026-10-08T12:00:00Z")
        // New accounts have `{}` preferences, which must fall back to defaults.
        #expect(session.user.preferences == UserPreferences())
    }

    @Test func preferencesToleratePartialAndWronglyTypedValues() throws {
        let body = Data("""
        {"currency":"CAD","month_start_day":99,"weekly_summary":"yes","face_id_lock":true,"theme":"dark"}
        """.utf8)
        let preferences = try JSONDecoder().decode(UserPreferences.self, from: body)
        #expect(preferences.currency == "CAD")
        #expect(preferences.monthStartDay == 1)
        #expect(preferences.weeklySummary == false)
        #expect(preferences.faceIDLock == true)
        #expect(preferences.budgetAlerts == true)
    }

    @Test func preferencesRoundTripWithSnakeCaseKeys() throws {
        var preferences = UserPreferences()
        preferences.monthStartDay = 15
        preferences.faceIDLock = true
        let data = try JSONEncoder().encode(preferences)
        let object = try json(data)
        #expect(Set(object.keys) == ["currency", "month_start_day", "budget_alerts",
                                     "weekly_summary", "bill_reminders", "face_id_lock"])
        #expect(try JSONDecoder().decode(UserPreferences.self, from: data) == preferences)
    }

    @Test func profileUpdateSendsOnlyProvidedFields() throws {
        // Validation.cc rejects unknown fields and non-string names, so nil must be omitted, not sent as null.
        let nameOnly = try json(JSONEncoder().encode(ProfileUpdateRequest(name: "Taylor E")))
        #expect(Set(nameOnly.keys) == ["name"])

        let preferencesOnly = try json(JSONEncoder().encode(ProfileUpdateRequest(preferences: UserPreferences())))
        #expect(Set(preferencesOnly.keys) == ["preferences"])
    }

    @Test func registerAndLoginSendExactlyTheAcceptedFields() throws {
        let register = try json(JSONEncoder().encode(RegisterRequest(name: "A", email: "a@b.co", password: "x")))
        #expect(Set(register.keys) == ["name", "email", "password"])
        let login = try json(JSONEncoder().encode(LoginRequest(email: "a@b.co", password: "x")))
        #expect(Set(login.keys) == ["email", "password"])
    }

    @Test func mapsBackendErrorEnvelope() {
        let body = Data(#"{"error":{"code":"invalid_credentials","message":"Invalid email or password"}}"#.utf8)
        let expected = APIError.server(status: 401, code: "invalid_credentials", message: "Invalid email or password")
        #expect(throws: expected) {
            try APIClient.decode(APIUser.self, status: 401, data: body)
        }
        #expect(expected.isUnauthorized)
        #expect(expected.errorDescription == "Invalid email or password")
    }

    @Test func mapsNonJSONErrorBody() {
        #expect(throws: APIError.server(status: 404, code: "http_404", message: "Not Found")) {
            try APIClient.decode(APIUser.self, status: 404, data: Data("<html>".utf8))
        }
    }

    @Test func rejectsMalformedSuccessBody() {
        #expect(throws: APIError.invalidResponse) {
            try APIClient.decode(APIUser.self, status: 200, data: Data(#"{"id":"not a number"}"#.utf8))
        }
    }
}
