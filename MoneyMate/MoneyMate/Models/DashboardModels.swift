//
//  DashboardModels.swift
//  MoneyMate
//
//  Created by Yazan Shehada on 08/10/2026.
//
//  Display models for the Dashboard. DashboardSummary mirrors the headline
//  numbers from GET /api/v1/dashboard; the derived parts of the screen live in
//  DashboardAnalytics. Nothing here invents data.
//

import Foundation
import SwiftUI

struct DashboardSummary {
    /// The month these numbers are for, as "YYYY-MM".
    let month: String
    let monthTitle: String
    let spent: Decimal
    /// The user's own entries, i.e. `spent` minus their share of group expenses.
    let personalSpent: Decimal
    /// The user's share of group expenses this month.
    let groupShare: Decimal
    let income: Decimal
    let budget: Decimal?
    /// Nil when there is no budget. Negative when over budget.
    let remaining: Decimal?
    /// Spending the monthly budget is measured against: the month's spending, or the budget
    /// month's when the user's budget month starts on another day.
    let budgetSpent: Decimal
    /// Last day of a budget month that isn't the calendar month ("YYYY-MM-DD"); nil otherwise.
    let budgetPeriodEnd: String?
    let groupBalances: [GroupBalance]

    init(month: String,
         spent: Decimal,
         personalSpent: Decimal = 0,
         groupShare: Decimal = 0,
         income: Decimal,
         budget: Decimal? = nil,
         remaining: Decimal? = nil,
         budgetSpent: Decimal? = nil,
         budgetPeriodEnd: String? = nil,
         groupBalances: [GroupBalance] = []) {
        self.month = month
        self.monthTitle = Self.monthTitle(month)
        self.spent = spent
        self.personalSpent = personalSpent
        self.groupShare = groupShare
        self.income = income
        self.budget = budget
        self.remaining = remaining
        self.budgetSpent = budgetSpent ?? spent
        self.budgetPeriodEnd = budgetPeriodEnd
        self.groupBalances = groupBalances
    }

    var isOverBudget: Bool { (remaining ?? 0) < 0 }

    var progress: Double {
        guard let budget, budget > 0 else { return 0 }
        return NSDecimalNumber(decimal: budgetSpent / budget).doubleValue
    }

    /// True once there is a split worth showing, i.e. some of the month's
    /// spending came from groups rather than the user's own entries.
    var hasGroupSpending: Bool { groupShare > 0 }
}

extension DashboardSummary {
    init(_ api: APIDashboard) {
        self.init(month: api.month,
                  spent: Money.decimal(api.totalSpentCents),
                  personalSpent: Money.decimal(api.personalSpentCents),
                  groupShare: Money.decimal(api.groupShareCents),
                  income: Money.decimal(api.totalIncomeCents),
                  budget: api.budgetCents.map(Money.decimal),
                  remaining: api.remainingBudgetCents.map(Money.decimal),
                  budgetSpent: api.budgetSpentCents.map(Money.decimal),
                  // A budget month starting on the 1st is just the calendar month.
                  budgetPeriodEnd: api.budgetPeriodStart.map { $0.hasSuffix("-01") } == false
                      ? api.budgetPeriodEnd : nil,
                  groupBalances: api.groups.map {
                      GroupBalance(name: $0.name, icon: "person.2.fill",
                                   color: Theme.purple, amount: Money.decimal($0.netCents))
                  })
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
    /// Share of the month's spending, 0...1.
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

struct MonthlyCashFlow: Identifiable {
    let id = UUID()
    let month: String
    let income: Double
    let expenses: Double
}
