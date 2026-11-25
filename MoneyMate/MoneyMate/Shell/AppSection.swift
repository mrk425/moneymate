//
//  AppSection.swift
//  MoneyMate
//
//  Created by Yazan Shehada on 07/10/2026.
//
//  The list of main sections in the app (Dashboard, Transactions, etc.), with the title and SF Symbol icon for each.
//  The sidebar and the page switching in AppShell are both driven by this enum.
//

import Foundation
import SwiftUI

enum AppSection: String, CaseIterable, Identifiable {
    case dashboard, transactions, budgets, groups, recurring, savings, reports, settings

    var id: Self { self }

    var title: String { rawValue.capitalized }

    var icon: String {
        switch self {
        case .dashboard: "house"
        case .transactions: "list.bullet"
        case .budgets: "chart.pie"
        case .groups: "person.2"
        case .recurring: "arrow.triangle.2.circlepath"
        case .savings: "target"
        case .reports: "chart.bar"
        case .settings: "gearshape"
        }
    }
}
