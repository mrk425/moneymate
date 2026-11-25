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
    @State private var dashboard: DashboardLoadState = .loading
    @State private var derived = DashboardInsights()
    @State private var selectedMonth = DashboardAnalytics.currentMonth()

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
            DashboardView(userName: firstName,
                          state: dashboard,
                          derived: derived,
                          selectedMonth: selectedMonth,
                          onSelectMonth: { selectedMonth = $0 },
                          onNavigate: { selection = $0 },
                          onRefresh: { await loadDashboard() })
                .task(id: selectedMonth) { await loadDashboard() }
        case .transactions: TransactionsView()
        case .budgets: BudgetsView()
        case .groups: GroupsView()
        case .settings: SettingsView()
        case .recurring: RecurringView()
        case .savings: SavingsGoalsView()
        case .reports: ReportsView()
        }
    }

    /// Loads the selected month's summary and the entries the rest of the screen is
    /// derived from, in parallel. Shows an error state on failure rather than stale numbers.
    private func loadDashboard() async {
        async let summary = session.dashboard(month: selectedMonth)
        async let entries = session.personalExpenses()
        do {
            let (api, expenses) = try await (summary, entries)
            dashboard = .loaded(DashboardSummary(api))
            derived = DashboardAnalytics.make(from: expenses, month: selectedMonth)
        } catch let error where error.isCancellation {
            return
        } catch {
            dashboard = .failed(error.localizedDescription)
            derived = DashboardInsights()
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
