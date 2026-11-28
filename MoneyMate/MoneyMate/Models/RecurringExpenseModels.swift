//
//  RecurringExpenseModels.swift
//  MoneyMate
//
//  Frequencies for recurring expenses and the schedule line each row shows.
//  The next due date itself is calculated by the backend.
//

import Foundation

enum RecurrenceFrequency: String, CaseIterable, Identifiable {
    case weekly, biweekly, monthly, yearly

    var id: Self { self }

    var title: String {
        switch self {
        case .weekly: "Weekly"
        case .biweekly: "Every 2 weeks"
        case .monthly: "Monthly"
        case .yearly: "Yearly"
        }
    }

    /// Unknown names fall back to monthly so a newer backend can't break the screen.
    init(serverName: String) {
        self = RecurrenceFrequency(rawValue: serverName) ?? .monthly
    }
}

enum RecurringSchedule {
    /// Story #11: a bill is due once its next due date has arrived (or has been missed).
    /// The backend only ever reports the first due date on or after today, so anything
    /// not in the future is waiting to be recorded.
    static func isDue(_ expense: APIRecurringExpense, today: Date = .now, calendar: Calendar = .current) -> Bool {
        guard let due = CalendarDay.date(from: expense.nextDueDate, calendar: calendar) else { return false }
        return calendar.startOfDay(for: due) <= calendar.startOfDay(for: today)
    }

    /// The entry a due bill becomes once it is recorded.
    static func entry(for expense: APIRecurringExpense) -> PersonalExpenseRequest {
        PersonalExpenseRequest(title: expense.title,
                               category: expense.category,
                               amountCents: expense.amountCents,
                               date: expense.nextDueDate,
                               type: EntryType.expense.rawValue)
    }

    /// True when this bill has already been recorded for this due date. The backend has no
    /// link between a recurring expense and the entries made from it, so the match is on the
    /// fields the entry is built from.
    static func isAlreadyRecorded(_ expense: APIRecurringExpense,
                                  in entries: [APIPersonalExpense]) -> Bool {
        entries.contains {
            $0.title == expense.title
                && $0.date == expense.nextDueDate
                && $0.amountCents == expense.amountCents
                && !$0.isIncome
        }
    }

    /// "Monthly · Next due Dec 1, 2026".
    static func detail(_ expense: APIRecurringExpense, calendar: Calendar = .current) -> String {
        let frequency = RecurrenceFrequency(serverName: expense.frequency).title
        guard let due = CalendarDay.date(from: expense.nextDueDate, calendar: calendar) else { return frequency }
        var style = Date.FormatStyle.dateTime.month(.abbreviated).day().year()
        style.calendar = calendar
        style.timeZone = calendar.timeZone
        return "\(frequency) · Next due \(due.formatted(style))"
    }
}
