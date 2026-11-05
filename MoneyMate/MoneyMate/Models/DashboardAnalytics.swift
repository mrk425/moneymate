//
//  DashboardAnalytics.swift
//  MoneyMate
//
//  The parts of the dashboard the backend does not send pre-calculated.
//  GET /api/v1/dashboard gives the headline numbers (spending, budget, group
//  balances); the category breakdown, recent rows, cash-flow chart, insights
//  and the list of months come from the user's own entries
//  (GET /api/v1/personal-expenses) and are worked out here.
//  Free of SwiftUI so it can be unit tested, same as PersonalExpenseLedger.
//

import Foundation

/// Everything on the dashboard that is derived from the entry list.
struct DashboardInsights {
    var spending: [CategorySpending] = []
    var recent: [TransactionItem] = []
    var cashFlow: [MonthlyCashFlow] = []
    var insights: [CategoryInsight] = []
    /// Months the picker offers, newest first, as "YYYY-MM".
    var months: [String] = []
}

enum DashboardAnalytics {

    // MARK: - Months

    /// "2026-11" for a date, in the given calendar.
    static func monthKey(_ date: Date, calendar: Calendar = .current) -> String {
        let parts = calendar.dateComponents([.year, .month], from: date)
        return String(format: "%04d-%02d", parts.year ?? 0, parts.month ?? 0)
    }

    /// The first day of a "YYYY-MM" month. Nil for anything malformed.
    static func monthStart(_ month: String, calendar: Calendar = .current) -> Date? {
        let parts = month.split(separator: "-").compactMap { Int($0) }
        guard parts.count == 2, (1...12).contains(parts[1]) else { return nil }
        return calendar.date(from: DateComponents(year: parts[0], month: parts[1], day: 1))
    }

    static func currentMonth(now: Date = .now, calendar: Calendar = .current) -> String {
        monthKey(now, calendar: calendar)
    }

    /// The "YYYY-MM" an entry falls in, read straight off its "YYYY-MM-DD" date.
    static func month(of expense: APIPersonalExpense) -> String? {
        let parts = expense.date.split(separator: "-")
        guard parts.count == 3, parts[0].count == 4, parts[1].count == 2 else { return nil }
        return "\(parts[0])-\(parts[1])"
    }

    /// Every month the user has entries in, newest first. `current` is always
    /// included so the picker can still show the month being viewed when it is empty.
    static func availableMonths(_ expenses: [APIPersonalExpense], including current: String) -> [String] {
        Set(expenses.compactMap(month(of:))).union([current]).sorted(by: >)
    }

    // MARK: - Spending by category

    /// Each category's share of the month's spending, biggest first. Income is ignored.
    /// Anything past `limit` named categories is rolled into "Other" so the donut stays readable.
    static func spendingByCategory(_ expenses: [APIPersonalExpense], month: String,
                                   limit: Int = 5) -> [CategorySpending] {
        let totals = categoryTotals(expenses, month: month)
        let total = totals.values.reduce(Int64(0), +)
        guard total > 0 else { return [] }

        let ranked = totals
            .filter { $0.key != .other }
            .sorted { $0.value != $1.value ? $0.value > $1.value : $0.key.rawValue < $1.key.rawValue }

        let kept = ranked.prefix(limit)
        let rolled = ranked.dropFirst(limit).reduce(totals[.other] ?? 0) { $0 + $1.value }

        var result = kept.map { CategorySpending(category: $0.key, share: Double($0.value) / Double(total)) }
        if rolled > 0 {
            result.append(CategorySpending(category: .other, share: Double(rolled) / Double(total)))
        }
        return result
    }

    // MARK: - Recent entries

    /// The newest entries across all months, newest first.
    static func recentEntries(_ expenses: [APIPersonalExpense], limit: Int = 4,
                              calendar: Calendar = .current) -> [TransactionItem] {
        expenses
            .sorted { $0.date != $1.date ? $0.date > $1.date : $0.id > $1.id }
            .prefix(limit)
            .map { PersonalExpenseLedger.item($0, calendar: calendar) }
    }

    // MARK: - Income vs expenses

    /// Income and spending per month for the `months` ending at `month`, oldest first.
    /// Months with no entries are kept as zeroes so the bars stay evenly spaced.
    static func cashFlow(_ expenses: [APIPersonalExpense], endingAt month: String, months: Int = 6,
                         calendar: Calendar = .current) -> [MonthlyCashFlow] {
        guard months > 0, let end = monthStart(month, calendar: calendar) else { return [] }

        var totals: [String: (income: Int64, spending: Int64)] = [:]
        for expense in expenses {
            guard let key = self.month(of: expense) else { continue }
            var entry = totals[key] ?? (0, 0)
            if expense.isIncome { entry.income += expense.amountCents } else { entry.spending += expense.amountCents }
            totals[key] = entry
        }

        var label = Date.FormatStyle.dateTime.month(.abbreviated)
        label.calendar = calendar
        label.timeZone = calendar.timeZone

        return (0..<months).reversed().compactMap { offset in
            guard let date = calendar.date(byAdding: .month, value: -offset, to: end) else { return nil }
            let entry = totals[monthKey(date, calendar: calendar)] ?? (0, 0)
            return MonthlyCashFlow(month: date.formatted(label),
                                   income: dollars(entry.income),
                                   expenses: dollars(entry.spending))
        }
    }

    // MARK: - Insights

    /// The categories that moved most between last month and `month`, biggest change first.
    /// Empty when there is nothing to compare against.
    static func insights(_ expenses: [APIPersonalExpense], month: String, limit: Int = 3,
                         calendar: Calendar = .current) -> [CategoryInsight] {
        guard let start = monthStart(month, calendar: calendar),
              let lastMonth = calendar.date(byAdding: .month, value: -1, to: start) else { return [] }

        let now = categoryTotals(expenses, month: month)
        let before = categoryTotals(expenses, month: monthKey(lastMonth, calendar: calendar))
        guard !before.isEmpty else { return [] }

        return before
            .compactMap { entry -> (insight: CategoryInsight, size: Double)? in
                guard entry.value > 0 else { return nil }
                let category = entry.key
                let change = Double((now[category] ?? 0) - entry.value) / Double(entry.value)
                guard abs(change) >= 0.01 else { return nil }
                let insight = CategoryInsight(
                    category: category,
                    headline: abs(change).formatted(.percent.precision(.fractionLength(0))),
                    detail: "\(category.title) spending \(change < 0 ? "decreased" : "increased") vs last month",
                    isPositive: change < 0)
                return (insight, abs(change))
            }
            .sorted { $0.size != $1.size ? $0.size > $1.size : $0.insight.category.rawValue < $1.insight.category.rawValue }
            .prefix(limit)
            .map(\.insight)
    }

    // MARK: - Everything at once

    static func make(from expenses: [APIPersonalExpense], month: String,
                     calendar: Calendar = .current) -> DashboardInsights {
        DashboardInsights(
            spending: spendingByCategory(expenses, month: month),
            recent: recentEntries(expenses, calendar: calendar),
            cashFlow: cashFlow(expenses, endingAt: month, calendar: calendar),
            insights: insights(expenses, month: month, calendar: calendar),
            months: availableMonths(expenses, including: month))
    }

    // MARK: - Helpers

    /// Cents spent per category in one month. Income is left out.
    private static func categoryTotals(_ expenses: [APIPersonalExpense],
                                       month: String) -> [TransactionCategory: Int64] {
        var totals: [TransactionCategory: Int64] = [:]
        for expense in expenses where !expense.isIncome && self.month(of: expense) == month {
            totals[TransactionCategory(serverName: expense.category), default: 0] += expense.amountCents
        }
        return totals
    }

    private static func dollars(_ cents: Int64) -> Double {
        Double(cents) / 100
    }
}
