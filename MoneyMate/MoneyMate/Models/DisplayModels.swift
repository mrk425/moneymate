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

// MARK: - Insights

struct CategoryInsight: Identifiable {
    let id = UUID()
    let category: TransactionCategory
    let headline: String
    let detail: String
    let isPositive: Bool
}
