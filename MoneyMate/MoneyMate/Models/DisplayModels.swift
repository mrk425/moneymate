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

/// A spending or income category. The built-in ones are fixed. The user's own ("Manage
/// categories") arrive from the backend as "custom_<id>"; their name, icon and colour are looked
/// up in `CategoryCatalog`, so a rename shows everywhere at once.
struct TransactionCategory: Hashable, Identifiable {
    let rawValue: String

    init(rawValue: String) { self.rawValue = rawValue }

    static let housing = Self(rawValue: "housing")
    static let groceries = Self(rawValue: "groceries")
    static let dining = Self(rawValue: "dining")
    static let transportation = Self(rawValue: "transportation")
    static let entertainment = Self(rawValue: "entertainment")
    static let shopping = Self(rawValue: "shopping")
    static let utilities = Self(rawValue: "utilities")
    static let travel = Self(rawValue: "travel")
    static let income = Self(rawValue: "income")
    static let other = Self(rawValue: "other")

    static let builtIn: [TransactionCategory] = [
        .housing, .groceries, .dining, .transportation, .entertainment, .shopping, .utilities, .travel, .income, .other,
    ]

    /// Built-in categories followed by the user's own.
    static var allCases: [TransactionCategory] {
        builtIn + CategoryCatalog.shared.categories.map { Self(rawValue: $0.key) }
    }

    var id: String { rawValue }

    var isCustom: Bool { rawValue.hasPrefix(CategoryCatalog.customPrefix) }

    private var custom: APICategory? { CategoryCatalog.shared.category(forKey: rawValue) }

    var title: String {
        if let custom { return custom.name }
        // A category deleted on another device until the list refreshes; the backend has
        // already moved its entries to Other.
        return isCustom ? Self.other.title : rawValue.capitalized
    }

    var icon: String {
        if let custom { return custom.icon }
        switch rawValue {
        case "housing": return "house.fill"
        case "groceries": return "cart.fill"
        case "dining": return "fork.knife"
        case "transportation": return "car.fill"
        case "entertainment": return "gamecontroller.fill"
        case "shopping": return "bag.fill"
        case "utilities": return "bolt.fill"
        case "travel": return "airplane"
        case "income": return "banknote.fill"
        default: return "ellipsis"
        }
    }

    var color: Color {
        if let custom { return CategoryPalette.color(named: custom.color) }
        switch rawValue {
        case "housing": return Theme.red
        case "groceries": return Theme.purple
        case "dining": return Theme.yellow
        case "transportation": return Theme.blue
        case "entertainment": return Theme.pink
        case "shopping": return Theme.orange
        case "utilities": return Theme.teal
        case "travel": return Theme.blue
        case "income": return Theme.green
        default: return Theme.secondaryText
        }
    }
}

/// The signed-in user's own categories, loaded by `SessionStore`. Shared like `DisplayCurrency`
/// so any screen showing a category name stays up to date.
@Observable
final class CategoryCatalog {
    static let shared = CategoryCatalog()
    static let customPrefix = "custom_"

    private(set) var categories: [APICategory] = []

    func replace(with categories: [APICategory]) {
        self.categories = categories.sorted {
            $0.name.localizedCaseInsensitiveCompare($1.name) == .orderedAscending
        }
    }

    func category(forKey key: String) -> APICategory? {
        guard key.hasPrefix(Self.customPrefix) else { return nil }
        return categories.first { $0.key == key }
    }

    /// True when `name` is already taken by a built-in category or another of the user's own.
    func isTaken(_ name: String, except id: Int64? = nil) -> Bool {
        let wanted = name.trimmingCharacters(in: .whitespacesAndNewlines)
        if TransactionCategory.builtIn.contains(where: { $0.rawValue.caseInsensitiveCompare(wanted) == .orderedSame }) {
            return true
        }
        return categories.contains { $0.id != id && $0.name.caseInsensitiveCompare(wanted) == .orderedSame }
    }
}

/// The icons and colours offered for a custom category. Must match the backend's
/// categoryIcons() and categoryColors() in Validation.cc.
enum CategoryPalette {
    static let icons = [
        "tag.fill", "cart.fill", "cup.and.saucer.fill", "gift.fill", "heart.fill", "pawprint.fill",
        "book.fill", "graduationcap.fill", "dumbbell.fill", "cross.case.fill", "tshirt.fill",
        "gamecontroller.fill", "music.note", "wrench.and.screwdriver.fill", "creditcard.fill",
        "phone.fill", "wifi", "bus.fill", "fuelpump.fill", "film.fill",
    ]
    static let colors = ["red", "orange", "yellow", "green", "teal", "blue", "purple", "pink", "gray"]

    static func color(named name: String) -> Color {
        switch name {
        case "red": Theme.red
        case "orange": Theme.orange
        case "yellow": Theme.yellow
        case "green": Theme.green
        case "teal": Theme.teal
        case "blue": Theme.blue
        case "pink": Theme.pink
        case "gray": Theme.secondaryText
        default: Theme.purple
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
