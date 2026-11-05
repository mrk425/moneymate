//
//  DashboardModels.swift
//  MoneyMate
//
//  Created by Yazan Shehada on 08/10/2026.
//
//  Display-only models for the Dashboard, plus their placeholder data.
//  Same idea as DisplayModels.swift: values arrive already calculated
//  (DashboardSummary from GET /api/v1/dashboard). Nothing here does any maths.
//

import Foundation
import SwiftUI

struct DashboardSummary {
    let monthTitle: String
    let spent: Decimal
    let income: Decimal
    let budget: Decimal?
    /// Nil when there is no budget. Negative when over budget.
    let remaining: Decimal?
    let groupBalances: [GroupBalance]

    var isOverBudget: Bool { (remaining ?? 0) < 0 }

    var progress: Double {
        guard let budget, budget > 0 else { return 0 }
        return NSDecimalNumber(decimal: spent / budget).doubleValue
    }
}

extension DashboardSummary {
    init(_ api: APIDashboard) {
        monthTitle = Self.monthTitle(api.month)
        spent = Money.decimal(api.totalSpentCents)
        income = Money.decimal(api.totalIncomeCents)
        budget = api.budgetCents.map(Money.decimal)
        remaining = api.remainingBudgetCents.map(Money.decimal)
        groupBalances = api.groups.map {
            GroupBalance(name: $0.name, icon: "person.2.fill", color: Theme.purple, amount: Money.decimal($0.netCents))
        }
    }

    /// "2026-11" -> "November 2026".
    static func monthTitle(_ month: String) -> String {
        let parser = DateFormatter()
        parser.locale = Locale(identifier: "en_US_POSIX")
        parser.timeZone = TimeZone(identifier: "UTC")
        parser.dateFormat = "yyyy-MM"
        guard let date = parser.date(from: month) else { return month }
        let display = DateFormatter()
        display.timeZone = parser.timeZone
        display.setLocalizedDateFormatFromTemplate("MMMMyyyy")
        return display.string(from: date)
    }
}

enum DashboardLoadState {
    case loading
    case loaded(DashboardSummary)
    case failed(String)

    var summary: DashboardSummary? {
        if case .loaded(let summary) = self { return summary }
        return nil
    }
}

struct CategorySpending: Identifiable {
    let id = UUID()
    let category: TransactionCategory
    /// Share of this month's spending, 0...1.
    let share: Double
}

struct GroupBalance: Identifiable {
    let id = UUID()
    let name: String
    let icon: String
    let color: Color
    /// Positive: you are owed. Negative: you owe. Zero: settled.
    let amount: Decimal
}

struct UpcomingPayment: Identifiable {
    let id = UUID()
    let name: String
    let icon: String
    let color: Color
    let dueDate: Date
    let amount: Decimal
}

struct MonthlyCashFlow: Identifiable {
    let id = UUID()
    let month: String
    let income: Double
    let expenses: Double
}

// MARK: - Placeholder data

extension SampleData {
    private static func dueDate(month: Int, day: Int) -> Date {
        Calendar.current.date(from: DateComponents(year: 2026, month: month, day: day)) ?? .now
    }

    static let spendingByCategory: [CategorySpending] = [
        CategorySpending(category: .housing, share: 0.51),
        CategorySpending(category: .groceries, share: 0.16),
        CategorySpending(category: .dining, share: 0.12),
        CategorySpending(category: .transportation, share: 0.08),
        CategorySpending(category: .entertainment, share: 0.08),
        CategorySpending(category: .other, share: 0.05),
    ]

    static let groupBalances: [GroupBalance] = [
        GroupBalance(name: "Apartment", icon: "house.fill", color: Theme.orange, amount: 84.20),
        GroupBalance(name: "Montreal Trip", icon: "airplane", color: Theme.purple, amount: -42.50),
        GroupBalance(name: "Weekly Groceries", icon: "cart.fill", color: Theme.green, amount: 0),
    ]

    static let dashboardSummary = DashboardSummary(
        monthTitle: budgetOverview.monthTitle,
        spent: budgetOverview.spent,
        income: transactionsSummary.totalIncome,
        budget: budgetOverview.limit,
        remaining: budgetOverview.remaining,
        groupBalances: groupBalances
    )

    static let upcomingPayments: [UpcomingPayment] = [
        UpcomingPayment(name: "Rent", icon: "house.fill", color: Theme.orange, dueDate: dueDate(month: 10, day: 1), amount: 1_500),
        UpcomingPayment(name: "Spotify", icon: "music.note", color: Theme.green, dueDate: dueDate(month: 10, day: 4), amount: 11.99),
        UpcomingPayment(name: "Phone Bill", icon: "iphone", color: Theme.purple, dueDate: dueDate(month: 10, day: 12), amount: 55),
        UpcomingPayment(name: "Gym", icon: "dumbbell.fill", color: Theme.pink, dueDate: dueDate(month: 10, day: 18), amount: 29.99),
    ]

    static let cashFlow: [MonthlyCashFlow] = [
        MonthlyCashFlow(month: "Jul", income: 3_600, expenses: 2_800),
        MonthlyCashFlow(month: "Aug", income: 3_950, expenses: 3_000),
        MonthlyCashFlow(month: "Sep", income: 4_800, expenses: 2_352),
    ]
}
