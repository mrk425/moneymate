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

/// Static placeholder data so the UI can be built and previewed.
/// Replace with values coming from the C++ core.
enum SampleData {
    private static func date(_ month: Int, _ day: Int) -> Date {
        Calendar.current.date(from: DateComponents(year: 2026, month: month, day: day)) ?? .now
    }

    static let transactionsSummary = TransactionsSummary(
        totalIncome: 4_800,
        totalExpenses: 3_152.50,
        netBalance: 1_647.50,
        netChange: 0.12
    )

    static let transactionSections: [TransactionSection] = [
        TransactionSection(title: "September 2026", total: -1_385.70, transactions: [
            TransactionItem(merchant: "Loblaws", category: .groceries, date: date(9, 28), amount: -126.42),
            TransactionItem(merchant: "Starbucks", category: .dining, date: date(9, 27), amount: -8.45),
            TransactionItem(merchant: "Paycheque", category: .income, date: date(9, 25), amount: 2_400),
            TransactionItem(merchant: "Uber", category: .transportation, date: date(9, 24), amount: -23.10),
            TransactionItem(merchant: "McDonald's", category: .dining, date: date(9, 22), amount: -14.87),
            TransactionItem(merchant: "Amazon", category: .shopping, date: date(9, 18), amount: -64.29),
            TransactionItem(merchant: "Rent", category: .housing, date: date(9, 1), amount: -1_500),
            TransactionItem(merchant: "Steam", category: .entertainment, date: date(9, 1), amount: -29.99),
            TransactionItem(merchant: "Freelance Project", category: .income, date: date(9, 1), amount: 350),
            TransactionItem(merchant: "Flight to Montreal", category: .travel, date: date(9, 1), amount: -368.58),
        ]),
        TransactionSection(title: "August 2026", total: 1_210.67, transactions: [
            TransactionItem(merchant: "Costco", category: .groceries, date: date(8, 30), amount: -184.12),
            TransactionItem(merchant: "Sushi Shop", category: .dining, date: date(8, 28), amount: -42.60),
            TransactionItem(merchant: "MacBook Accessories", category: .shopping, date: date(8, 26), amount: -112.61),
            TransactionItem(merchant: "Internship Payment", category: .income, date: date(8, 25), amount: 1_550),
        ]),
    ]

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
