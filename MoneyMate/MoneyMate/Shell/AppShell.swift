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
    @State private var groupBalances: [GroupBalance] = []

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
        case .dashboard:
            DashboardView(userName: firstName, groupBalances: groupBalances, onNavigate: { selection = $0 })
                .task { await loadGroupBalances() }
        case .transactions: TransactionsView()
        case .budgets: BudgetsView()
        case .groups: GroupsView()
        case .settings: SettingsView()
        case .recurring, .reports: ComingSoonView(section: section)
        }
    }

    /// The dashboard's card shows real groups; a failure just leaves the last values up.
    private func loadGroupBalances() async {
        guard let summaries = try? await session.groupSummaries() else { return }
        groupBalances = summaries.map {
            GroupBalance(name: $0.group.name, icon: "person.2.fill", color: Theme.purple,
                         amount: Money.decimal($0.netCents))
        }
    }

    /// The dashboard greets the user by first name.
    private var firstName: String? {
        session.user?.name.split(separator: " ").first.map(String.init)
    }
}

#Preview {
    AppShell()
        .environment(SessionStore(previewUser: .preview))
}

#Preview("Sidebar layout", traits: .fixedLayout(width: 1180, height: 820)) {
    AppShell()
        .environment(\.horizontalSizeClass, .regular)
        .environment(SessionStore(previewUser: .preview))
}
