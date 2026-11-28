//
//  BudgetModels.swift
//  MoneyMate
//
//  The pieces behind the Budgets, Goals and spending-by-category screens that aren't views:
//  which week/month a budget is measured over, turning the budget form into a request,
//  and the wording on goal cards. Kept free of SwiftUI so it can be tested.
//

import Foundation

/// The current budget period. The backend measures weeks Monday to Sunday and months in UTC,
/// so these are worked out in UTC too, or a budget could show the wrong week near midnight.
struct BudgetPeriod: Equatable {
    /// "YYYY-MM".
    let month: String
    /// Monday and Sunday of the week, "YYYY-MM-DD".
    let weekStart: String
    let weekEnd: String

    static let utcCalendar: Calendar = {
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = TimeZone(identifier: "UTC")!
        calendar.locale = Locale(identifier: "en_US_POSIX")
        return calendar
    }()

    static func current(now: Date = .now) -> BudgetPeriod {
        let calendar = utcCalendar
        let today = calendar.startOfDay(for: now)
        // .weekday is 1 for Sunday ... 7 for Saturday; count back to Monday.
        let daysSinceMonday = (calendar.component(.weekday, from: today) + 5) % 7
        let monday = calendar.date(byAdding: .day, value: -daysSinceMonday, to: today) ?? today
        let sunday = calendar.date(byAdding: .day, value: 6, to: monday) ?? today
        return BudgetPeriod(month: DashboardAnalytics.monthKey(today, calendar: calendar),
                            weekStart: CalendarDay.text(from: monday, calendar: calendar),
                            weekEnd: CalendarDay.text(from: sunday, calendar: calendar))
    }

    /// "This week · Nov 23 – Nov 29" or "November 2026".
    func title(for frequency: BudgetFrequency) -> String {
        switch frequency {
        case .monthly:
            return DashboardSummary.monthTitle(month)
        case .weekly:
            let calendar = Self.utcCalendar
            var style = Date.FormatStyle.dateTime.month(.abbreviated).day()
            style.calendar = calendar
            style.timeZone = calendar.timeZone
            guard let start = CalendarDay.date(from: weekStart, calendar: calendar),
                  let end = CalendarDay.date(from: weekEnd, calendar: calendar) else { return "This week" }
            return "This week · \(start.formatted(style)) – \(end.formatted(style))"
        }
    }
}

enum BudgetForm {
    /// Turns the per-category amount fields into the request's category list, in the app's
    /// category order. Blank fields are left out; `other` is required by the backend.
    static func categories(from amounts: [TransactionCategory: String]) -> Result<[APIBudget.Category], BudgetFormError> {
        var categories: [APIBudget.Category] = []
        for category in TransactionCategory.spending {
            let text = (amounts[category] ?? "").trimmingCharacters(in: .whitespaces)
            if text.isEmpty { continue }
            guard let cents = Money.cents(from: text) else { return .failure(.invalidAmount(category)) }
            categories.append(APIBudget.Category(category: category.rawValue, plannedAmountCents: cents))
        }
        guard categories.contains(where: { $0.category == TransactionCategory.other.rawValue }) else {
            return .failure(.missingOther)
        }
        return .success(categories)
    }

    /// The amount fields for an existing budget.
    static func amounts(for budget: APIBudget) -> [TransactionCategory: String] {
        var amounts: [TransactionCategory: String] = [:]
        for line in budget.categories {
            amounts[TransactionCategory(serverName: line.category)] = Money.text(line.plannedAmountCents)
        }
        return amounts
    }
}

enum BudgetFormError: Error, Equatable, LocalizedError {
    case invalidAmount(TransactionCategory)
    case missingOther

    var errorDescription: String? {
        switch self {
        case .invalidAmount(let category): "Enter a valid amount for \(category.title), like 50 or 12.50."
        case .missingOther: "Every budget needs an amount for Other, for spending that fits nowhere else."
        }
    }
}

enum BudgetText {
    /// "$40.00 left" / "Over by $12.00" / "Right on budget".
    static func remaining(_ totals: APIBudgetReport.Line) -> String {
        if totals.differenceCents > 0 { return "\(Money.decimal(totals.differenceCents).currency()) left" }
        if totals.differenceCents < 0 { return "Over by \(Money.decimal(-totals.differenceCents).currency())" }
        return "Right on budget"
    }

    static func progress(_ line: APIBudgetReport.Line) -> Double {
        MonthEndReportText.share(line.actualAmountCents, of: line.plannedAmountCents)
    }
}

// MARK: - Spending by category

/// Ready-made date ranges for the spending-by-category card, plus a custom one.
enum SpendingRange: String, CaseIterable, Identifiable {
    case thisWeek, thisMonth, last30Days, thisYear, custom

    var id: Self { self }

    var title: String {
        switch self {
        case .thisWeek: "This week"
        case .thisMonth: "This month"
        case .last30Days: "Last 30 days"
        case .thisYear: "This year"
        case .custom: "Custom"
        }
    }

    /// Inclusive first and last day. Nil for `.custom`, whose dates the user picks.
    func dates(now: Date = .now, calendar: Calendar = .current) -> (from: Date, to: Date)? {
        let today = calendar.startOfDay(for: now)
        switch self {
        case .thisWeek:
            let daysSinceMonday = (calendar.component(.weekday, from: today) + 5) % 7
            guard let monday = calendar.date(byAdding: .day, value: -daysSinceMonday, to: today),
                  let sunday = calendar.date(byAdding: .day, value: 6, to: monday) else { return nil }
            return (monday, sunday)
        case .thisMonth:
            guard let interval = calendar.dateInterval(of: .month, for: today),
                  let last = calendar.date(byAdding: .day, value: -1, to: interval.end) else { return nil }
            return (interval.start, last)
        case .last30Days:
            guard let start = calendar.date(byAdding: .day, value: -29, to: today) else { return nil }
            return (start, today)
        case .thisYear:
            guard let interval = calendar.dateInterval(of: .year, for: today),
                  let last = calendar.date(byAdding: .day, value: -1, to: interval.end) else { return nil }
            return (interval.start, last)
        case .custom:
            return nil
        }
    }
}

// MARK: - Savings goals

enum SavingsGoalText {
    static func progress(_ goal: APISavingsGoal) -> Double {
        MonthEndReportText.share(goal.savedCents, of: goal.targetAmountCents)
    }

    /// "By Apr 30, 2027 · 157 days left".
    static func deadline(_ goal: APISavingsGoal, calendar: Calendar = .current) -> String {
        var style = Date.FormatStyle.dateTime.month(.abbreviated).day().year()
        style.calendar = calendar
        style.timeZone = calendar.timeZone
        let date = CalendarDay.date(from: goal.targetDate, calendar: calendar).map { $0.formatted(style) }
            ?? goal.targetDate
        let left = switch goal.daysLeft {
        case ...0: goal.isComplete ? "done" : "date passed"
        case 1: "1 day left"
        default: "\(goal.daysLeft) days left"
        }
        return "By \(date) · \(left)"
    }

    /// What the student should do next.
    static func pace(_ goal: APISavingsGoal) -> String {
        if goal.isComplete { return "Goal reached!" }
        let remaining = Money.decimal(goal.remainingCents).currency()
        if goal.daysLeft <= 0 { return "\(remaining) still to save" }
        return "Save \(Money.decimal(goal.weeklyNeededCents).currency()) a week to reach it on time"
    }
}
