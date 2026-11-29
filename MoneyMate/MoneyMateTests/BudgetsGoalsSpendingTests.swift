//
//  BudgetsGoalsSpendingTests.swift
//  MoneyMateTests
//
//  Sprint 3 frontend: budgets (#8), spending by category (#26) and savings goals (#12).
//  The contract tests decode the JSON documented in backend/docs; LiveSprint3Tests runs the
//  app's real client against a running backend for every Sprint 3 feature that has a screen.
//

import Foundation
import Testing
import XCTest
@testable import MoneyMate

@MainActor
struct BudgetTests {
    private func utc(_ text: String) -> Date {
        try! Date(text, strategy: .iso8601)
    }

    @Test func decodesTheDocumentedBudgetList() throws {
        let body = Data("""
        {"items":[{"id":7,"name":"Weekly plan","frequency":"weekly",
                   "categories":[{"category":"dining","planned_amount_cents":20000},
                                 {"category":"other","planned_amount_cents":10000}]}],
         "page":1,"page_size":50}
        """.utf8)
        let budget = try #require(try APIClient.decode(APIPage<APIBudget>.self, status: 200, data: body).items.first)
        #expect(budget.budgetFrequency == .weekly)
        #expect(budget.plannedCents == 30000)
        #expect(budget.categories.map(\.category) == ["dining", "other"])
    }

    @Test func requestSendsExactlyTheAcceptedFields() throws {
        let data = try JSONEncoder().encode(BudgetRequest(
            name: "Plan", frequency: "weekly",
            categories: [APIBudget.Category(category: "other", plannedAmountCents: 500)]))
        let object = try #require(JSONSerialization.jsonObject(with: data) as? [String: Any])
        #expect(Set(object.keys) == ["name", "frequency", "categories"])
        let line = try #require((object["categories"] as? [[String: Any]])?.first)
        #expect(Set(line.keys) == ["category", "planned_amount_cents"])
    }

    @Test func frequenciesMatchTheBackend() {
        #expect(BudgetFrequency.allCases.map(\.rawValue) == ["weekly", "monthly"])
        #expect(BudgetFrequency(serverName: "yearly") == .monthly)
    }

    @Test func formSkipsBlankCategoriesAndKeepsAppOrder() throws {
        let result = BudgetForm.categories(from: [.other: "50", .dining: "12.50", .housing: " ", .travel: ""])
        let categories = try result.get()
        #expect(categories == [APIBudget.Category(category: "dining", plannedAmountCents: 1250),
                               APIBudget.Category(category: "other", plannedAmountCents: 5000)])
    }

    @Test func formRequiresOtherAndValidAmounts() {
        #expect(BudgetForm.categories(from: [.dining: "20"]) == .failure(.missingOther))
        #expect(BudgetForm.categories(from: [.other: "5", .dining: "abc"]) == .failure(.invalidAmount(.dining)))
        #expect(BudgetForm.categories(from: [.other: "0"]) == .failure(.invalidAmount(.other)))
    }

    @Test func editingPrefillsTheSameAmounts() throws {
        let budget = APIBudget(id: 1, name: "B", frequency: "monthly",
                               categories: [APIBudget.Category(category: "groceries", plannedAmountCents: 40000),
                                            APIBudget.Category(category: "other", plannedAmountCents: 1)])
        let amounts = BudgetForm.amounts(for: budget)
        #expect(amounts == [.groceries: "400.00", .other: "0.01"])
        #expect(try BudgetForm.categories(from: amounts).get() == budget.categories)
    }

    @Test func weeksRunMondayToSundayInUTC() {
        // Tuesday.
        #expect(BudgetPeriod.current(now: utc("2026-11-24T12:00:00Z"))
                == BudgetPeriod(month: "2026-11", monthStart: "2026-11-01", monthEnd: "2026-11-30",
                                weekStart: "2026-11-23", weekEnd: "2026-11-29"))
        // Late Sunday is still the same week.
        #expect(BudgetPeriod.current(now: utc("2026-11-29T23:59:00Z")).weekStart == "2026-11-23")
        // Sunday evening in Toronto is already Monday in UTC, which is what the backend uses.
        let monday = BudgetPeriod.current(now: utc("2026-11-30T02:00:00Z"))
        #expect(monday == BudgetPeriod(month: "2026-11", monthStart: "2026-11-01", monthEnd: "2026-11-30",
                                       weekStart: "2026-11-30", weekEnd: "2026-12-06"))
        // A week that crosses a year.
        #expect(BudgetPeriod.current(now: utc("2027-01-01T08:00:00Z"))
                == BudgetPeriod(month: "2027-01", monthStart: "2027-01-01", monthEnd: "2027-01-31",
                                weekStart: "2026-12-28", weekEnd: "2027-01-03"))
    }

    @Test func budgetMonthsFollowTheStartDay() {
        // On or after the start day: the budget month that began this month.
        let late = BudgetPeriod.current(now: utc("2026-11-20T12:00:00Z"), monthStartDay: 15)
        #expect(late.month == "2026-11" && late.monthStart == "2026-11-15" && late.monthEnd == "2026-12-14")
        // Before it: still last month's budget month, across a year boundary too.
        let early = BudgetPeriod.current(now: utc("2027-01-03T12:00:00Z"), monthStartDay: 5)
        #expect(early.month == "2026-12" && early.monthStart == "2026-12-05" && early.monthEnd == "2027-01-04")
        // The start day itself, and a start day near the end of February.
        let onDay = BudgetPeriod.current(now: utc("2027-02-28T00:30:00Z"), monthStartDay: 28)
        #expect(onDay.monthStart == "2027-02-28" && onDay.monthEnd == "2027-03-27")
        // Out-of-range values fall back to the calendar month, like the backend.
        #expect(BudgetPeriod.current(now: utc("2026-11-20T12:00:00Z"), monthStartDay: 31).monthStart == "2026-11-01")

        #expect(late.title(for: .monthly) == "Nov 15 – Dec 14")
        #expect(BudgetPeriod.current(now: utc("2026-11-20T12:00:00Z")).title(for: .monthly)
                == DashboardSummary.monthTitle("2026-11"))
        #expect(BudgetPeriod.ordinal(1) == "1st" && BudgetPeriod.ordinal(2) == "2nd" && BudgetPeriod.ordinal(3) == "3rd"
                && BudgetPeriod.ordinal(11) == "11th" && BudgetPeriod.ordinal(22) == "22nd" && BudgetPeriod.ordinal(28) == "28th")
    }

    @Test func periodTitles() {
        let period = BudgetPeriod(month: "2026-11", weekStart: "2026-11-23", weekEnd: "2026-11-29")
        let weekly = period.title(for: .weekly)
        #expect(weekly.hasPrefix("This week · "))
        #expect(weekly.contains("23") && weekly.contains("29"))
        #expect(period.title(for: .monthly) == DashboardSummary.monthTitle("2026-11"))
    }

    @Test func decodesTheWeeklyReport() throws {
        let body = Data("""
        {"period":"2026-11-23","week_start":"2026-11-23","week_end":"2026-11-29","budget_id":7,
         "budget_name":"Weekly plan",
         "categories":[{"category":"dining","planned_amount_cents":20000,"actual_amount_cents":25000,
                        "difference_cents":-5000}],
         "totals":{"planned_amount_cents":20000,"actual_amount_cents":25000,"difference_cents":-5000}}
        """.utf8)
        let report = try APIClient.decode(APIBudgetReport.self, status: 200, data: body)
        #expect(report.weekStart == "2026-11-23" && report.weekEnd == "2026-11-29")
        #expect(BudgetText.remaining(report.totals) == "Over by \(Money.decimal(5000).currency())")
        #expect(BudgetText.progress(report.totals) == 1.25)
    }

    @Test func remainingWording() {
        let under = APIBudgetReport.Line(category: nil, plannedAmountCents: 1000, actualAmountCents: 400,
                                         differenceCents: 600)
        let even = APIBudgetReport.Line(category: nil, plannedAmountCents: 1000, actualAmountCents: 1000,
                                        differenceCents: 0)
        #expect(BudgetText.remaining(under) == "\(Money.decimal(600).currency()) left")
        #expect(BudgetText.remaining(even) == "Right on budget")
    }

    @Test func personalExpenseCarriesItsSourceAndBudget() throws {
        let body = Data("""
        {"items":[{"id":4,"type":"expense","title":"Lunch","category":"dining","amount_cents":1200,
                   "date":"2026-11-05","budget_id":7,"source_type":"personal","created_at":"2026-11-05T17:02:11Z"},
                  {"id":5,"type":"expense","title":"Rent","category":"housing","amount_cents":3000,
                   "date":"2026-11-05","budget_id":null,"source_type":"group_share","created_at":"2026-11-05T17:02:11Z"}]}
        """.utf8)
        let items = try APIClient.decode(APIPage<APIPersonalExpense>.self, status: 200, data: body).items
        #expect(items[0].budgetId == 7 && items[0].isEditable)
        #expect(items[1].budgetId == nil && !items[1].isEditable)
    }

    @Test func expenseRequestSendsTheBudgetOnlyWhenSet() throws {
        let linked = try JSONEncoder().encode(PersonalExpenseRequest(
            title: "Lunch", category: "dining", amountCents: 1200, date: "2026-11-05", budgetId: 7))
        let object = try #require(JSONSerialization.jsonObject(with: linked) as? [String: Any])
        #expect(object["budget_id"] as? Int == 7)
        let unlinked = try JSONEncoder().encode(PersonalExpenseRequest(
            title: "Lunch", category: "dining", amountCents: 1200, date: "2026-11-05"))
        #expect((try JSONSerialization.jsonObject(with: unlinked) as? [String: Any])?["budget_id"] == nil)
    }
}

@MainActor
struct SpendingByCategoryTests {
    private let calendar: Calendar = {
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = TimeZone(identifier: "America/Toronto")!
        return calendar
    }()

    @Test func decodesTheDocumentedResponse() throws {
        let body = Data("""
        {"from":"2026-11-01","to":"2026-11-30","total_cents":5700,"entry_count":4,
         "categories":[{"category":"groceries","amount_cents":3000,"percent":52.6,"entry_count":3},
                       {"category":"dining","amount_cents":2700,"percent":47.4,"entry_count":1}]}
        """.utf8)
        let result = try APIClient.decode(APICategorySpending.self, status: 200, data: body)
        #expect(result.totalCents == 5700 && result.entryCount == 4)
        #expect(result.categories.map(\.category) == ["groceries", "dining"])
        #expect(result.categories.first?.percent == 52.6)
    }

    @Test func decodesAnEmptyRange() throws {
        let body = Data(#"{"from":"2026-01-01","to":"2026-01-31","total_cents":0,"entry_count":0,"categories":[]}"#.utf8)
        #expect(try APIClient.decode(APICategorySpending.self, status: 200, data: body).categories.isEmpty)
    }

    @Test func readyMadeRangesCoverTheRightDays() throws {
        // Tuesday Nov 24, 2026, noon in Toronto.
        let now = try #require(calendar.date(from: DateComponents(year: 2026, month: 11, day: 24, hour: 12)))
        func days(_ range: SpendingRange) -> [String]? {
            range.dates(now: now, calendar: calendar).map {
                [CalendarDay.text(from: $0.from, calendar: calendar), CalendarDay.text(from: $0.to, calendar: calendar)]
            }
        }
        #expect(days(.thisWeek) == ["2026-11-23", "2026-11-29"])
        #expect(days(.thisMonth) == ["2026-11-01", "2026-11-30"])
        #expect(days(.last30Days) == ["2026-10-26", "2026-11-24"])
        #expect(days(.thisYear) == ["2026-01-01", "2026-12-31"])
        #expect(days(.custom) == nil)
    }
}

@MainActor
struct SavingsGoalTests {
    private let calendar: Calendar = {
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = TimeZone(identifier: "America/Toronto")!
        return calendar
    }()

    private func goal(saved: Int64, target: Int64 = 150000, daysLeft: Int = 157, weekly: Int64 = 1305) -> APISavingsGoal {
        APISavingsGoal(id: 3, name: "New laptop", targetAmountCents: target, targetDate: "2027-04-30",
                       createdAt: "2026-11-24T18:05:00Z", savedCents: saved, remainingCents: max(target - saved, 0),
                       percentComplete: Int(saved * 100 / target), isComplete: saved >= target,
                       contributionCount: saved > 0 ? 1 : 0, daysLeft: daysLeft, weeklyNeededCents: weekly)
    }

    @Test func decodesTheDocumentedGoal() throws {
        let body = Data("""
        {"items":[{"id":3,"name":"New laptop","target_amount_cents":150000,"target_date":"2027-04-30",
                   "created_at":"2026-11-24T18:05:00Z","saved_cents":120000,"remaining_cents":30000,
                   "percent_complete":80,"is_complete":false,"contribution_count":4,"days_left":157,
                   "weekly_needed_cents":1305}]}
        """.utf8)
        let decoded = try APIClient.decode(APIPage<APISavingsGoal>.self, status: 200, data: body).items
        #expect(decoded == [goal(saved: 120000).withContributions(4)])
    }

    @Test func requestSendsExactlyTheAcceptedFields() throws {
        let data = try JSONEncoder().encode(SavingsGoalRequest(name: "Trip", targetAmountCents: 50000,
                                                               targetDate: "2027-05-01"))
        let object = try #require(JSONSerialization.jsonObject(with: data) as? [String: Any])
        #expect(Set(object.keys) == ["name", "target_amount_cents", "target_date"])
    }

    @Test func cardWordingFollowsProgress() {
        #expect(SavingsGoalText.progress(goal(saved: 120000)) == 0.8)
        #expect(SavingsGoalText.pace(goal(saved: 0)) == "Save \(Money.decimal(1305).currency()) a week to reach it on time")
        #expect(SavingsGoalText.pace(goal(saved: 150000, weekly: 0)) == "Goal reached!")
        #expect(SavingsGoalText.pace(goal(saved: 100000, daysLeft: 0, weekly: 50000))
                == "\(Money.decimal(50000).currency()) still to save")
    }

    @Test func deadlineLine() {
        let line = SavingsGoalText.deadline(goal(saved: 0), calendar: calendar)
        #expect(line.hasPrefix("By ") && line.contains("2027") && line.hasSuffix("157 days left"))
        #expect(SavingsGoalText.deadline(goal(saved: 0, daysLeft: 1), calendar: calendar).hasSuffix("1 day left"))
        #expect(SavingsGoalText.deadline(goal(saved: 0, daysLeft: 0), calendar: calendar).hasSuffix("date passed"))
    }
}

private extension APISavingsGoal {
    func withContributions(_ count: Int) -> APISavingsGoal {
        APISavingsGoal(id: id, name: name, targetAmountCents: targetAmountCents, targetDate: targetDate,
                       createdAt: createdAt, savedCents: savedCents, remainingCents: remainingCents,
                       percentComplete: percentComplete, isComplete: isComplete, contributionCount: count,
                       daysLeft: daysLeft, weeklyNeededCents: weeklyNeededCents)
    }
}

// MARK: - Live backend

/// The six Sprint 3 features with screens (#8, #10, #12, #17, #23, #26), through the app's own
/// client against backend/scripts/run_local.sh. Skips when the backend isn't running.
final class LiveSprint3Tests: XCTestCase {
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

    /// The backend's "today" is UTC.
    private var todayUTC: String { CalendarDay.text(from: .now, calendar: BudgetPeriod.utcCalendar) }

    // #8: weekly and monthly budgets, their current-period reports, edit and delete.
    @MainActor
    func testWeeklyAndMonthlyBudgets() async throws {
        try await requireBackend()
        let user = try await account("Budgeter")
        let period = BudgetPeriod.current()

        let weekly = try await api.createBudget(token: user.token, budget: BudgetRequest(
            name: "Week", frequency: "weekly",
            categories: [.init(category: "dining", plannedAmountCents: 5000), .init(category: "other", plannedAmountCents: 1000)]))
        let monthly = try await api.createBudget(token: user.token, budget: BudgetRequest(
            name: "Month", frequency: "monthly",
            categories: [.init(category: "dining", plannedAmountCents: 20000), .init(category: "other", plannedAmountCents: 5000)]))
        XCTAssertEqual(weekly.budgetFrequency, .weekly)
        XCTAssertEqual(monthly.budgetFrequency, .monthly)
        let listed = try await api.budgets(token: user.token)
        XCTAssertEqual(Set(listed.map(\.id)), [weekly.id, monthly.id])

        // An expense linked to the weekly budget counts in this week's report.
        let lunch = try await api.createPersonalExpense(token: user.token, expense: PersonalExpenseRequest(
            title: "Lunch", category: "dining", amountCents: 1500, date: todayUTC, budgetId: weekly.id))
        XCTAssertEqual(lunch.budgetId, weekly.id)
        let weekReport = try await api.weeklyBudgetReport(token: user.token, budgetId: weekly.id,
                                                          weekStart: period.weekStart)
        XCTAssertEqual(weekReport.weekEnd, period.weekEnd)
        XCTAssertEqual(weekReport.totals.actualAmountCents, 1500)
        XCTAssertEqual(weekReport.totals.differenceCents, 4500)
        XCTAssertEqual(weekReport.categories.first { $0.category == "dining" }?.actualAmountCents, 1500)

        let monthReport = try await api.monthlyBudgetReport(token: user.token, budgetId: monthly.id, month: period.month)
        XCTAssertEqual(monthReport.totals.plannedAmountCents, 25000)
        XCTAssertEqual(monthReport.totals.actualAmountCents, 0, "Linked to the weekly budget only")

        // Editing replaces the categories; the frequency is kept.
        let edited = try await api.updateBudget(token: user.token, id: monthly.id, budget: BudgetRequest(
            name: "Month 2", frequency: "monthly", categories: [.init(category: "other", plannedAmountCents: 9000)]))
        XCTAssertEqual(edited.name, "Month 2")
        XCTAssertEqual(edited.plannedCents, 9000)

        // The weekly budget can't be deleted while the lunch is linked to it.
        do {
            try await api.deleteBudget(token: user.token, id: weekly.id)
            XCTFail("Expected budget_in_use")
        } catch APIError.server(409, "budget_in_use", _) {}
        try await api.deleteBudget(token: user.token, id: monthly.id)
        let remaining = try await api.budgets(token: user.token)
        XCTAssertEqual(remaining.map(\.id), [weekly.id])
    }

    // #26: any date range, largest category first; income left out.
    @MainActor
    func testSpendingByCategoryForADateRange() async throws {
        try await requireBackend()
        let user = try await account("Spender")
        for (title, category, cents, date) in [("Groceries", "groceries", 3000, "2026-03-02"),
                                               ("Snacks", "groceries", 500, "2026-03-20"),
                                               ("Dinner", "dining", 2000, "2026-03-15"),
                                               ("Old", "dining", 9999, "2026-02-28")] {
            _ = try await api.createPersonalExpense(token: user.token, expense: PersonalExpenseRequest(
                title: title, category: category, amountCents: Int64(cents), date: date))
        }
        _ = try await api.createPersonalExpense(token: user.token, expense: PersonalExpenseRequest(
            title: "Pay", category: "income", amountCents: 100000, date: "2026-03-10", type: "income"))

        let march = try await api.spendingByCategory(token: user.token, from: "2026-03-01", to: "2026-03-31")
        XCTAssertEqual(march.totalCents, 5500)
        XCTAssertEqual(march.entryCount, 3)
        XCTAssertEqual(march.categories.map(\.category), ["groceries", "dining"])
        XCTAssertEqual(march.categories.first?.entryCount, 2)
        XCTAssertEqual(march.categories.first?.percent ?? 0, 63.6, accuracy: 0.05)

        let empty = try await api.spendingByCategory(token: user.token, from: "2025-01-01", to: "2025-01-31")
        XCTAssertEqual(empty.totalCents, 0)
        XCTAssertTrue(empty.categories.isEmpty)

        do {
            _ = try await api.spendingByCategory(token: user.token, from: "2026-03-31", to: "2026-03-01")
            XCTFail("Expected invalid_date_range")
        } catch APIError.server(400, "invalid_date_range", _) {}
    }

    // #12: create, list, edit and delete a goal; progress comes from the server.
    @MainActor
    func testSavingsGoalLifecycle() async throws {
        try await requireBackend()
        let user = try await account("Saver")
        let goal = try await api.createSavingsGoal(token: user.token, goal: SavingsGoalRequest(
            name: "Laptop", targetAmountCents: 150000, targetDate: "2030-01-01"))
        XCTAssertEqual(goal.savedCents, 0)
        XCTAssertEqual(goal.remainingCents, 150000)
        XCTAssertFalse(goal.isComplete)
        XCTAssertGreaterThan(goal.daysLeft, 0)
        XCTAssertGreaterThan(goal.weeklyNeededCents, 0)

        let soon = try await api.createSavingsGoal(token: user.token, goal: SavingsGoalRequest(
            name: "Trip", targetAmountCents: 20000, targetDate: "2029-06-01"))
        let goals = try await api.savingsGoals(token: user.token)
        XCTAssertEqual(goals.map(\.id), [soon.id, goal.id], "Soonest target date first")

        let edited = try await api.updateSavingsGoal(token: user.token, id: goal.id, goal: SavingsGoalRequest(
            name: "Gaming laptop", targetAmountCents: 200000, targetDate: "2030-01-01"))
        XCTAssertEqual(edited.name, "Gaming laptop")
        XCTAssertEqual(edited.remainingCents, 200000)

        do {
            _ = try await api.createSavingsGoal(token: user.token, goal: SavingsGoalRequest(
                name: "Past", targetAmountCents: 100, targetDate: "2020-01-01"))
            XCTFail("Expected target_date_in_past")
        } catch APIError.server(422, "target_date_in_past", _) {}

        try await api.deleteSavingsGoal(token: user.token, id: soon.id)
        let after = try await api.savingsGoals(token: user.token)
        XCTAssertEqual(after.map(\.id), [goal.id])
    }

    // #10 (with #11's posting): a bill due today is registered and shows up as a transaction.
    @MainActor
    func testRecurringExpenseRegistersAndPostsToday() async throws {
        try await requireBackend()
        let user = try await account("Biller")
        let today = todayUTC
        let bill = try await api.createRecurringExpense(token: user.token, expense: RecurringExpenseRequest(
            title: "Phone", category: "utilities", amountCents: 5500, frequency: "monthly", startDate: today))
        XCTAssertGreaterThan(bill.nextDueDate, today, "Today's occurrence posts immediately")
        let listed = try await api.recurringExpenses(token: user.token)
        XCTAssertEqual(listed.map(\.id), [bill.id])

        let entries = try await api.personalExpenses(token: user.token)
        let posted = try XCTUnwrap(entries.first { $0.title == "Phone" })
        XCTAssertEqual(posted.sourceType, "recurring")
        XCTAssertEqual(posted.date, today)
        XCTAssertTrue(posted.isEditable)

        try await api.deleteRecurringExpense(token: user.token, id: bill.id)
        let afterDelete = try await api.recurringExpenses(token: user.token)
        XCTAssertTrue(afterDelete.isEmpty)
        let kept = try await api.personalExpenses(token: user.token)
        XCTAssertTrue(kept.contains { $0.id == posted.id }, "Posted entries stay after the schedule is deleted")
    }

    // #23 and #17: the month-end report includes a group expense with a receipt on it,
    // and the group share shows as a read-only transaction.
    @MainActor
    func testMonthEndReportWithAGroupExpenseAndReceipt() async throws {
        try await requireBackend()
        let payer = try await account("Host")
        let friend = try await account("Guest")
        let group = try await api.createGroup(token: payer.token, name: "Dinner club")
        _ = try await api.addMember(token: payer.token, groupId: group.id,
                                    lookup: MemberLookupRequest(username: friend.user.username))
        let expense = try await api.createExpense(token: payer.token, groupId: group.id, expense: ExpenseCreateRequest(
            title: "Pizza", description: nil, amountCents: 4000, paidByUserId: payer.user.id,
            splits: Money.equalSplits(amountCents: 4000, userIds: [payer.user.id, friend.user.id])))
        let png = Data([0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A]) + Data(repeating: 1, count: 512)
        _ = try await api.uploadReceipt(token: payer.token, groupId: group.id, expenseId: expense.id,
                                        file: ReceiptFile(filename: "pizza.png", contentType: "image/png", data: png))
        let receipt = try await api.receipt(token: friend.token, groupId: group.id, expenseId: expense.id)
        XCTAssertEqual(receipt.data, png)

        _ = try await api.createPersonalExpense(token: friend.token, expense: PersonalExpenseRequest(
            title: "Pay", category: "income", amountCents: 10000, date: todayUTC, type: "income"))
        let month = BudgetPeriod.current().month
        let report = try await api.monthEndReport(token: friend.token, month: month)
        XCTAssertEqual(report.month, month)
        XCTAssertEqual(report.incomeCents, 10000)
        XCTAssertEqual(report.spentCents, 2000, "The friend's share counts as their spending")
        XCTAssertEqual(report.netCents, 8000)
        let activity = try XCTUnwrap(report.groups.first { $0.groupId == group.id })
        XCTAssertEqual(activity.expenseCount, 1)
        XCTAssertEqual(activity.yourShareCents, 2000)
        XCTAssertEqual(activity.netCents, -2000)

        let friendsEntries = try await api.personalExpenses(token: friend.token)
        let share = try XCTUnwrap(friendsEntries.first { $0.title == "Pizza" })
        XCTAssertEqual(share.sourceType, "group_share")
        XCTAssertFalse(share.isEditable)
    }
}

// MARK: - Custom split autofill

@MainActor
struct SplitAutofillTests {
    private let everyone: [Int64] = [1, 2, 3, 4]

    @Test func nothingTypedSplitsTheWholeTotalEqually() {
        #expect(SplitAutofill.autoShares(totalCents: 10000, memberIds: everyone, typed: [:])
                == [1: 2500, 2: 2500, 3: 2500, 4: 2500])
    }

    @Test func theRestIsSharedBetweenEveryoneNotTyped() {
        // $100 with $30 typed for the first person: (100 - 30) / 3, leftover cent to the first.
        let shares = SplitAutofill.autoShares(totalCents: 10000, memberIds: everyone, typed: [1: "30"])
        #expect(shares == [2: 2334, 3: 2333, 4: 2333])
        #expect(shares.values.reduce(0, +) + 3000 == 10000)
    }

    @Test func clearingAFieldPutsThatPersonBackInTheShare() {
        let shares = SplitAutofill.autoShares(totalCents: 10000, memberIds: everyone, typed: [1: "30", 2: ""])
        #expect(shares[2] == 2334)
    }

    @Test func zeroLeavesSomeoneOutAndTheOthersShareMore() {
        let shares = SplitAutofill.autoShares(totalCents: 9000, memberIds: everyone, typed: [4: "0"])
        #expect(shares == [1: 3000, 2: 3000, 3: 3000])
        #expect(SplitAutofill.isZero("0") && SplitAutofill.isZero("0.00") && SplitAutofill.isZero(" 0,0 "))
        #expect(!SplitAutofill.isZero("") && !SplitAutofill.isZero(".") && !SplitAutofill.isZero("0.5"))
    }

    @Test func nothingLeftOrOverTheTotalGivesNoShares() {
        #expect(SplitAutofill.autoShares(totalCents: 10000, memberIds: everyone, typed: [1: "100"]).values.allSatisfy { $0 == 0 })
        #expect(SplitAutofill.autoShares(totalCents: 10000, memberIds: everyone, typed: [1: "120"]).values.allSatisfy { $0 == 0 })
        #expect(SplitAutofill.typedCents([1: "120", 2: "1.5"]) == 12150)
    }

    @Test func unfinishedTextAndAMissingTotal() {
        // "." mid-typing counts as nothing yet, so the others still share all of it.
        #expect(SplitAutofill.autoShares(totalCents: 900, memberIds: [1, 2, 3], typed: [1: "."]) == [2: 450, 3: 450])
        #expect(SplitAutofill.autoShares(totalCents: nil, memberIds: [1, 2], typed: [:]) == [1: 0, 2: 0])
    }

    @Test func centsSmallerThanThePeopleStillAddUp() {
        let shares = SplitAutofill.autoShares(totalCents: 2, memberIds: [1, 2, 3], typed: [:])
        #expect(shares == [1: 1, 2: 1, 3: 0])
    }
}
