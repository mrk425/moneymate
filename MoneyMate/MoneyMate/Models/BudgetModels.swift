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
///
/// A budget month starts on the user's "Budget month starts on" day and is named after the
/// month it starts in: with day 15, "2026-11" runs Nov 15 – Dec 14. Day 1 is the calendar month.
struct BudgetPeriod: Equatable {
    /// "YYYY-MM", the budget month's name.
    let month: String
    /// First and last day of the budget month, "YYYY-MM-DD".
    var monthStart: String = ""
    var monthEnd: String = ""
    /// Monday and Sunday of the week, "YYYY-MM-DD".
    let weekStart: String
    let weekEnd: String
    /// 1 to 28.
    var monthStartDay: Int = 1

    static let utcCalendar: Calendar = {
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = TimeZone(identifier: "UTC")!
        calendar.locale = Locale(identifier: "en_US_POSIX")
        return calendar
    }()

    static func current(now: Date = .now, monthStartDay: Int = 1) -> BudgetPeriod {
        let calendar = utcCalendar
        let startDay = UserPreferences.monthStartDays.contains(monthStartDay) ? monthStartDay : 1
        let today = calendar.startOfDay(for: now)
        // .weekday is 1 for Sunday ... 7 for Saturday; count back to Monday.
        let daysSinceMonday = (calendar.component(.weekday, from: today) + 5) % 7
        let monday = calendar.date(byAdding: .day, value: -daysSinceMonday, to: today) ?? today
        let sunday = calendar.date(byAdding: .day, value: 6, to: monday) ?? today

        // Before this month's start day we are still in the budget month that began last month.
        var parts = calendar.dateComponents([.year, .month, .day], from: today)
        let startsThisMonth = (parts.day ?? 1) >= startDay
        parts.day = startDay
        let thisMonthStart = calendar.date(from: parts) ?? today
        let monthStart = startsThisMonth
            ? thisMonthStart
            : calendar.date(byAdding: .month, value: -1, to: thisMonthStart) ?? today
        let nextStart = calendar.date(byAdding: .month, value: 1, to: monthStart) ?? today
        let monthEnd = calendar.date(byAdding: .day, value: -1, to: nextStart) ?? today

        return BudgetPeriod(month: DashboardAnalytics.monthKey(monthStart, calendar: calendar),
                            monthStart: CalendarDay.text(from: monthStart, calendar: calendar),
                            monthEnd: CalendarDay.text(from: monthEnd, calendar: calendar),
                            weekStart: CalendarDay.text(from: monday, calendar: calendar),
                            weekEnd: CalendarDay.text(from: sunday, calendar: calendar),
                            monthStartDay: startDay)
    }

    /// "This week · Nov 23 – Nov 29", and "November 2026" or "Nov 15 – Dec 14".
    func title(for frequency: BudgetFrequency) -> String {
        switch frequency {
        case .monthly:
            guard monthStartDay != 1 else { return DashboardSummary.monthTitle(month) }
            return Self.range(monthStart, monthEnd) ?? DashboardSummary.monthTitle(month)
        case .weekly:
            return Self.range(weekStart, weekEnd).map { "This week · \($0)" } ?? "This week"
        }
    }

    /// "Nov 15 – Dec 14".
    private static func range(_ start: String, _ end: String) -> String? {
        let calendar = utcCalendar
        guard let first = CalendarDay.date(from: start, calendar: calendar),
              let last = CalendarDay.date(from: end, calendar: calendar) else { return nil }
        return "\(shortDate(first)) – \(shortDate(last))"
    }

    /// "Dec 14", in UTC like the rest of the budget dates.
    static func shortDate(_ date: Date) -> String {
        var style = Date.FormatStyle.dateTime.month(.abbreviated).day()
        style.calendar = utcCalendar
        style.timeZone = utcCalendar.timeZone
        return date.formatted(style)
    }

    /// "1st", "2nd", "3rd", "15th", "22nd" for the budget form.
    static func ordinal(_ day: Int) -> String {
        let suffix: String
        switch day % 100 {
        case 11, 12, 13: suffix = "th"
        default:
            switch day % 10 {
            case 1: suffix = "st"
            case 2: suffix = "nd"
            case 3: suffix = "rd"
            default: suffix = "th"
            }
        }
        return "\(day)\(suffix)"
    }
}

enum BudgetForm {
    /// Turns the per-category amount fields into the request's category list, in the app's
    /// category order. Blank fields are left out; `other` is required by the backend.
    static func categories(from amounts: [TransactionCategory: String]) -> Result<[APIBudget.Category], BudgetFormError> {
        var categories: [APIBudget.Category] = []
        // A custom category not in the list yet (still loading) keeps its amount rather than
        // being dropped from the budget on save.
        let listed = TransactionCategory.spending
        let unlisted = amounts.keys.filter { $0.isCustom && !listed.contains($0) }.sorted { $0.rawValue < $1.rawValue }
        for category in listed.dropLast() + unlisted + listed.suffix(1) {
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
