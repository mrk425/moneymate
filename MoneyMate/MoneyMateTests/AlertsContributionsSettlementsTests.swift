//
//  AlertsContributionsSettlementsTests.swift
//  MoneyMateTests
//
//  Budget and goal alerts (#9), goal contributions (#13), and settlement history with proof
//  (#21). Contract tests decode the JSON in backend/docs; the live tests run the app's client
//  against backend/scripts/run_local.sh and skip when it isn't running.
//

import Foundation
import Testing
import XCTest
@testable import MoneyMate

@MainActor
struct AlertsContributionsSettlementsContractTests {
    @Test func decodesNotifications() throws {
        let body = Data("""
        {"items":[{"id":4,"type":"budget_100_percent","message":"You've used 100% of your dining budget.",
                   "is_read":false,"created_at":"2026-11-27T12:00:00Z"}],"page":1,"page_size":100}
        """.utf8)
        let item = try #require(try APIClient.decode(APIPage<APINotification>.self, status: 200, data: body).items.first)
        #expect(item.id == 4 && !item.isRead && item.type == "budget_100_percent")
    }

    @Test func alertTypesGetTheirOwnLook() {
        #expect(NotificationStyle(type: "budget_80_percent") == .budgetWarning)
        #expect(NotificationStyle(type: "budget_100_percent") == .budgetOver)
        #expect(NotificationStyle(type: "goal_80_percent") == .goalProgress)
        #expect(NotificationStyle(type: "goal_100_percent") == .goalReached)
        #expect(NotificationStyle(type: "group_invite") == .other)
        #expect(NotificationStyle.goalReached.title == "Goal reached")
    }

    @Test func goalAlertsPreferenceRoundTrips() throws {
        #expect(UserPreferences().goalAlerts)
        let off = try JSONDecoder().decode(UserPreferences.self, from: Data(#"{"goal_alerts":false}"#.utf8))
        #expect(!off.goalAlerts)
        let encoded = try JSONSerialization.jsonObject(with: JSONEncoder().encode(off)) as? [String: Any]
        #expect(encoded?["goal_alerts"] as? Bool == false)
    }

    @Test func decodesTheDocumentedContributionResult() throws {
        let body = Data("""
        {"contribution":{"id":12,"goal_id":3,"amount_cents":25000,"date":"2026-11-24","note":"Birthday money",
                         "created_at":"2026-11-24T18:30:00Z"},
         "goal":{"id":3,"name":"New laptop","target_amount_cents":150000,"target_date":"2027-04-30",
                 "created_at":"2026-11-24T18:05:00Z","saved_cents":120000,"remaining_cents":30000,
                 "percent_complete":80,"is_complete":false,"contribution_count":4,"days_left":157,
                 "weekly_needed_cents":1305}}
        """.utf8)
        let result = try APIClient.decode(APIContributionResult.self, status: 200, data: body)
        #expect(result.contribution.note == "Birthday money" && result.contribution.goalId == 3)
        #expect(result.goal.percentComplete == 80)
        let noNote = Data(#"{"items":[{"id":1,"goal_id":3,"amount_cents":5,"date":"2026-11-01","note":null,"created_at":"x"}]}"#.utf8)
        #expect(try APIClient.decode(APIPage<APIGoalContribution>.self, status: 200, data: noNote).items.first?.note == nil)
    }

    @Test func contributionRequestOmitsAMissingNote() throws {
        let plain = try JSONSerialization.jsonObject(with: JSONEncoder().encode(
            GoalContributionRequest(amountCents: 500, date: "2026-11-27"))) as? [String: Any]
        #expect(Set((plain ?? [:]).keys) == ["amount_cents", "date"])
        let noted = try JSONSerialization.jsonObject(with: JSONEncoder().encode(
            GoalContributionRequest(amountCents: 500, date: "2026-11-27", note: "Tips"))) as? [String: Any]
        #expect(noted?["note"] as? String == "Tips")
    }

    private let history = Data("""
    {"group_id":7,"items":[{"id":1,"group_id":7,"from_user_id":2,"from_name":"Alice","from_username":"alice",
                            "to_user_id":1,"to_name":"Owner","to_username":"owner","amount_cents":33,
                            "created_at":"2026-10-27T12:00:00Z","has_proof":true}]}
    """.utf8)

    @Test func decodesTheDocumentedSettlementHistory() throws {
        let decoded = try APIClient.decode(APISettlementHistory.self, status: 200, data: history)
        let item = try #require(decoded.items.first)
        #expect(decoded.groupId == 7 && item.hasProof && item.fromName == "Alice" && item.toUsername == "owner")
        let created = Data(#"{"id":1,"group_id":7,"from_user_id":2,"to_user_id":1,"amount_cents":33,"created_at":"x","has_proof":false}"#.utf8)
        #expect(try APIClient.decode(APISettlement.self, status: 201, data: created).hasProof == false)
        let proof = Data(#"{"group_id":7,"settlement_id":1,"content_type":"image/png","size_bytes":48213}"#.utf8)
        #expect(try APIClient.decode(APISettlementProof.self, status: 201, data: proof).sizeBytes == 48213)
    }

    @Test func paymentWordingDependsOnWhoIsLooking() throws {
        let item = try #require(try APIClient.decode(APISettlementHistory.self, status: 200, data: history).items.first)
        #expect(SettlementText.title(item, userId: 2) == "You paid Owner")
        #expect(SettlementText.title(item, userId: 1) == "Alice paid you")
        #expect(SettlementText.title(item, userId: 9) == "Alice paid Owner")
        #expect(SettlementText.subtitle(item).hasSuffix("Proof attached"))
    }
}

/// Stories #9, #13 and #21 through the app's own client against the running backend.
final class LiveAlertsContributionsSettlementsTests: XCTestCase {
    private let api = APIClient()

    private func account(_ name: String) async throws -> AuthSession {
        let suffix = UUID().uuidString.prefix(8).lowercased()
        return try await api.register(name: name, email: "\(name)\(suffix)@example.com".lowercased(),
                                      password: "correct horse battery", username: "\(name)_\(suffix)".lowercased())
    }

    private func requireBackend() async throws {
        do {
            _ = try await api.login(email: "nobody@example.com", password: "not a real password")
        } catch APIError.unreachable {
            throw XCTSkip("MoneyMate backend is not running on 127.0.0.1:8080")
        } catch {}
    }

    private var todayUTC: String { CalendarDay.text(from: .now, calendar: BudgetPeriod.utcCalendar) }

    // #9: crossing 80% and then 100% of a limit creates one alert each, which can be marked read.
    @MainActor
    func testBudgetAlertsArriveAndCanBeMarkedRead() async throws {
        try await requireBackend()
        let user = try await account("Alerted")
        let budget = try await api.createBudget(token: user.token, budget: BudgetRequest(
            name: "Food", frequency: "monthly",
            categories: [.init(category: "dining", plannedAmountCents: 1000), .init(category: "other", plannedAmountCents: 100000)]))
        var notifications = try await api.notifications(token: user.token)
        XCTAssertTrue(notifications.isEmpty)

        _ = try await api.createPersonalExpense(token: user.token, expense: PersonalExpenseRequest(
            title: "Lunch", category: "dining", amountCents: 850, date: todayUTC, budgetId: budget.id))
        notifications = try await api.notifications(token: user.token)
        XCTAssertEqual(notifications.map(\.type), ["budget_80_percent"])
        _ = try await api.createPersonalExpense(token: user.token, expense: PersonalExpenseRequest(
            title: "Dinner", category: "dining", amountCents: 300, date: todayUTC, budgetId: budget.id))
        notifications = try await api.notifications(token: user.token)
        // Both can share a timestamp, so don't depend on their order.
        XCTAssertEqual(Set(notifications.map(\.type)), ["budget_80_percent", "budget_100_percent"])
        XCTAssertEqual(notifications.count, 2, "Each threshold alerts once")
        XCTAssertTrue(notifications.allSatisfy { !$0.isRead })

        let overLimit = try XCTUnwrap(notifications.first { $0.type == "budget_100_percent" })
        let read = try await api.markNotificationRead(token: user.token, id: overLimit.id)
        XCTAssertTrue(read.isRead)
        notifications = try await api.notifications(token: user.token)
        XCTAssertEqual(notifications.filter(\.isRead).map(\.id), [overLimit.id])
    }

    // #13: contributions move progress, alert at 80% and 100%, and can be deleted.
    @MainActor
    func testContributionsMoveGoalProgress() async throws {
        try await requireBackend()
        let user = try await account("Saver")
        let goal = try await api.createSavingsGoal(token: user.token, goal: SavingsGoalRequest(
            name: "Bike", targetAmountCents: 10000, targetDate: "2030-06-01"))

        let first = try await api.addContribution(token: user.token, goalId: goal.id, contribution:
            GoalContributionRequest(amountCents: 8000, date: todayUTC, note: "Summer job"))
        XCTAssertEqual(first.goal.savedCents, 8000)
        XCTAssertEqual(first.goal.percentComplete, 80)
        XCTAssertEqual(first.contribution.note, "Summer job")
        var types = try await api.notifications(token: user.token).map(\.type)
        XCTAssertEqual(types, ["goal_80_percent"])

        let second = try await api.addContribution(token: user.token, goalId: goal.id, contribution:
            GoalContributionRequest(amountCents: 2500, date: todayUTC))
        XCTAssertTrue(second.goal.isComplete)
        XCTAssertEqual(second.goal.remainingCents, 0)
        types = try await api.notifications(token: user.token).map(\.type)
        XCTAssertEqual(types.sorted(), ["goal_100_percent", "goal_80_percent"])

        let listed = try await api.contributions(token: user.token, goalId: goal.id)
        XCTAssertEqual(Set(listed.map(\.id)), [first.contribution.id, second.contribution.id])

        try await api.deleteContribution(token: user.token, goalId: goal.id, contributionId: second.contribution.id)
        let goals = try await api.savingsGoals(token: user.token)
        let after = try XCTUnwrap(goals.first)
        XCTAssertEqual(after.savedCents, 8000)
        XCTAssertFalse(after.isComplete)

        do {
            _ = try await api.addContribution(token: user.token, goalId: goal.id, contribution:
                GoalContributionRequest(amountCents: 100, date: "2099-01-01"))
            XCTFail("Expected contribution_date_in_future")
        } catch APIError.server(422, "contribution_date_in_future", _) {}
    }

    // #21: settlements show in the group's history, and the payer's proof can be read by the group.
    @MainActor
    func testSettlementHistoryAndProof() async throws {
        try await requireBackend()
        let owner = try await account("Landlord")
        let friend = try await account("Tenant")
        let group = try await api.createGroup(token: owner.token, name: "House")
        _ = try await api.addMember(token: owner.token, groupId: group.id,
                                    lookup: MemberLookupRequest(username: friend.user.username))
        _ = try await api.createExpense(token: owner.token, groupId: group.id, expense: ExpenseCreateRequest(
            title: "Rent", description: nil, amountCents: 2000, paidByUserId: owner.user.id,
            splits: Money.equalSplits(amountCents: 2000, userIds: [owner.user.id, friend.user.id])))
        let initialHistory = try await api.settlements(token: owner.token, groupId: group.id)
        XCTAssertTrue(initialHistory.isEmpty)

        let settlement = try await api.createSettlement(token: friend.token, groupId: group.id, settlement:
            SettlementCreateRequest(fromUserId: friend.user.id, toUserId: owner.user.id, amountCents: 1000))
        XCTAssertEqual(settlement.hasProof, false)
        var history = try await api.settlements(token: owner.token, groupId: group.id)
        XCTAssertEqual(history.map(\.id), [settlement.id])
        XCTAssertEqual(history.first?.fromName, "Tenant")
        XCTAssertEqual(history.first.map { SettlementText.title($0, userId: owner.user.id) }, "Tenant paid you")

        let png = Data([0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A]) + Data(repeating: 3, count: 1024)
        let file = ReceiptFile(filename: "transfer.png", contentType: "image/png", data: png)
        do {
            _ = try await api.uploadSettlementProof(token: owner.token, groupId: group.id,
                                                    settlementId: settlement.id, file: file)
            XCTFail("Only the payer can attach proof")
        } catch APIError.server(422, "sender_mismatch", _) {}
        do {
            _ = try await api.settlementProof(token: owner.token, groupId: group.id, settlementId: settlement.id)
            XCTFail("Expected no proof yet")
        } catch APIError.server(404, "proof_not_found", _) {}

        let uploaded = try await api.uploadSettlementProof(token: friend.token, groupId: group.id,
                                                           settlementId: settlement.id, file: file)
        XCTAssertEqual(uploaded.sizeBytes, png.count)
        history = try await api.settlements(token: friend.token, groupId: group.id)
        XCTAssertEqual(history.first?.hasProof, true)
        let downloaded = try await api.settlementProof(token: owner.token, groupId: group.id, settlementId: settlement.id)
        XCTAssertEqual(downloaded.data, png)
        XCTAssertEqual(downloaded.filename, "settlement-\(settlement.id)-proof.png")

        let balances = try await api.balances(token: owner.token, groupId: group.id).items
        XCTAssertEqual(balances.map(\.netCents), [0, 0], "Proof doesn't change balances")
    }

    // #11 fix: a schedule created after another was deleted still posts today.
    @MainActor
    func testRecurringExpenseAfterADeletedOneStillPosts() async throws {
        try await requireBackend()
        let user = try await account("Rebiller")
        let bill = RecurringExpenseRequest(title: "Gym", category: "other", amountCents: 3000,
                                           frequency: "monthly", startDate: todayUTC)
        let first = try await api.createRecurringExpense(token: user.token, expense: bill)
        try await api.deleteRecurringExpense(token: user.token, id: first.id)
        let second = try await api.createRecurringExpense(token: user.token, expense: bill)
        XCTAssertGreaterThan(second.id, first.id, "Ids are never reused")
        let posted = try await api.personalExpenses(token: user.token).filter { $0.sourceType == "recurring" }
        XCTAssertEqual(posted.count, 2, "Both schedules posted today's occurrence")
    }
}
