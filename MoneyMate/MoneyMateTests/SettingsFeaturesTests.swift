//
//  SettingsFeaturesTests.swift
//  MoneyMateTests
//
//  The settings that now do something: Currency, Budget month starts on (the BudgetPeriod
//  tests are in BudgetsGoalsSpendingTests), Lock with Face ID, and the weekly summary and bill
//  reminder alerts the backend writes.
//

import Foundation
import Testing
import XCTest
@testable import MoneyMate

@MainActor
struct SettingsFeaturesTests {
    // MARK: Currency

    @Test func amountsUseTheChosenCurrency() {
        let amount = Decimal(string: "1234.5")!
        #expect(amount.currency(code: "USD") == "$1,234.50")
        #expect(amount.currency(code: "CAD").contains("1,234.50"))
        #expect(amount.currency(code: "CAD") != amount.currency(code: "USD"))
        #expect(amount.currency(code: "EUR").contains("€"))
        #expect(amount.currency(code: "GBP").contains("£"))
        #expect(Decimal(-5).currency(code: "EUR", signed: true).hasPrefix("-"))
    }

    @Test func unusableCurrencyCodesFallBackToUSD() {
        #expect(DisplayCurrency.validCode("cad") == "CAD")
        #expect(DisplayCurrency.validCode("") == "USD")
        #expect(DisplayCurrency.validCode("EURO") == "USD")
        #expect(DisplayCurrency.validCode("U$D") == "USD")
    }

    // MARK: Budget month on the dashboard

    private func dashboard(periodStart: String?, periodEnd: String?, budgetSpent: Int64?) throws -> DashboardSummary {
        var fields = """
        "month":"2026-11","total_spent_cents":50000,"personal_spent_cents":50000,"group_share_cents":0,
        "total_income_cents":0,"budget_cents":100000,"remaining_budget_cents":80000,"groups":[]
        """
        if let periodStart, let periodEnd, let budgetSpent {
            fields += #","budget_period_start":"\#(periodStart)","budget_period_end":"\#(periodEnd)","budget_spent_cents":\#(budgetSpent)"#
        }
        let api = try APIClient.decode(APIDashboard.self, status: 200, data: Data("{\(fields)}".utf8))
        return DashboardSummary(api)
    }

    @Test func dashboardMeasuresTheBudgetMonth() throws {
        let shifted = try dashboard(periodStart: "2026-11-15", periodEnd: "2026-12-14", budgetSpent: 20000)
        #expect(shifted.budgetPeriodEnd == "2026-12-14")
        #expect(shifted.budgetSpent == 200)
        #expect(shifted.progress == 0.2)

        // A budget month starting on the 1st is the calendar month: nothing changes.
        let calendar = try dashboard(periodStart: "2026-11-01", periodEnd: "2026-11-30", budgetSpent: 50000)
        #expect(calendar.budgetPeriodEnd == nil)
        #expect(calendar.progress == 0.5)

        // An older server without the new fields still decodes and behaves as before.
        let older = try dashboard(periodStart: nil, periodEnd: nil, budgetSpent: nil)
        #expect(older.budgetPeriodEnd == nil && older.budgetSpent == 500)
    }

    // MARK: Lock with Face ID

    private func user(faceIDLock: Bool, currency: String = "USD") -> APIUser {
        var preferences = UserPreferences()
        preferences.faceIDLock = faceIDLock
        preferences.currency = currency
        return APIUser(id: 1, name: "Lock Test", email: "lock@example.com", username: "lock",
                       preferences: preferences, createdAt: "2026-10-01T12:00:00Z")
    }

    @Test func locksOnlyWhenTheSettingIsOn() {
        let locked = SessionStore(previewUser: user(faceIDLock: true))
        #expect(!locked.isLocked, "signing in with a password doesn't lock")
        locked.lockIfEnabled()
        #expect(locked.isLocked)
        locked.unlock()
        #expect(!locked.isLocked)
        locked.lockIfEnabled()
        locked.signOut()
        #expect(!locked.isLocked, "signing out clears the lock")

        let open = SessionStore(previewUser: user(faceIDLock: false))
        open.lockIfEnabled()
        #expect(!open.isLocked)
    }

    // MARK: Scheduled alerts

    @Test func weeklySummaryAndBillRemindersHaveTheirOwnLook() {
        let summary = NotificationStyle(type: "weekly_summary")
        let reminder = NotificationStyle(type: "bill_reminder")
        #expect(summary.title == "Weekly summary" && summary.icon == "chart.bar.fill")
        #expect(reminder.title == "Bill due soon" && reminder.icon == "calendar.badge.clock")
        // Neither is a budget alert, so the Budgets screen leaves them to the bell.
        let decoded = APINotification(id: 1, type: "bill_reminder", message: "Your Phone payment is due tomorrow.",
                                      isRead: false, createdAt: "2026-11-25T00:00:00Z")
        #expect(!decoded.isBudgetAlert)
    }
}

/// "Budget month starts on" through the app's own client against the running backend.
final class LiveSettingsFeaturesTests: XCTestCase {
    private let api = APIClient()

    private func requireBackend() async throws {
        do {
            _ = try await api.login(email: "nobody@example.com", password: "not a real password")
        } catch APIError.unreachable {
            throw XCTSkip("MoneyMate backend is not running on 127.0.0.1:8080")
        } catch {}
    }

    @MainActor
    func testMonthlyBudgetsFollowTheStartDay() async throws {
        try await requireBackend()
        let suffix = UUID().uuidString.prefix(8).lowercased()
        let session = try await api.register(name: "Month Start", email: "monthstart\(suffix)@example.com",
                                             password: "correct horse battery", username: "monthstart_\(suffix)")
        // A start day on or before today, so the budget month starts on a date that can be logged.
        let today = BudgetPeriod.utcCalendar.component(.day, from: .now)
        var preferences = session.user.preferences
        preferences.monthStartDay = min(28, max(2, today))
        _ = try await api.updateProfile(token: session.token, preferences: preferences)

        let period = BudgetPeriod.current(monthStartDay: preferences.monthStartDay)
        let budget = try await api.createBudget(token: session.token, budget: BudgetRequest(
            name: "Monthly", frequency: "monthly",
            categories: [.init(category: "dining", plannedAmountCents: 10000), .init(category: "other", plannedAmountCents: 1000)]))
        let dayBefore = try XCTUnwrap(CalendarDay.date(from: period.monthStart, calendar: BudgetPeriod.utcCalendar)
            .flatMap { BudgetPeriod.utcCalendar.date(byAdding: .day, value: -1, to: $0) })
        for (cents, date) in [(Int64(1200), period.monthStart),
                              (Int64(3400), CalendarDay.text(from: dayBefore, calendar: BudgetPeriod.utcCalendar))] {
            _ = try await api.createPersonalExpense(token: session.token, expense: PersonalExpenseRequest(
                title: "Meal", category: "dining", amountCents: cents, date: date, budgetId: budget.id))
        }

        // Only the entry inside the budget month counts, in the report and on the dashboard.
        let report = try await api.monthlyBudgetReport(token: session.token, budgetId: budget.id, month: period.month)
        XCTAssertEqual(report.totals.actualAmountCents, 1200)
        let dashboard = try await api.dashboard(token: session.token)
        XCTAssertEqual(dashboard.budgetPeriodStart, period.monthStart)
        XCTAssertEqual(dashboard.budgetPeriodEnd, period.monthEnd)
        XCTAssertEqual(dashboard.budgetSpentCents, 1200)
        XCTAssertEqual(dashboard.remainingBudgetCents, 11000 - 1200)
    }
}
