//
//  MonthEndReportModels.swift
//  MoneyMate
//
//  Month navigation and the wording the Reports screen uses for the end-of-month report.
//  All totals arrive already calculated from GET /api/v1/reports/month-end.
//

import Foundation

enum ReportMonth {
    /// "2026-11" shifted by whole months, e.g. -1 -> "2026-10". Unchanged if malformed.
    static func shifted(_ month: String, by months: Int, calendar: Calendar = .current) -> String {
        guard let start = DashboardAnalytics.monthStart(month, calendar: calendar),
              let moved = calendar.date(byAdding: .month, value: months, to: start) else { return month }
        return DashboardAnalytics.monthKey(moved, calendar: calendar)
    }
}

enum MonthEndReportText {
    /// "$84.00 less than last month", "$12.00 more than last month" or "Same as last month".
    static func spendingComparison(_ report: APIMonthEndReport) -> String {
        let change = report.spentCents - report.previousMonthSpentCents
        guard change != 0 else { return "Same as last month" }
        let amount = Money.decimal(abs(change)).currency()
        return change < 0 ? "\(amount) less than last month" : "\(amount) more than last month"
    }

    /// Share of `total`, 0...1. Zero when there is nothing to divide.
    static func share(_ cents: Int64, of total: Int64) -> Double {
        total > 0 ? Double(cents) / Double(total) : 0
    }

    /// "Under budget by $22.00", "Over budget by $5.00" or "Right on budget".
    static func budgetStatus(_ totals: APIBudgetReport.Line) -> String {
        if totals.differenceCents > 0 { return "Under budget by \(Money.decimal(totals.differenceCents).currency())" }
        if totals.differenceCents < 0 { return "Over budget by \(Money.decimal(-totals.differenceCents).currency())" }
        return "Right on budget"
    }

    static func overspentCategories(_ budget: APIBudgetReport) -> [APIBudgetReport.Line] {
        budget.categories.filter { $0.differenceCents < 0 }
    }

    /// "3 expenses · $120.00 in total · you paid $15.00 back", or "No activity this month".
    static func groupActivity(_ group: APIMonthEndReport.GroupActivity) -> String {
        var parts: [String] = []
        if group.expenseCount > 0 {
            parts.append("\(group.expenseCount) \(group.expenseCount == 1 ? "expense" : "expenses")")
            parts.append("\(Money.decimal(group.groupSpentCents).currency()) in total")
            parts.append("your share \(Money.decimal(group.yourShareCents).currency())")
        }
        if group.settlementsPaidCents > 0 {
            parts.append("you paid \(Money.decimal(group.settlementsPaidCents).currency()) back")
        }
        if group.settlementsReceivedCents > 0 {
            parts.append("you got \(Money.decimal(group.settlementsReceivedCents).currency()) back")
        }
        return parts.isEmpty ? "No activity this month" : parts.joined(separator: " · ")
    }
}
