//
//  MoneyMateTests.swift
//  MoneyMateTests
//
//  Created by Tejeshwaran Gunasekaran on 9/28/26.
//

import Foundation
import Testing
@testable import MoneyMate

struct MoneyMateTests {

    // MARK: - API decoding (no server needed)

    @Test func decodesAuthSession() throws {
        let json = """
        {
          "token": "header.payload.signature",
          "token_type": "Bearer",
          "expires_in_seconds": 86400,
          "user": {
            "id": 1,
            "name": "Taylor",
            "email": "taylor@example.com",
            "preferences": {},
            "created_at": "2026-10-05T12:00:00Z"
          }
        }
        """
        let session = try APIClient.decoder.decode(AuthSession.self, from: Data(json.utf8))

        #expect(session.tokenType == "Bearer")
        #expect(session.expiresInSeconds == 86400)
        #expect(session.user == User(id: 1, name: "Taylor", email: "taylor@example.com",
                                     createdAt: "2026-10-05T12:00:00Z"))
    }

    @Test func mapsServerErrorEnvelope() {
        let json = #"{"error":{"code":"email_in_use","message":"An account with this email already exists"}}"#
        let error = APIClient.error(status: 409, data: Data(json.utf8))

        #expect(error == .server(status: 409, code: "email_in_use",
                                 message: "An account with this email already exists"))
        #expect(error.userMessage == "An account with this email already exists.")
    }

    @Test func wrongPasswordIsAFormErrorNotASignOut() {
        let json = #"{"error":{"code":"invalid_credentials","message":"Invalid email or password"}}"#
        let error = APIClient.error(status: 401, data: Data(json.utf8))

        #expect(error != .unauthorized)
        #expect(error.userMessage == "Incorrect email or password.")
    }

    @Test func badTokenMapsToUnauthorized() {
        let json = #"{"error":{"code":"invalid_token","message":"Token is invalid or expired"}}"#
        #expect(APIClient.error(status: 401, data: Data(json.utf8)) == .unauthorized)
    }

    @Test func registerRequestSendsOnlyTheFieldsTheServerAccepts() throws {
        let data = try APIClient.encoder.encode(
            RegisterRequest(name: "Taylor", email: "taylor@example.com", password: "a strong demo password")
        )
        let object = try #require(try JSONSerialization.jsonObject(with: data) as? [String: Any])

        #expect(Set(object.keys) == ["name", "email", "password"])
    }

}
