//
//  DisplayModels.swift
//  MoneyMate
//
//  Display-only models used by the screens.
//  These hold values that are already calculated. All the real logic
//  (totals, percentages, grouping, filtering) will come from the C++ core
//  and be mapped into these types later. Nothing here does any maths.
//

import Foundation
import SwiftUI

// MARK: - Categories

enum TransactionCategory: String, CaseIterable, Identifiable {
    case housing, groceries, dining, transportation, entertainment, shopping, utilities, travel, income, other

    var id: Self { self }

    var title: String { rawValue.capitalized }

    var icon: String {
        switch self {
        case .housing: "house.fill"
        case .groceries: "cart.fill"
        case .dining: "fork.knife"
        case .transportation: "car.fill"
        case .entertainment: "gamecontroller.fill"
        case .shopping: "bag.fill"
        case .utilities: "bolt.fill"
        case .travel: "airplane"
        case .income: "banknote.fill"
        case .other: "ellipsis"
        }
    }

    var color: Color {
        switch self {
        case .housing: Theme.red
        case .groceries: Theme.purple
        case .dining: Theme.yellow
        case .transportation: Theme.blue
        case .entertainment: Theme.pink
        case .shopping: Theme.orange
        case .utilities: Theme.teal
        case .travel: Theme.blue
        case .income: Theme.green
        case .other: Theme.secondaryText
        }
    }
}

// MARK: - Transactions

struct TransactionItem: Identifiable {
    let id = UUID()
    let merchant: String
    let category: TransactionCategory
    let date: Date
    /// Negative for expenses, positive for income.
    let amount: Decimal
    /// The backend personal expense this row shows, so tapping it can open the editor.
    var expenseId: Int64? = nil
    /// Where the entry came from, so the row can say why it is in the list.
    var source: EntrySource = .personal
}

/// A group of transactions shown under one month header.
struct TransactionSection: Identifiable {
    let id = UUID()
    let title: String
    let total: Decimal
    let transactions: [TransactionItem]
}

struct TransactionsSummary {
    let totalIncome: Decimal
    let totalExpenses: Decimal
    let netBalance: Decimal
    /// Change vs last month as a fraction (0.12 = 12%).
    let netChange: Double
    /// How much of `totalExpenses` is the user's share of group expenses rather than
    /// their own entries.
    var groupShareExpenses: Decimal = 0

    /// The user's own entries, i.e. spending with the group shares taken out.
    var ownExpenses: Decimal { totalExpenses - groupShareExpenses }
    var hasGroupShare: Bool { groupShareExpenses > 0 }
}

// MARK: - Budgets

struct BudgetOverview {
    let monthTitle: String
    let spent: Decimal
    let limit: Decimal
    /// 0...1 (can exceed 1 when over budget).
    let progress: Double
    let remaining: Decimal
    /// Change vs last month as a fraction (0.05 = 5%).
    let changeVsLastMonth: Double
}

struct CategoryBudget: Identifiable {
    let id = UUID()
    let category: TransactionCategory
    let spent: Decimal
    let limit: Decimal
    let progress: Double
}

struct SpendingTrendPoint: Identifiable {
    let id = UUID()
    let month: String
    let spending: Double
    let budget: Double
}

struct CategoryInsight: Identifiable {
    let id = UUID()
    let category: TransactionCategory
    let headline: String
    let detail: String
    let isPositive: Bool
}

// MARK: - Placeholder data

/// Placeholder data for the Budgets screen only. There is no budgets API yet
/// (the `budgets` tables exist but nothing exposes them over HTTP), so these
/// values stand in until one lands. The Dashboard no longer uses any of this:
/// it reads GET /api/v1/dashboard and derives the rest in DashboardAnalytics.
enum SampleData {
    static let budgetOverview = BudgetOverview(
        monthTitle: "September 2026",
        spent: 2_352,
        limit: 4_000,
        progress: 0.59,
        remaining: 1_648,
        changeVsLastMonth: -0.05
    )

    static let categoryBudgets: [CategoryBudget] = [
        CategoryBudget(category: .housing, spent: 1_500, limit: 1_500, progress: 1.0),
        CategoryBudget(category: .groceries, spent: 310.54, limit: 400, progress: 0.78),
        CategoryBudget(category: .dining, spent: 168.32, limit: 200, progress: 0.84),
        CategoryBudget(category: .transportation, spent: 118.20, limit: 200, progress: 0.59),
        CategoryBudget(category: .entertainment, spent: 59.99, limit: 150, progress: 0.40),
        CategoryBudget(category: .other, spent: 194.95, limit: 300, progress: 0.65),
    ]

    static let spendingTrend: [SpendingTrendPoint] = [
        SpendingTrendPoint(month: "Apr", spending: 2_900, budget: 3_400),
        SpendingTrendPoint(month: "May", spending: 3_300, budget: 3_600),
        SpendingTrendPoint(month: "Jun", spending: 2_900, budget: 4_000),
        SpendingTrendPoint(month: "Jul", spending: 3_400, budget: 4_000),
        SpendingTrendPoint(month: "Aug", spending: 3_000, budget: 3_600),
        SpendingTrendPoint(month: "Sep", spending: 2_352, budget: 4_000),
    ]

    static let categoryInsights: [CategoryInsight] = [
        CategoryInsight(category: .groceries, headline: "8%", detail: "Grocery spending decreased vs last month", isPositive: true),
        CategoryInsight(category: .dining, headline: "34%", detail: "Dining spending increased vs last month", isPositive: false),
        CategoryInsight(category: .transportation, headline: "6%", detail: "Transport spending decreased vs last month", isPositive: true),
    ]
}
