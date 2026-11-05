//
//  PersonalExpenseModels.swift
//  MoneyMate
//
//  Turns the backend's personal income and expenses into what the Transactions screen shows:
//  month sections, the summary card, and search/filter. Kept free of SwiftUI so it can be tested.
//

import Foundation

enum EntryType: String, CaseIterable, Identifiable {
    case expense, income

    var id: Self { self }
    var title: String { rawValue.capitalized }

    /// The categories the backend accepts for this type.
    var categories: [TransactionCategory] {
        self == .income ? TransactionCategory.earning : TransactionCategory.spending
    }
}

extension TransactionCategory {
    /// Spending categories the backend accepts (everything except income).
    static let spending: [TransactionCategory] = allCases.filter { $0 != .income }
    static let earning: [TransactionCategory] = [.income, .other]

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
    /// Income rows show positive amounts and expense rows negative ones.
    static func item(_ expense: APIPersonalExpense, calendar: Calendar = .current) -> TransactionItem {
        let amount = Money.decimal(expense.amountCents)
        return TransactionItem(merchant: expense.title,
                               category: TransactionCategory(serverName: expense.category),
                               date: CalendarDay.date(from: expense.date, calendar: calendar) ?? .now,
                               amount: expense.isIncome ? amount : -amount,
                               expenseId: expense.id)
    }

    /// Only entries matching the filter and search text (title or category, case-insensitive).
    static func visible(_ expenses: [APIPersonalExpense], filter: TransactionFilter,
                        search: String) -> [APIPersonalExpense] {
        let matchingType = switch filter {
        case .all: expenses
        case .income: expenses.filter(\.isIncome)
        case .expenses: expenses.filter { !$0.isIncome }
        }
        let query = search.trimmingCharacters(in: .whitespaces)
        guard !query.isEmpty else { return matchingType }
        return matchingType.filter {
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

    /// Net balance is income minus spending. `netChange` compares this month's net with last
    /// month's, relative to last month's size (0 when last month had no entries).
    static func summary(_ expenses: [APIPersonalExpense], now: Date = .now,
                        calendar: Calendar = .current) -> TransactionsSummary {
        let income = expenses.filter(\.isIncome).reduce(Decimal(0)) { $0 + Money.decimal($1.amountCents) }
        let spending = expenses.filter { !$0.isIncome }.reduce(Decimal(0)) { $0 + Money.decimal($1.amountCents) }
        func net(monthsAgo: Int) -> Int64 {
            guard let month = calendar.date(byAdding: .month, value: -monthsAgo, to: now) else { return 0 }
            return expenses
                .filter { expense in
                    CalendarDay.date(from: expense.date, calendar: calendar)
                        .map { calendar.isDate($0, equalTo: month, toGranularity: .month) } ?? false
                }
                .reduce(0) { $0 + ($1.isIncome ? $1.amountCents : -$1.amountCents) }
        }
        let thisMonth = net(monthsAgo: 0)
        let lastMonth = net(monthsAgo: 1)
        let change = lastMonth == 0 ? 0 : Double(thisMonth - lastMonth) / Double(abs(lastMonth))
        return TransactionsSummary(totalIncome: income, totalExpenses: spending,
                                   netBalance: income - spending, netChange: change)
    }
}
