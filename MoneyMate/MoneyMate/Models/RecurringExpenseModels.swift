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
