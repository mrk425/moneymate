//
//  DashboardModels.swift
//  MoneyMate
//
//  Created by Yazan Shehada on 08/10/2026.
//
//  Display-only models for the Dashboard, plus their placeholder data.
//  Same idea as DisplayModels.swift: values arrive already calculated
//  (from the C++ core later). Nothing here does any maths.
//

import Foundation
import SwiftUI

struct CategorySpending: Identifiable {
    let id = UUID()
    let category: TransactionCategory
    /// Share of this month's spending, 0...1.
    let share: Double
}

struct GroupBalance: Identifiable {
    let id = UUID()
    let name: String
    let icon: String
    let color: Color
    /// Positive: you are owed. Negative: you owe. Zero: settled.
    let amount: Decimal
}

struct UpcomingPayment: Identifiable {
    let id = UUID()
    let name: String
    let icon: String
    let color: Color
    let dueDate: Date
    let amount: Decimal
}

struct MonthlyCashFlow: Identifiable {
    let id = UUID()
    let month: String
    let income: Double
    let expenses: Double
}

// MARK: - Placeholder data

extension SampleData {
    private static func dueDate(month: Int, day: Int) -> Date {
        Calendar.current.date(from: DateComponents(year: 2026, month: month, day: day)) ?? .now
    }

    static let spendingByCategory: [CategorySpending] = [
        CategorySpending(category: .housing, share: 0.51),
        CategorySpending(category: .groceries, share: 0.16),
        CategorySpending(category: .dining, share: 0.12),
        CategorySpending(category: .transportation, share: 0.08),
        CategorySpending(category: .entertainment, share: 0.08),
        CategorySpending(category: .other, share: 0.05),
    ]

    static let groupBalances: [GroupBalance] = [
        GroupBalance(name: "Apartment", icon: "house.fill", color: Theme.orange, amount: 84.20),
        GroupBalance(name: "Montreal Trip", icon: "airplane", color: Theme.purple, amount: -42.50),
        GroupBalance(name: "Weekly Groceries", icon: "cart.fill", color: Theme.green, amount: 0),
    ]

    static let upcomingPayments: [UpcomingPayment] = [
        UpcomingPayment(name: "Rent", icon: "house.fill", color: Theme.orange, dueDate: dueDate(month: 10, day: 1), amount: 1_500),
        UpcomingPayment(name: "Spotify", icon: "music.note", color: Theme.green, dueDate: dueDate(month: 10, day: 4), amount: 11.99),
        UpcomingPayment(name: "Phone Bill", icon: "iphone", color: Theme.purple, dueDate: dueDate(month: 10, day: 12), amount: 55),
        UpcomingPayment(name: "Gym", icon: "dumbbell.fill", color: Theme.pink, dueDate: dueDate(month: 10, day: 18), amount: 29.99),
    ]

    static let cashFlow: [MonthlyCashFlow] = [
        MonthlyCashFlow(month: "Jul", income: 3_600, expenses: 2_800),
        MonthlyCashFlow(month: "Aug", income: 3_950, expenses: 3_000),
        MonthlyCashFlow(month: "Sep", income: 4_800, expenses: 2_352),
    ]
}
