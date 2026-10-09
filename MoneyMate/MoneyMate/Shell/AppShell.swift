//
//  AppShell.swift
//  MoneyMate
//
//  Root layout of the app. Owns the selected AppSection and swaps the page shown.
//  On iPad / wide windows: custom Sidebar on the left + page on the right.
//  On iPhone (compact width): a standard tab bar instead, since the sidebar won't fit.
//

import SwiftUI

struct AppShell: View {
    @Environment(\.horizontalSizeClass) private var horizontalSizeClass
    @Environment(SessionStore.self) private var session
    @State private var selection: AppSection = .dashboard

    var body: some View {
        if horizontalSizeClass == .compact {
            TabView(selection: $selection) {
                ForEach(AppSection.allCases) { section in
                    Tab(section.title, systemImage: section.icon, value: section) {
                        page(for: section)
                            .background(Theme.background)
                    }
                }
            }
            .tint(Theme.purple)
        } else {
            HStack(spacing: 0) {
                Sidebar(selection: $selection, userName: session.user?.name, userEmail: session.user?.email)
                Divider().overlay(Theme.border)
                page(for: selection)
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                    .background(Theme.background)
            }
            .background(Theme.background.ignoresSafeArea())
        }
    }

    @ViewBuilder
    private func page(for section: AppSection) -> some View {
        switch section {
        case .dashboard: DashboardView(onNavigate: { selection = $0 })
        case .transactions: TransactionsView()
        case .budgets: BudgetsView()
        case .settings: SettingsView(userName: session.user?.name, userEmail: session.user?.email)
        case .groups, .recurring, .reports: ComingSoonView(section: section)
        }
    }
}

#Preview {
    AppShell()
        .environment(SessionStore(state: .signedIn(.preview)))
}

#Preview("Sidebar layout", traits: .fixedLayout(width: 1180, height: 820)) {
    AppShell()
        .environment(\.horizontalSizeClass, .regular)
        .environment(SessionStore(state: .signedIn(.preview)))
}
