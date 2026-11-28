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
import XCTest
@testable import MoneyMate

@MainActor
struct APIContractTests {

    private func json(_ data: Data) throws -> [String: Any] {
        try #require(JSONSerialization.jsonObject(with: data) as? [String: Any])
    }

    @Test func decodesSessionFromRegisterAndLogin() throws {
        let body = Data("""
        {"token":"abc.def.ghi","token_type":"Bearer","expires_in_seconds":86400,
         "user":{"id":7,"name":"Taylor","email":"taylor@example.com","username":"taylor","preferences":{},
                 "created_at":"2026-10-08T12:00:00Z"}}
        """.utf8)
        let session = try APIClient.decode(AuthSession.self, status: 201, data: body)
        #expect(session.token == "abc.def.ghi")
        #expect(session.expiresInSeconds == 86400)
        #expect(session.user.id == 7)
        #expect(session.user.username == "taylor")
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
                                     "weekly_summary", "bill_reminders", "face_id_lock", "goal_alerts"])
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
        let withUsername = try json(JSONEncoder().encode(RegisterRequest(name: "A", email: "a@b.co", password: "x", username: "a_b")))
        #expect(Set(withUsername.keys) == ["name", "email", "password", "username"])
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

@MainActor
struct SharedExpenseContractTests {

    private func json(_ data: Data) throws -> [String: Any] {
        try #require(JSONSerialization.jsonObject(with: data) as? [String: Any])
    }

    @Test func decodesGroupWithMembers() throws {
        let body = Data("""
        {"id":7,"name":"Apartment","created_by_user_id":1,"created_at":"2026-10-27T12:00:00Z",
         "members":[{"id":1,"username":"taylor","name":"Taylor","email":"t@example.com"}]}
        """.utf8)
        let group = try APIClient.decode(APIGroupDetail.self, status: 200, data: body)
        #expect(group.createdByUserId == 1)
        #expect(group.members.map(\.username) == ["taylor"])
    }

    @Test func decodesExpenseListPage() throws {
        let body = Data("""
        {"items":[{"id":3,"group_id":7,"title":"Lunch","description":"","amount_cents":1001,
                   "paid_by_user_id":1,"created_at":"2026-10-27T12:00:00Z",
                   "splits":[{"user_id":1,"share_amount_cents":501},{"user_id":2,"share_amount_cents":500}]}],
         "page":1,"page_size":100}
        """.utf8)
        let page = try APIClient.decode(APIPage<APIExpense>.self, status: 200, data: body)
        #expect(page.items.first?.splits.count == 2)
        #expect(page.items.first?.createdAt.backendDate != nil)
    }

    @Test func decodesBalancesFromTheDocumentedExample() throws {
        let body = Data("""
        {"group_id":7,"items":[{"user_id":1,"username":"payer","name":"Payer","paid_cents":100,"share_cents":34,
         "settlements_received_cents":33,"settlements_sent_cents":0,"net_cents":33}]}
        """.utf8)
        let balances = try APIClient.decode(APIBalances.self, status: 200, data: body)
        #expect(balances.items.first?.netCents == 33)
    }

    /// The example in backend/docs/shared-expenses-api.md: Alice +17.00, Bob -4.00, Carol -13.00.
    @Test func decodesSuggestedSettlementsFromTheDocumentedExample() throws {
        let body = Data("""
        {"group_id":7,"items":[
          {"from_user_id":3,"from_username":"carol","from_name":"Carol",
           "to_user_id":1,"to_username":"alice","to_name":"Alice","amount_cents":1300},
          {"from_user_id":2,"from_username":"bob","from_name":"Bob",
           "to_user_id":1,"to_username":"alice","to_name":"Alice","amount_cents":400}]}
        """.utf8)
        let plan = try APIClient.decode(APISuggestedSettlements.self, status: 200, data: body)
        #expect(plan.groupId == 7)
        #expect(plan.items.map(\.fromName) == ["Carol", "Bob"])
        #expect(plan.items.map(\.amountCents) == [1300, 400])
        #expect(Set(plan.items.map(\.id)).count == plan.items.count)

        // Each suggestion is meant to be sent back as-is to record the payment.
        let first = try #require(plan.items.first)
        let settlement = try json(JSONEncoder().encode(SettlementCreateRequest(
            fromUserId: first.fromUserId, toUserId: first.toUserId, amountCents: first.amountCents)))
        #expect(settlement["from_user_id"] as? Int == 3)
        #expect(settlement["to_user_id"] as? Int == 1)
        #expect(settlement["amount_cents"] as? Int == 1300)
    }

    @Test func decodesASettledGroupAsAnEmptyPlan() throws {
        let body = Data(#"{"group_id":7,"items":[]}"#.utf8)
        #expect(try APIClient.decode(APISuggestedSettlements.self, status: 200, data: body).items.isEmpty)
    }

    @Test func renameSendsOnlyTheName() throws {
        #expect(Set(try json(JSONEncoder().encode(GroupCreateRequest(name: "Ski Trip"))).keys) == ["name"])
    }

    /// Both shapes from the docs: the owner leaving (ownership moves) and anyone else leaving.
    @Test func decodesLeaveGroupResults() throws {
        let ownerLeft = try APIClient.decode(APILeaveGroupResult.self, status: 200,
                                             data: Data(#"{"group_id":7,"user_id":1,"new_owner_user_id":3}"#.utf8))
        #expect(ownerLeft == APILeaveGroupResult(groupId: 7, userId: 1, newOwnerUserId: 3))
        let memberLeft = try APIClient.decode(APILeaveGroupResult.self, status: 200,
                                              data: Data(#"{"group_id":7,"user_id":2,"new_owner_user_id":null}"#.utf8))
        #expect(memberLeft.newOwnerUserId == nil)
    }

    @Test func leavingWithABalanceSurfacesTheServerReason() throws {
        let body = Data(#"{"error":{"code":"balance_not_settled","message":"Settle up before leaving the group"}}"#.utf8)
        #expect(throws: APIError.server(status: 409, code: "balance_not_settled",
                                        message: "Settle up before leaving the group")) {
            try APIClient.decode(APILeaveGroupResult.self, status: 409, data: body)
        }
    }

    @Test func expenseAndSettlementSendExactlyTheAcceptedFields() throws {
        let splits = [APIExpenseSplit(userId: 1, shareAmountCents: 100)]
        let expense = try json(JSONEncoder().encode(ExpenseCreateRequest(
            title: "Lunch", amountCents: 100, paidByUserId: 1, splits: splits)))
        #expect(Set(expense.keys) == ["title", "amount_cents", "paid_by_user_id", "splits"])
        let split = try #require((expense["splits"] as? [[String: Any]])?.first)
        #expect(Set(split.keys) == ["user_id", "share_amount_cents"])

        let settlement = try json(JSONEncoder().encode(SettlementCreateRequest(fromUserId: 2, toUserId: 1, amountCents: 33)))
        #expect(Set(settlement.keys) == ["from_user_id", "to_user_id", "amount_cents"])
    }

    @Test func memberLookupSendsExactlyOneIdentifier() throws {
        #expect(Set(try json(JSONEncoder().encode(MemberLookupRequest(email: "a@b.co"))).keys) == ["email"])
        #expect(Set(try json(JSONEncoder().encode(MemberLookupRequest(username: "a_b"))).keys) == ["username"])
    }

    @Test(arguments: [("12.50", Int64(1250)), ("12.5", 1250), ("12", 1200), (".5", 50), ("0.01", 1),
                      (" 3,25 ", 325), ("1234567.89", 123456789)])
    func parsesAmounts(text: String, cents: Int64) {
        #expect(Money.cents(from: text) == cents)
    }

    @Test(arguments: ["", ".", "0", "0.00", "-5", "1.234", "1.2.3", "abc", "1e3", "٣", "99999999999999999999"])
    func rejectsInvalidAmounts(text: String) {
        #expect(Money.cents(from: text) == nil)
    }

    @Test func equalSplitsAddUpExactly() {
        let splits = Money.equalSplits(amountCents: 1000, userIds: [1, 2, 3])
        #expect(splits.map(\.shareAmountCents) == [334, 333, 333])
        #expect(splits.map(\.userId) == [1, 2, 3])
    }

    @Test func equalSplitsRefuseZeroShares() {
        #expect(Money.equalSplits(amountCents: 2, userIds: [1, 2, 3]).isEmpty)
        #expect(Money.equalSplits(amountCents: 100, userIds: []).isEmpty)
    }

    @Test func formatsAmountFieldText() {
        #expect(Money.text(1250) == "12.50")
        #expect(Money.text(5) == "0.05")
    }

    @Test func multipartBodyHasTheSingleFilePartTheServerExpects() throws {
        let file = ReceiptFile(filename: "lunch.png", contentType: "image/png", data: Data("PNG".utf8))
        let text = try #require(String(data: APIClient.multipartBody(file, boundary: "B"), encoding: .utf8))
        #expect(text == "--B\r\nContent-Disposition: form-data; name=\"file\"; filename=\"lunch.png\"\r\n"
                + "Content-Type: image/png\r\n\r\nPNG\r\n--B--\r\n")
    }
}

/// Runs the app's real client against the live backend (backend/scripts/run_local.sh).
/// Covers receipts in particular, which the UI tests can't reach through the system pickers.
final class LiveBackendTests: XCTestCase {
    private func account(_ api: APIClient, _ name: String) async throws -> AuthSession {
        let suffix = UUID().uuidString.prefix(8).lowercased()
        return try await api.register(name: name, email: "\(name)\(suffix)@example.com".lowercased(),
                                      password: "correct horse battery", username: "\(name)_\(suffix)".lowercased())
    }

    @MainActor
    func testGroupExpenseReceiptBalanceAndSettlement() async throws {
        let api = APIClient()
        do {
            _ = try await api.login(email: "nobody@example.com", password: "not a real password")
        } catch APIError.unreachable {
            throw XCTSkip("MoneyMate backend is not running on 127.0.0.1:8080")
        } catch {}

        let payer = try await account(api, "Payer")
        let friend = try await account(api, "Friend")

        // Only people added to the group can see it.
        let group = try await api.createGroup(token: payer.token, name: "Live test")
        _ = try await api.addMember(token: payer.token, groupId: group.id,
                                    lookup: MemberLookupRequest(username: friend.user.username))
        let detail = try await api.group(token: friend.token, id: group.id)
        XCTAssertEqual(Set(detail.members.map(\.id)), [payer.user.id, friend.user.id])
        let friendsGroups = try await api.groups(token: friend.token)
        XCTAssertTrue(friendsGroups.contains { $0.id == group.id })

        // An odd amount still splits exactly.
        let splits = Money.equalSplits(amountCents: 1001, userIds: [payer.user.id, friend.user.id])
        let expense = try await api.createExpense(token: payer.token, groupId: group.id, expense: ExpenseCreateRequest(
            title: "Lunch", description: "Tacos", amountCents: 1001, paidByUserId: payer.user.id, splits: splits))
        let expenses = try await api.expenses(token: friend.token, groupId: group.id)
        XCTAssertEqual(expenses, [expense])

        var balances = try await api.balances(token: payer.token, groupId: group.id).items
        XCTAssertEqual(balances.first { $0.userId == payer.user.id }?.netCents, 500)
        XCTAssertEqual(balances.first { $0.userId == friend.user.id }?.netCents, -500)

        // No receipt yet, then one uploaded by the payer can be read back by the friend.
        do {
            _ = try await api.receipt(token: friend.token, groupId: group.id, expenseId: expense.id)
            XCTFail("Expected no receipt")
        } catch APIError.server(404, "receipt_not_found", _) {}
        let png = Data([0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A]) + Data(repeating: 7, count: 2048)
        let uploaded = try await api.uploadReceipt(
            token: payer.token, groupId: group.id, expenseId: expense.id,
            file: ReceiptFile(filename: "lunch.png", contentType: "image/png", data: png))
        XCTAssertEqual(uploaded.sizeBytes, png.count)
        let downloaded = try await api.receipt(token: friend.token, groupId: group.id, expenseId: expense.id)
        XCTAssertEqual(downloaded.data, png)
        XCTAssertEqual(downloaded.filename, "receipt-\(expense.id).png")

        // A file that isn't what it claims is refused with the server's own code.
        do {
            _ = try await api.uploadReceipt(
                token: payer.token, groupId: group.id, expenseId: expense.id,
                file: ReceiptFile(filename: "fake.png", contentType: "image/png", data: Data("not a png".utf8)))
            XCTFail("Expected the fake PNG to be rejected")
        } catch APIError.server(400, "receipt_content_mismatch", _) {}

        // Settling clears both sides.
        _ = try await api.createSettlement(token: friend.token, groupId: group.id, settlement: SettlementCreateRequest(
            fromUserId: friend.user.id, toUserId: payer.user.id, amountCents: 500))
        balances = try await api.balances(token: payer.token, groupId: group.id).items
        XCTAssertEqual(balances.map(\.netCents), [0, 0])
    }
}

@MainActor
struct PersonalExpenseTests {
    /// Fixed calendar so results don't depend on the machine's time zone.
    private let calendar: Calendar = {
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = TimeZone(identifier: "America/Toronto")!
        return calendar
    }()

    private func expense(_ id: Int64, _ title: String, _ category: String, _ cents: Int64,
                         _ date: String, type: EntryType = .expense,
                         source: EntrySource? = nil) -> APIPersonalExpense {
        APIPersonalExpense(id: id, title: title, category: category, amountCents: cents,
                           date: date, createdAt: "2026-11-05T12:00:00Z", type: type.rawValue,
                           sourceType: source?.rawValue)
    }

    @Test func decodesTheDocumentedListPage() throws {
        let body = Data("""
        {"items":[{"id":4,"type":"expense","title":"Lunch","category":"dining","amount_cents":1200,
                   "date":"2026-11-05","created_at":"2026-11-05T17:02:11Z"}],"page":1,"page_size":100}
        """.utf8)
        let page = try APIClient.decode(APIPage<APIPersonalExpense>.self, status: 200, data: body)
        #expect(page.items == [expense(4, "Lunch", "dining", 1200, "2026-11-05")
            .withCreatedAt("2026-11-05T17:02:11Z")])
    }

    /// Story #18: the list the user sees includes the shares the backend created for
    /// them, and an entry with no `source_type` is treated as their own.
    @Test func readsWhereAnEntryCameFrom() throws {
        let body = Data("""
        {"items":[{"id":9,"type":"expense","title":"Groceries","category":"groceries",
                   "amount_cents":2500,"date":"2026-11-05","source_type":"group_share",
                   "created_at":"2026-11-05T17:02:11Z"},
                  {"id":4,"type":"expense","title":"Lunch","category":"dining","amount_cents":1200,
                   "date":"2026-11-05","created_at":"2026-11-05T17:02:11Z"}],"page":1,"page_size":100}
        """.utf8)
        let items = try APIClient.decode(APIPage<APIPersonalExpense>.self, status: 200, data: body).items
        #expect(items[0].source == .groupShare)
        #expect(items[0].isEditable == false)
        #expect(items[0].source.tag == "Group share")
        #expect(items[1].source == .personal)
        #expect(items[1].isEditable)
        #expect(items[1].source.tag == nil)
    }

    @Test func unknownSourcesCountAsTheUsersOwnEntry() {
        let unknown = APIPersonalExpense(id: 1, title: "Lunch", category: "dining",
                                         amountCents: 100, date: "2026-11-05",
                                         createdAt: "2026-11-05T12:00:00Z",
                                         sourceType: "something_new")
        #expect(unknown.source == .personal)
        #expect(unknown.isEditable)
    }

    /// Story #18: the screen's Total Expenses covers group shares too, and says how
    /// much of it they are, so it lines up with the dashboard's total.
    @Test func summarySeparatesGroupSharesFromOwnEntries() throws {
        let now = try #require(CalendarDay.date(from: "2026-11-15", calendar: calendar))
        let summary = PersonalExpenseLedger.summary([
            expense(1, "Lunch", "dining", 1_200, "2026-11-05"),
            expense(2, "Rent share", "housing", 50_000, "2026-11-01", source: .groupShare),
            expense(3, "Trip payback", "travel", 2_000, "2026-11-02", source: .groupSettlement),
            expense(4, "Pay", "income", 100_000, "2026-11-01", type: .income)
        ], now: now, calendar: calendar)

        #expect(summary.totalExpenses == 532)
        #expect(summary.groupShareExpenses == 520)
        #expect(summary.ownExpenses == 12)
        #expect(summary.hasGroupShare)
        #expect(summary.totalIncome == 1_000)
        #expect(summary.netBalance == 468)
    }

    @Test func aLedgerOfOwnEntriesReportsNoGroupShare() throws {
        let now = try #require(CalendarDay.date(from: "2026-11-15", calendar: calendar))
        let summary = PersonalExpenseLedger.summary([
            expense(1, "Lunch", "dining", 1_200, "2026-11-05"),
            expense(2, "Phone", "utilities", 4_500, "2026-11-03", source: .recurring)
        ], now: now, calendar: calendar)
        #expect(summary.groupShareExpenses == 0)
        #expect(summary.hasGroupShare == false)
        #expect(summary.ownExpenses == summary.totalExpenses)
    }

    @Test func rowsCarryTheirSourceThrough() {
        let rows = PersonalExpenseLedger.sections([
            expense(1, "Rent share", "housing", 50_000, "2026-11-01", source: .groupShare),
            expense(2, "Lunch", "dining", 1_200, "2026-11-05")
        ], calendar: calendar)[0].transactions
        #expect(rows.map(\.source) == [.personal, .groupShare])
    }

    @Test func requestSendsExactlyTheAcceptedFields() throws {
        let data = try JSONEncoder().encode(PersonalExpenseRequest(
            title: "Lunch", category: "dining", amountCents: 1200, date: "2026-11-05"))
        let object = try #require(JSONSerialization.jsonObject(with: data) as? [String: Any])
        #expect(Set(object.keys) == ["title", "category", "amount_cents", "date", "type"])
        #expect(object["type"] as? String == "expense")
    }

    @Test func calendarDaysRoundTripWithoutShifting() throws {
        let date = try #require(CalendarDay.date(from: "2026-03-08", calendar: calendar))
        #expect(CalendarDay.text(from: date, calendar: calendar) == "2026-03-08")
        #expect(CalendarDay.date(from: "not a date", calendar: calendar) == nil)
    }

    @Test func spendingCategoriesMatchTheBackend() {
        #expect(TransactionCategory.spending.map(\.rawValue) ==
                ["housing", "groceries", "dining", "transportation", "entertainment",
                 "shopping", "utilities", "travel", "other"])
        #expect(TransactionCategory(serverName: "something-new") == .other)
    }

    @Test func groupsByMonthNewestFirstWithNegativeTotals() {
        let sections = PersonalExpenseLedger.sections([
            expense(1, "Rent", "housing", 90_000, "2026-10-01"),
            expense(2, "Lunch", "dining", 1_200, "2026-11-05"),
            expense(3, "Bus", "transportation", 300, "2026-11-05"),
            expense(4, "Movie", "entertainment", 1_500, "2026-11-02"),
        ], calendar: calendar)
        #expect(sections.map(\.title) == ["November 2026", "October 2026"])
        #expect(sections[0].transactions.map(\.merchant) == ["Bus", "Lunch", "Movie"])
        #expect(sections[0].total == Decimal(string: "-30")!)
        #expect(sections[1].transactions.map(\.expenseId) == [1])
        #expect(sections[1].total == -900)
    }

    @Test func summaryComparesThisMonthWithLastMonth() throws {
        let now = try #require(CalendarDay.date(from: "2026-11-15", calendar: calendar))
        let summary = PersonalExpenseLedger.summary([
            expense(1, "Groceries", "groceries", 10_000, "2026-10-10"),
            expense(2, "Groceries", "groceries", 7_500, "2026-11-10"),
            expense(3, "Old", "other", 2_500, "2026-08-01"),
        ], now: now, calendar: calendar)
        #expect(summary.totalIncome == 0)
        #expect(summary.totalExpenses == 200)
        #expect(summary.netBalance == -200)
        #expect(abs(summary.netChange - 0.25) < 0.0001)  // spent 25% less than last month
        #expect(PersonalExpenseLedger.summary([], now: now, calendar: calendar).netChange == 0)
    }

    @Test func filterAndSearchNarrowTheList() {
        let expenses = [expense(1, "Lunch", "dining", 1_200, "2026-11-05"),
                        expense(2, "Rent", "housing", 90_000, "2026-11-01")]
        #expect(PersonalExpenseLedger.visible(expenses, filter: .all, search: " lun ").map(\.id) == [1])
        #expect(PersonalExpenseLedger.visible(expenses, filter: .expenses, search: "HOUSING").map(\.id) == [2])
        #expect(PersonalExpenseLedger.visible(expenses, filter: .income, search: "").isEmpty)
    }

    @Test func incomeIsPositiveAndFiltersSeparately() throws {
        let now = try #require(CalendarDay.date(from: "2026-11-15", calendar: calendar))
        let entries = [expense(1, "Lunch", "dining", 1_200, "2026-11-05"),
                       expense(2, "Part-time job", "income", 50_000, "2026-11-01", type: .income)]
        let summary = PersonalExpenseLedger.summary(entries, now: now, calendar: calendar)
        #expect(summary.totalIncome == 500)
        #expect(summary.totalExpenses == 12)
        #expect(summary.netBalance == 488)
        #expect(PersonalExpenseLedger.visible(entries, filter: .income, search: "").map(\.id) == [2])
        #expect(PersonalExpenseLedger.visible(entries, filter: .expenses, search: "").map(\.id) == [1])
        let rows = PersonalExpenseLedger.sections(entries, calendar: calendar)[0].transactions
        #expect(rows.first { $0.expenseId == 2 }?.amount == 500)
        #expect(rows.first { $0.expenseId == 1 }?.amount == -12)
        #expect(EntryType.income.categories == [.income, .other])
    }
}

private extension APIPersonalExpense {
    func withCreatedAt(_ value: String) -> APIPersonalExpense {
        APIPersonalExpense(id: id, title: title, category: category, amountCents: amountCents,
                           date: date, createdAt: value, type: type, sourceType: sourceType)
    }
}

// MARK: - Dashboard

/// Covers the parts of the dashboard the backend does not pre-calculate.
/// GET /api/v1/dashboard is already checked by the contract tests above; these
/// check what DashboardAnalytics works out from the entry list.
@MainActor
struct DashboardAnalyticsTests {
    /// Fixed calendar so results don't depend on the machine's time zone.
    private let calendar: Calendar = {
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = TimeZone(identifier: "America/Toronto")!
        return calendar
    }()

    private func expense(_ id: Int64, _ title: String, _ category: String, _ cents: Int64,
                         _ date: String, type: EntryType = .expense) -> APIPersonalExpense {
        APIPersonalExpense(id: id, title: title, category: category, amountCents: cents,
                           date: date, createdAt: "2026-11-05T12:00:00Z", type: type.rawValue)
    }

    @Test func monthKeysComeOffTheDateString() {
        #expect(DashboardAnalytics.month(of: expense(1, "Rent", "housing", 1, "2026-11-05")) == "2026-11")
        #expect(DashboardAnalytics.month(of: expense(1, "Bad", "housing", 1, "26-1-5")) == nil)
    }

    @Test func availableMonthsAreNewestFirstAndIncludeTheOneBeingViewed() {
        let months = DashboardAnalytics.availableMonths([
            expense(1, "Rent", "housing", 90_000, "2026-10-01"),
            expense(2, "Lunch", "dining", 1_200, "2026-11-05"),
            expense(3, "Bus", "transportation", 300, "2026-11-20"),
        ], including: "2026-12")
        #expect(months == ["2026-12", "2026-11", "2026-10"])
    }

    @Test func categorySharesCoverOnlyTheMonthsSpending() {
        let shares = DashboardAnalytics.spendingByCategory([
            expense(1, "Rent", "housing", 90_000, "2026-11-01"),
            expense(2, "Groceries", "groceries", 30_000, "2026-11-10"),
            expense(3, "Part-time job", "income", 50_000, "2026-11-01", type: .income),
            expense(4, "Old lunch", "dining", 1_200, "2026-10-05"),
        ], month: "2026-11")
        #expect(shares.map(\.category) == [.housing, .groceries])
        #expect(abs(shares[0].share - 0.75) < 0.0001)
        #expect(abs(shares[1].share - 0.25) < 0.0001)
        #expect(abs(shares.reduce(0) { $0 + $1.share } - 1) < 0.0001)
    }

    @Test func smallCategoriesRollIntoOtherAndOtherComesLast() {
        let shares = DashboardAnalytics.spendingByCategory([
            expense(1, "a", "housing", 7_000, "2026-11-01"),
            expense(2, "b", "groceries", 6_000, "2026-11-01"),
            expense(3, "c", "dining", 5_000, "2026-11-01"),
            expense(4, "d", "transportation", 4_000, "2026-11-01"),
            expense(5, "e", "entertainment", 3_000, "2026-11-01"),
            expense(6, "f", "shopping", 2_000, "2026-11-01"),
            expense(7, "g", "utilities", 1_000, "2026-11-01"),
            expense(8, "h", "other", 500, "2026-11-01"),
        ], month: "2026-11")
        #expect(shares.map(\.category) == [.housing, .groceries, .dining, .transportation, .entertainment, .other])
        // 2_000 + 1_000 + 500 of 28_500.
        #expect(abs(shares.last!.share - 3_500.0 / 28_500.0) < 0.0001)
        #expect(abs(shares.reduce(0) { $0 + $1.share } - 1) < 0.0001)
    }

    @Test func noSpendingGivesNoSlices() {
        #expect(DashboardAnalytics.spendingByCategory([], month: "2026-11").isEmpty)
        #expect(DashboardAnalytics.spendingByCategory([
            expense(1, "Part-time job", "income", 50_000, "2026-11-01", type: .income),
        ], month: "2026-11").isEmpty)
    }

    @Test func recentEntriesAreNewestFirst() {
        let rows = DashboardAnalytics.recentEntries([
            expense(1, "Rent", "housing", 90_000, "2026-10-01"),
            expense(2, "Lunch", "dining", 1_200, "2026-11-05"),
            expense(3, "Bus", "transportation", 300, "2026-11-05"),
            expense(4, "Movie", "entertainment", 1_500, "2026-11-02"),
        ], limit: 2, calendar: calendar)
        #expect(rows.map(\.merchant) == ["Bus", "Lunch"])
        #expect(rows[0].amount == -3)
    }

    @Test func cashFlowKeepsEmptyMonthsAsZeroes() {
        let points = DashboardAnalytics.cashFlow([
            expense(1, "Part-time job", "income", 50_000, "2026-11-01", type: .income),
            expense(2, "Rent", "housing", 90_000, "2026-10-01"),
        ], endingAt: "2026-11", months: 3, calendar: calendar)
        #expect(points.count == 3)
        #expect(points.map(\.month) == ["Sep", "Oct", "Nov"])
        #expect(points[0].income == 0 && points[0].expenses == 0)
        #expect(points[1].expenses == 900)
        #expect(points[2].income == 500)
    }

    @Test func insightsRankTheBiggestMoversAndReadDropsAsGood() {
        let insights = DashboardAnalytics.insights([
            expense(1, "Groceries", "groceries", 10_000, "2026-10-10"),
            expense(2, "Dining", "dining", 2_000, "2026-10-12"),
            expense(3, "Groceries", "groceries", 7_500, "2026-11-10"),
            expense(4, "Dining", "dining", 4_000, "2026-11-12"),
        ], month: "2026-11", calendar: calendar)
        #expect(insights.map(\.category) == [.dining, .groceries])
        #expect(insights[0].isPositive == false)
        #expect(insights[0].headline.contains("100"))
        #expect(insights[1].isPositive)
        #expect(insights[1].headline.contains("25"))
    }

    @Test func insightsNeedAMonthToCompareAgainst() {
        #expect(DashboardAnalytics.insights([
            expense(1, "Groceries", "groceries", 7_500, "2026-11-10"),
        ], month: "2026-11", calendar: calendar).isEmpty)
    }

    @Test func anEmptyLedgerStillOffersTheMonthBeingViewed() {
        let derived = DashboardAnalytics.make(from: [], month: "2026-11", calendar: calendar)
        #expect(derived.spending.isEmpty)
        #expect(derived.recent.isEmpty)
        #expect(derived.insights.isEmpty)
        #expect(derived.months == ["2026-11"])
        #expect(derived.cashFlow.allSatisfy { $0.income == 0 && $0.expenses == 0 })
    }
}

@MainActor
struct RecurringExpenseTests {
    private let calendar: Calendar = {
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = TimeZone(identifier: "America/Toronto")!
        return calendar
    }()

    @Test func decodesTheDocumentedList() throws {
        let body = Data("""
        {"items":[{"id":3,"title":"Rent","category":"housing","amount_cents":90000,"frequency":"monthly",
                   "start_date":"2026-09-01","next_due_date":"2026-12-01","created_at":"2026-11-23T23:10:00Z"}]}
        """.utf8)
        let page = try APIClient.decode(APIPage<APIRecurringExpense>.self, status: 200, data: body)
        #expect(page.items == [APIRecurringExpense(id: 3, title: "Rent", category: "housing", amountCents: 90000,
                                                   frequency: "monthly", startDate: "2026-09-01",
                                                   nextDueDate: "2026-12-01", createdAt: "2026-11-23T23:10:00Z")])
    }

    @Test func requestSendsExactlyTheAcceptedFields() throws {
        let data = try JSONEncoder().encode(RecurringExpenseRequest(
            title: "Rent", category: "housing", amountCents: 90000, frequency: "monthly", startDate: "2026-09-01"))
        let object = try #require(JSONSerialization.jsonObject(with: data) as? [String: Any])
        #expect(Set(object.keys) == ["title", "category", "amount_cents", "frequency", "start_date"])
    }

    @Test func frequenciesMatchTheBackend() {
        #expect(RecurrenceFrequency.allCases.map(\.rawValue) == ["weekly", "biweekly", "monthly", "yearly"])
        #expect(RecurrenceFrequency(serverName: "something-new") == .monthly)
        #expect(RecurrenceFrequency.biweekly.title == "Every 2 weeks")
    }

    @Test func scheduleLineShowsFrequencyAndNextDueDate() {
        let expense = APIRecurringExpense(id: 1, title: "Phone", category: "utilities", amountCents: 5500,
                                          frequency: "biweekly", startDate: "2026-11-06",
                                          nextDueDate: "2026-12-04", createdAt: "2026-11-23T00:00:00Z")
        let line = RecurringSchedule.detail(expense, calendar: calendar)
        #expect(line.hasPrefix("Every 2 weeks · Next due "))
        #expect(line.contains("2026"))
    }
}

@MainActor
struct MonthEndReportTests {
    private let calendar: Calendar = {
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = TimeZone(identifier: "America/Toronto")!
        return calendar
    }()

    private let documented = Data("""
    {"month":"2026-11","income_cents":50000,"spent_cents":5700,"net_cents":44300,
     "previous_month_spent_cents":90000,
     "spending_by_category":[{"category":"groceries","amount_cents":3000},{"category":"dining","amount_cents":2700}],
     "budgets":[{"period":"2026-11","budget_id":1,"budget_name":"Monthly plan",
                 "categories":[{"category":"groceries","planned_amount_cents":2000,"actual_amount_cents":3000,
                                "difference_cents":-1000},
                               {"category":"other","planned_amount_cents":5000,"actual_amount_cents":0,
                                "difference_cents":5000}],
                 "totals":{"planned_amount_cents":7000,"actual_amount_cents":3000,"difference_cents":4000}}],
     "groups":[{"group_id":1,"name":"Apartment","expense_count":1,"group_spent_cents":6000,"your_share_cents":3000,
                "settlements_paid_cents":1500,"settlements_received_cents":0,"net_cents":500}]}
    """.utf8)

    @Test func decodesTheDocumentedReport() throws {
        let report = try APIClient.decode(APIMonthEndReport.self, status: 200, data: documented)
        #expect(report.spentCents == 5700 && report.netCents == 44300)
        #expect(report.spendingByCategory.map(\.category) == ["groceries", "dining"])
        #expect(report.budgets.first?.totals.category == nil)
        #expect(report.budgets.first?.totals.differenceCents == 4000)
        #expect(report.groups.first?.id == 1)
    }

    @Test func monthsStepAcrossYears() {
        #expect(ReportMonth.shifted("2026-01", by: -1, calendar: calendar) == "2025-12")
        #expect(ReportMonth.shifted("2026-12", by: 1, calendar: calendar) == "2027-01")
        #expect(ReportMonth.shifted("nonsense", by: 1, calendar: calendar) == "nonsense")
    }

    @Test func wordingFollowsTheNumbers() throws {
        let report = try APIClient.decode(APIMonthEndReport.self, status: 200, data: documented)
        #expect(MonthEndReportText.spendingComparison(report).hasSuffix("less than last month"))
        #expect(MonthEndReportText.share(3000, of: 6000) == 0.5)
        #expect(MonthEndReportText.share(10, of: 0) == 0)
        let budget = try #require(report.budgets.first)
        #expect(MonthEndReportText.budgetStatus(budget.totals).hasPrefix("Under budget by"))
        #expect(MonthEndReportText.overspentCategories(budget).map(\.category) == ["groceries"])
        let group = try #require(report.groups.first)
        #expect(MonthEndReportText.groupActivity(group).hasPrefix("1 expense · "))
    }
}
