//
//  PersonalExpenseModels.swift
//  MoneyMate
//
//  Turns the backend's personal expenses into what the Transactions screen shows:
//  month sections, the summary card, and search/filter. Kept free of SwiftUI so it can be tested.
//

import Foundation

extension TransactionCategory {
    /// Spending categories the backend accepts (everything except income).
    static let spending: [TransactionCategory] = allCases.filter { $0 != .income }

    /// Unknown names fall back to `.other` so a newer backend can't break the screen.
    init(serverName: String) {
        self = TransactionCategory(rawValue: serverName) ?? .other
    }
}

/// Converts between the backend's "YYYY-MM-DD" day strings and local dates.
/// Local midnight is used so a day never shifts because of the time zone.
enum CalendarDay {
    static func date(from text: String, calendar: Calendar = .current) -> Date? {
        let parts = text.split(separator: "-").compactMap { Int($0) }
        guard parts.count == 3 else { return nil }
        return calendar.date(from: DateComponents(year: parts[0], month: parts[1], day: parts[2]))
    }

    static func text(from date: Date, calendar: Calendar = .current) -> String {
        let parts = calendar.dateComponents([.year, .month, .day], from: date)
        return String(format: "%04d-%02d-%02d", parts.year ?? 0, parts.month ?? 0, parts.day ?? 0)
    }
}

enum PersonalExpenseLedger {
    /// Expenses are money going out, so rows show negative amounts.
    static func item(_ expense: APIPersonalExpense, calendar: Calendar = .current) -> TransactionItem {
        TransactionItem(merchant: expense.title,
                        category: TransactionCategory(serverName: expense.category),
                        date: CalendarDay.date(from: expense.date, calendar: calendar) ?? .now,
                        amount: -Money.decimal(expense.amountCents),
                        expenseId: expense.id)
    }

    /// Only expenses matching the filter and search text (title or category, case-insensitive).
    static func visible(_ expenses: [APIPersonalExpense], filter: TransactionFilter,
                        search: String) -> [APIPersonalExpense] {
        guard filter != .income else { return [] }
        let query = search.trimmingCharacters(in: .whitespaces)
        guard !query.isEmpty else { return expenses }
        return expenses.filter {
            $0.title.localizedCaseInsensitiveContains(query) || $0.category.localizedCaseInsensitiveContains(query)
        }
    }

    /// One section per month, newest month first; rows newest day first.
    static func sections(_ expenses: [APIPersonalExpense], calendar: Calendar = .current) -> [TransactionSection] {
        let items = expenses.map { item($0, calendar: calendar) }
        let byMonth = Dictionary(grouping: items) { calendar.dateComponents([.year, .month], from: $0.date) }
        // Name months with the same calendar used to group them, or a month can be labelled
        // as the previous one when the device's time zone differs.
        var monthName = Date.FormatStyle.dateTime.month(.wide).year()
        monthName.calendar = calendar
        monthName.timeZone = calendar.timeZone
        return byMonth.keys
            .compactMap { key in calendar.date(from: key).map { (key, $0) } }
            .sorted { $0.1 > $1.1 }
            .map { key, monthStart in
                let rows = (byMonth[key] ?? []).sorted {
                    $0.date != $1.date ? $0.date > $1.date : ($0.expenseId ?? 0) > ($1.expenseId ?? 0)
                }
                return TransactionSection(title: monthStart.formatted(monthName),
                                          total: rows.reduce(0) { $0 + $1.amount },
                                          transactions: rows)
            }
    }

    /// There is no income tracking yet, so income is zero and the net balance is minus spending.
    /// `netChange` compares this month's net with last month's (0 when last month had no spending).
    static func summary(_ expenses: [APIPersonalExpense], now: Date = .now,
                        calendar: Calendar = .current) -> TransactionsSummary {
        let total = expenses.reduce(Decimal(0)) { $0 + Money.decimal($1.amountCents) }
        func spent(monthsAgo: Int) -> Int64 {
            guard let month = calendar.date(byAdding: .month, value: -monthsAgo, to: now) else { return 0 }
            return expenses
                .filter { expense in
                    CalendarDay.date(from: expense.date, calendar: calendar)
                        .map { calendar.isDate($0, equalTo: month, toGranularity: .month) } ?? false
                }
                .reduce(0) { $0 + $1.amountCents }
        }
        let thisMonth = spent(monthsAgo: 0)
        let lastMonth = spent(monthsAgo: 1)
        // Net is minus spending, so spending less than last month is a positive change.
        let change = lastMonth == 0 ? 0 : Double(lastMonth - thisMonth) / Double(lastMonth)
        return TransactionsSummary(totalIncome: 0, totalExpenses: total, netBalance: -total, netChange: change)
    }
}
