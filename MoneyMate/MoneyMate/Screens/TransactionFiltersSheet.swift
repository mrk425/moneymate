//
//  TransactionFiltersSheet.swift
//  MoneyMate
//
//  The filter button on Transactions: narrow the list by category, where an entry came from,
//  and a date range. The backend does the filtering (GET /api/v1/personal-expenses with
//  category, source, from and to); the Income/Expenses pills and search apply on top.
//

import SwiftUI

/// The date choices offered in the filter sheet.
enum TransactionDateRange: String, CaseIterable, Identifiable {
    case anyTime, thisMonth, lastMonth, last3Months, thisYear, custom

    var id: Self { self }

    var title: String {
        switch self {
        case .anyTime: "Any time"
        case .thisMonth: "This month"
        case .lastMonth: "Last month"
        case .last3Months: "Last 3 months"
        case .thisYear: "This year"
        case .custom: "Custom"
        }
    }

    /// First and last day, inclusive, as "YYYY-MM-DD". Nil for any time and custom.
    func days(now: Date = .now, calendar: Calendar = .current) -> (from: String, to: String)? {
        let today = calendar.startOfDay(for: now)
        guard let monthStart = calendar.date(from: calendar.dateComponents([.year, .month], from: today)) else {
            return nil
        }
        func span(_ start: Date?, _ end: Date?) -> (from: String, to: String)? {
            guard let start, let end else { return nil }
            return (CalendarDay.text(from: start, calendar: calendar), CalendarDay.text(from: end, calendar: calendar))
        }
        switch self {
        case .anyTime, .custom:
            return nil
        case .thisMonth:
            return span(monthStart, calendar.date(byAdding: DateComponents(month: 1, day: -1), to: monthStart))
        case .lastMonth:
            return span(calendar.date(byAdding: .month, value: -1, to: monthStart),
                        calendar.date(byAdding: .day, value: -1, to: monthStart))
        case .last3Months:
            // This month and the two before it.
            return span(calendar.date(byAdding: .month, value: -2, to: monthStart),
                        calendar.date(byAdding: DateComponents(month: 1, day: -1), to: monthStart))
        case .thisYear:
            let yearStart = calendar.date(from: calendar.dateComponents([.year], from: today))
            return span(yearStart, yearStart.flatMap { calendar.date(byAdding: DateComponents(year: 1, day: -1), to: $0) })
        }
    }

    /// The preset matching saved filter dates, so reopening the sheet shows what's applied.
    static func matching(from: String?, to: String?, now: Date = .now,
                         calendar: Calendar = .current) -> TransactionDateRange {
        guard from != nil || to != nil else { return .anyTime }
        return allCases.first { range in
            guard let days = range.days(now: now, calendar: calendar) else { return false }
            return days.from == from && days.to == to
        } ?? .custom
    }
}

extension EntrySource {
    /// How the filter sheet names each source.
    var filterTitle: String {
        switch self {
        case .personal: "Added by you"
        case .recurring: "Recurring bills"
        case .groupShare: "Group shares"
        case .groupSettlement: "Settle-ups"
        }
    }
}

struct TransactionFiltersSheet: View {
    @Binding var filters: TransactionFilters
    @Environment(\.dismiss) private var dismiss

    @State private var category: TransactionCategory?
    @State private var source: EntrySource?
    @State private var range: TransactionDateRange = .anyTime
    @State private var customFrom = Date.now
    @State private var customTo = Date.now
    @State private var didPrefill = false

    private var categories: [TransactionCategory] { TransactionCategory.spending + [.income] }

    var body: some View {
        NavigationStack {
            Form {
                Section("Category") {
                    Picker("Category", selection: $category) {
                        Text("Any category").tag(TransactionCategory?.none)
                        ForEach(categories) { option in
                            Text(option.title).tag(TransactionCategory?.some(option))
                        }
                    }
                }

                Section("Added from") {
                    Picker("Added from", selection: $source) {
                        Text("Anywhere").tag(EntrySource?.none)
                        ForEach(EntrySource.allCases) { option in
                            Text(option.filterTitle).tag(EntrySource?.some(option))
                        }
                    }
                }

                Section {
                    Picker("Dates", selection: $range) {
                        ForEach(TransactionDateRange.allCases) { Text($0.title).tag($0) }
                    }
                    if range == .custom {
                        DatePicker("From", selection: $customFrom, displayedComponents: .date)
                        DatePicker("To", selection: $customTo, in: customFrom..., displayedComponents: .date)
                    }
                } header: {
                    Text("Dates")
                } footer: {
                    if let days = range.days() {
                        Text("\(days.from) to \(days.to)")
                    }
                }

                Section {
                    Button("Clear all filters", role: .destructive) {
                        category = nil
                        source = nil
                        range = .anyTime
                    }
                    .disabled(category == nil && source == nil && range == .anyTime)
                }
            }
            .navigationTitle("Filters")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button("Cancel") { dismiss() }
                }
                ToolbarItem(placement: .confirmationAction) {
                    Button("Apply") {
                        filters = built
                        dismiss()
                    }
                }
            }
            .onAppear(perform: prefill)
        }
    }

    private var built: TransactionFilters {
        var result = TransactionFilters(category: category, source: source)
        if range == .custom {
            result.from = CalendarDay.text(from: customFrom)
            result.to = CalendarDay.text(from: max(customFrom, customTo))
        } else if let days = range.days() {
            result.from = days.from
            result.to = days.to
        }
        return result
    }

    private func prefill() {
        guard !didPrefill else { return }
        didPrefill = true
        category = filters.category
        source = filters.source
        range = TransactionDateRange.matching(from: filters.from, to: filters.to)
        if range == .custom {
            customFrom = filters.from.flatMap { CalendarDay.date(from: $0) } ?? .now
            customTo = filters.to.flatMap { CalendarDay.date(from: $0) } ?? customFrom
        }
    }
}

#Preview {
    TransactionFiltersSheet(filters: .constant(TransactionFilters()))
}
