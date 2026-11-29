//
//  DashboardView.swift
//  MoneyMate
//
//  Created by Yazan Shehada on 08/10/2026.
//
//  Dashboard screen: greeting, summary cards, monthly budget, spending by
//  category, recent transactions, group balances, income vs expenses and key
//  insights.
//  The headline numbers and group balances come from GET /api/v1/dashboard;
//  the rest is derived from the user's entries in DashboardAnalytics. Both are
//  loaded by AppShell and handed down. No placeholder data is shown.
//  onNavigate is called by the "See all" buttons so AppShell can switch sections.
//  onSelectMonth is called by the month picker so AppShell can reload.
//

import Charts
import SwiftUI

struct DashboardView: View {
    var userName: String? = nil
    var state: DashboardLoadState = .loading
    var derived = DashboardInsights()
    var selectedMonth: String = DashboardAnalytics.currentMonth()
    var onSelectMonth: (String) -> Void = { _ in }
    var onNavigate: (AppSection) -> Void = { _ in }
    var onRefresh: () async -> Void = {}

    private var summary: DashboardSummary? { state.summary }

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 24) {
                header

                if case .failed(let message) = state {
                    DashboardErrorBanner(message: message, onRetry: onRefresh)
                }

                ViewThatFits(in: .horizontal) {
                    HStack(spacing: 16) { statCards }
                    LazyVGrid(columns: [GridItem(.adaptive(minimum: 220), spacing: 16)], spacing: 16) { statCards }
                }

                TwoColumns {
                    DashboardCard(title: "Monthly Budget") {
                        monthlyBudget
                    }
                } trailing: {
                    DashboardCard(title: "Spending by Category") {
                        spendingContent
                    }
                }

                TwoColumns {
                    DashboardCard(title: "Recent Transactions", onSeeAll: { onNavigate(.transactions) }) {
                        if derived.recent.isEmpty {
                            CardMessage(text: "No entries yet. Add one from Transactions.")
                        } else {
                            RowList(items: derived.recent) { RecentTransactionRow(transaction: $0) }
                        }
                    }
                } trailing: {
                    DashboardCard(title: "Group Balances", onSeeAll: { onNavigate(.groups) }) {
                        groupBalancesContent
                    }
                }

                TwoColumns {
                    DashboardCard(title: "Monthly Income vs Expenses") {
                        if derived.cashFlow.isEmpty {
                            CardMessage(text: "Nothing to chart yet.")
                        } else {
                            CashFlowChart(points: derived.cashFlow)
                        }
                    }
                } trailing: {
                    DashboardCard(title: "Key Insights", onSeeAll: { onNavigate(.reports) }) {
                        if derived.insights.isEmpty {
                            CardMessage(text: "Insights appear once you have two months of entries.")
                        } else {
                            VStack(alignment: .leading, spacing: 14) {
                                ForEach(derived.insights) { KeyInsightRow(insight: $0) }
                            }
                        }
                    }
                }
            }
            .padding(28)
        }
        .scrollIndicators(.hidden)
        .refreshable { await onRefresh() }
    }

    private static let placeholderValue = "—"

    private var monthTitle: String {
        summary?.monthTitle ?? DashboardSummary.monthTitle(selectedMonth)
    }

    @ViewBuilder
    private var monthlyBudget: some View {
        switch state {
        case .loading:
            LoadingRow()
        case .failed:
            CardMessage(text: "Couldn't load your budget.")
        case .loaded(let summary):
            VStack(alignment: .leading, spacing: 14) {
                if summary.budget == nil {
                    NoBudgetContent(onSetBudget: { onNavigate(.budgets) })
                } else {
                    MonthlyBudgetContent(summary: summary)
                }
                if summary.hasGroupSpending {
                    SpendingSplitRow(summary: summary)
                }
            }
        }
    }

    @ViewBuilder
    private var spendingContent: some View {
        switch state {
        case .loading:
            LoadingRow()
        case .failed:
            CardMessage(text: "Couldn't load your spending.")
        case .loaded(let summary):
            if derived.spending.isEmpty {
                CardMessage(text: "No spending recorded for \(summary.monthTitle).")
            } else {
                // The slices are worked out from every expense entry of the month, which
                // includes the user's shares of group expenses, so the figure in the
                // middle is the month's whole spending and not just their own entries.
                SpendingDonut(spending: derived.spending, total: summary.spent,
                              includesGroupShare: summary.hasGroupSpending)
            }
        }
    }

    @ViewBuilder
    private var groupBalancesContent: some View {
        switch state {
        case .loading:
            LoadingRow()
        case .failed:
            CardMessage(text: "Couldn't load group balances.")
        case .loaded(let summary):
            if summary.groupBalances.isEmpty {
                CardMessage(text: "You're not in any groups yet.")
            } else {
                RowList(items: summary.groupBalances) { GroupBalanceRow(balance: $0) }
            }
        }
    }

    private var header: some View {
        HStack(alignment: .top, spacing: 12) {
            ViewThatFits(in: .horizontal) {
                HStack(alignment: .top) {
                    greeting
                    Spacer(minLength: 16)
                    monthMenu
                }
                VStack(alignment: .leading, spacing: 16) {
                    greeting
                    monthMenu
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            // Budget and goal alerts (stories #9 and #13).
            NotificationBell()
        }
    }

    private var monthMenu: some View {
        DashboardMonthMenu(title: monthTitle,
                           months: derived.months.isEmpty ? [selectedMonth] : derived.months,
                           selected: selectedMonth,
                           onSelect: onSelectMonth)
    }

    private var greeting: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text(greetingText)
                .font(.system(size: 30, weight: .bold))
                .foregroundStyle(Theme.navy)
            Text("Here's an overview of your finances.")
                .font(.system(size: 15))
                .foregroundStyle(Theme.secondaryText)
        }
    }

    private var greetingText: String {
        let hour = Calendar.current.component(.hour, from: .now)
        let timeOfDay = hour < 12 ? "Good morning" : hour < 18 ? "Good afternoon" : "Good evening"
        if let userName {
            return "\(timeOfDay), \(userName) 👋"
        }
        return "\(timeOfDay) 👋"
    }

    @ViewBuilder
    private var statCards: some View {
        remainingBudgetCard
        DashboardStatCard(icon: "creditcard.fill", color: Theme.purple,
                          value: summary?.spent.currency() ?? Self.placeholderValue, label: "Spent This Month")
        DashboardStatCard(icon: "banknote.fill", color: Theme.orange,
                          value: summary?.income.currency() ?? Self.placeholderValue, label: "Income This Month")
    }

    @ViewBuilder
    private var remainingBudgetCard: some View {
        if let summary, summary.budget == nil {
            DashboardStatCard(icon: "wallet.bifold.fill", color: Theme.green,
                              value: "No budget set", label: "Tap to set a budget",
                              action: { onNavigate(.budgets) })
        } else if let summary, let remaining = summary.remaining, summary.isOverBudget {
            DashboardStatCard(icon: "exclamationmark.triangle.fill", color: Theme.red,
                              value: remaining.magnitude.currency(), label: "Over Budget",
                              valueColor: Theme.red)
        } else {
            DashboardStatCard(icon: "wallet.bifold.fill", color: Theme.green,
                              value: summary?.remaining?.currency() ?? Self.placeholderValue,
                              label: "Remaining Budget")
        }
    }
}

// MARK: - Layout helpers

/// Two cards side by side with equal heights; stacks vertically when there isn't room.
private struct TwoColumns<Leading: View, Trailing: View>: View {
    let leading: Leading
    let trailing: Trailing

    init(@ViewBuilder leading: () -> Leading, @ViewBuilder trailing: () -> Trailing) {
        self.leading = leading()
        self.trailing = trailing()
    }

    var body: some View {
        ViewThatFits(in: .horizontal) {
            HStack(alignment: .top, spacing: 24) {
                leading
                trailing
            }
            .fixedSize(horizontal: false, vertical: true)

            VStack(spacing: 24) {
                leading
                trailing
            }
        }
    }
}

/// White card with a title and an optional "See all" button.
private struct DashboardCard<Content: View>: View {
    let title: String
    let onSeeAll: (() -> Void)?
    let content: Content

    init(title: String, @ViewBuilder content: () -> Content) {
        self.title = title
        self.onSeeAll = nil
        self.content = content()
    }

    init(title: String, onSeeAll: @escaping () -> Void, @ViewBuilder content: () -> Content) {
        self.title = title
        self.onSeeAll = onSeeAll
        self.content = content()
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            HStack {
                Text(title)
                    .font(.system(size: 18, weight: .bold))
                    .foregroundStyle(Theme.navy)
                Spacer(minLength: 8)
                if let onSeeAll {
                    Button("See all", action: onSeeAll)
                        .font(.system(size: 14, weight: .semibold))
                        .foregroundStyle(Theme.purple)
                        .buttonStyle(.plain)
                }
            }
            content
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
        .cardStyle()
    }
}

/// Rows separated by thin dividers.
private struct RowList<Item: Identifiable, Row: View>: View {
    let items: [Item]
    let row: (Item) -> Row

    init(items: [Item], @ViewBuilder row: @escaping (Item) -> Row) {
        self.items = items
        self.row = row
    }

    var body: some View {
        VStack(spacing: 0) {
            ForEach(items) { item in
                row(item)
                if item.id != items.last?.id {
                    Divider().overlay(Theme.border)
                }
            }
        }
    }
}

// MARK: - Header and summary

/// Lists every month the user has entries in. Picking one reloads the dashboard.
private struct DashboardMonthMenu: View {
    let title: String
    let months: [String]
    let selected: String
    let onSelect: (String) -> Void

    var body: some View {
        Menu {
            ForEach(months, id: \.self) { month in
                Button {
                    onSelect(month)
                } label: {
                    if month == selected {
                        Label(DashboardSummary.monthTitle(month), systemImage: "checkmark")
                    } else {
                        Text(DashboardSummary.monthTitle(month))
                    }
                }
            }
        } label: {
            HStack(spacing: 8) {
                Text(title)
                    .font(.system(size: 15, weight: .semibold))
                Image(systemName: "chevron.down")
                    .font(.system(size: 12, weight: .semibold))
            }
            .foregroundStyle(Theme.navy)
            .padding(.horizontal, 16)
            .padding(.vertical, 10)
            .background(Theme.card, in: RoundedRectangle(cornerRadius: 12, style: .continuous))
            .overlay(
                RoundedRectangle(cornerRadius: 12, style: .continuous)
                    .stroke(Theme.border, lineWidth: 1)
            )
        }
    }
}

private struct DashboardStatCard: View {
    let icon: String
    let color: Color
    let value: String
    let label: String
    var valueColor: Color = Theme.navy
    var action: (() -> Void)? = nil

    var body: some View {
        if let action {
            Button(action: action) { card }
                .buttonStyle(.plain)
        } else {
            card
        }
    }

    private var card: some View {
        HStack(spacing: 14) {
            CategoryIcon(systemName: icon, color: color, size: 52)
            VStack(alignment: .leading, spacing: 2) {
                Text(value)
                    .font(.system(size: 22, weight: .bold))
                    .foregroundStyle(valueColor)
                    .lineLimit(1)
                    .minimumScaleFactor(0.8)
                Text(label)
                    .font(.system(size: 13))
                    .foregroundStyle(Theme.secondaryText)
                    .lineLimit(1)
            }
            Spacer(minLength: 0)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .cardStyle()
        .accessibilityElement(children: .combine)
    }
}

// MARK: - Budget and spending

private struct MonthlyBudgetContent: View {
    let summary: DashboardSummary

    private var barColor: Color { summary.isOverBudget ? Theme.red : Theme.teal }

    private var footnote: String {
        guard let remaining = summary.remaining else { return "" }
        // A budget month that doesn't start on the 1st says when it ends instead of "this month".
        let period = summary.budgetPeriodEnd
            .flatMap { CalendarDay.date(from: $0, calendar: BudgetPeriod.utcCalendar) }
            .map { "until \(BudgetPeriod.shortDate($0))" } ?? "this month"
        return summary.isOverBudget
            ? "\(remaining.magnitude.currency()) over budget \(period)"
            : "\(remaining.currency()) left \(period)"
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            HStack(alignment: .firstTextBaseline, spacing: 6) {
                Text(summary.budgetSpent.currency())
                    .font(.system(size: 30, weight: .bold))
                    .foregroundStyle(Theme.navy)
                Text("/ \((summary.budget ?? 0).currency())")
                    .font(.system(size: 18, weight: .medium))
                    .foregroundStyle(Theme.secondaryText)
            }
            .lineLimit(1)
            .minimumScaleFactor(0.7)

            HStack(spacing: 12) {
                ProgressBar(progress: summary.progress, color: barColor, height: 12)
                Text(summary.progress.formatted(.percent.precision(.fractionLength(0))))
                    .font(.system(size: 14, weight: .semibold))
                    .foregroundStyle(Theme.navy)
            }

            Text(footnote)
                .font(.system(size: 13))
                .foregroundStyle(summary.isOverBudget ? Theme.red : Theme.secondaryText)
        }
    }
}

/// How much of the month's spending is the user's own entries and how much is
/// their share of group expenses. Both come from GET /api/v1/dashboard.
private struct SpendingSplitRow: View {
    let summary: DashboardSummary

    var body: some View {
        HStack(spacing: 16) {
            part(label: "Your entries", amount: summary.personalSpent, color: Theme.purple)
            Divider().frame(height: 28).overlay(Theme.border)
            part(label: "Your group share", amount: summary.groupShare, color: Theme.orange)
        }
        .accessibilityElement(children: .combine)
    }

    private func part(label: String, amount: Decimal, color: Color) -> some View {
        HStack(spacing: 8) {
            Circle()
                .fill(color)
                .frame(width: 9, height: 9)
            VStack(alignment: .leading, spacing: 1) {
                Text(amount.currency())
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundStyle(Theme.navy)
                    .lineLimit(1)
                    .minimumScaleFactor(0.7)
                Text(label)
                    .font(.system(size: 12))
                    .foregroundStyle(Theme.secondaryText)
                    .lineLimit(1)
            }
        }
    }
}

private struct NoBudgetContent: View {
    let onSetBudget: () -> Void

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("No budget set")
                .font(.system(size: 20, weight: .bold))
                .foregroundStyle(Theme.navy)
            Text("Set a monthly budget to see how much you have left.")
                .font(.system(size: 13))
                .foregroundStyle(Theme.secondaryText)
            Button("Set a budget", action: onSetBudget)
                .font(.system(size: 14, weight: .semibold))
                .foregroundStyle(Theme.purple)
                .buttonStyle(.plain)
        }
    }
}

// MARK: - Loading and errors

private struct LoadingRow: View {
    var body: some View {
        ProgressView()
            .frame(maxWidth: .infinity, alignment: .leading)
    }
}

private struct CardMessage: View {
    let text: String

    var body: some View {
        Text(text)
            .font(.system(size: 14))
            .foregroundStyle(Theme.secondaryText)
            .fixedSize(horizontal: false, vertical: true)
    }
}

private struct DashboardErrorBanner: View {
    let message: String
    let onRetry: () async -> Void

    var body: some View {
        HStack(spacing: 12) {
            Image(systemName: "exclamationmark.triangle.fill")
                .foregroundStyle(Theme.red)
            Text(message)
                .font(.system(size: 14))
                .foregroundStyle(Theme.navy)
                .fixedSize(horizontal: false, vertical: true)
            Spacer(minLength: 8)
            Button("Retry") { Task { await onRetry() } }
                .font(.system(size: 14, weight: .semibold))
                .foregroundStyle(Theme.purple)
                .buttonStyle(.plain)
        }
        .cardStyle()
    }
}

private struct SpendingDonut: View {
    let spending: [CategorySpending]
    /// The total the shares add up to: everything the user spent this month.
    let total: Decimal
    /// True when part of that total is their share of group expenses, so the label
    /// below the figure can say so.
    var includesGroupShare = false

    var body: some View {
        HStack(spacing: 24) {
            Chart(spending) { item in
                SectorMark(
                    angle: .value("Share", item.share),
                    innerRadius: .ratio(0.62),
                    angularInset: 2
                )
                .cornerRadius(4)
                .foregroundStyle(item.category.color)
            }
            .chartLegend(.hidden)
            .frame(width: 150, height: 150)
            .overlay {
                VStack(spacing: 2) {
                    Text(total.currency())
                        .font(.system(size: 17, weight: .bold))
                        .foregroundStyle(Theme.navy)
                        .lineLimit(1)
                        .minimumScaleFactor(0.6)
                    Text(includesGroupShare ? "Spending\nincl. group" : "Your Spending")
                        .font(.system(size: 11))
                        .multilineTextAlignment(.center)
                        .foregroundStyle(Theme.secondaryText)
                }
                .frame(width: 88)
            }

            VStack(alignment: .leading, spacing: 10) {
                ForEach(spending) { item in
                    HStack(spacing: 8) {
                        Circle()
                            .fill(item.category.color)
                            .frame(width: 9, height: 9)
                        Text(item.category.title)
                            .font(.system(size: 13))
                            .foregroundStyle(Theme.navy)
                            .lineLimit(1)
                            .minimumScaleFactor(0.75)
                        Spacer(minLength: 8)
                        Text(item.share.formatted(.percent.precision(.fractionLength(0))))
                            .font(.system(size: 13, weight: .semibold))
                            .foregroundStyle(Theme.navy)
                            .fixedSize()
                    }
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)
        }
    }
}

// MARK: - Rows

private struct RecentTransactionRow: View {
    let transaction: TransactionItem

    var body: some View {
        HStack(spacing: 14) {
            CategoryIcon(transaction.category)
            VStack(alignment: .leading, spacing: 2) {
                Text(transaction.merchant)
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundStyle(Theme.navy)
                Text(transaction.category.title)
                    .font(.system(size: 13))
                    .foregroundStyle(Theme.secondaryText)
            }
            Spacer(minLength: 8)
            Text(transaction.amount.currency(signed: true))
                .font(.system(size: 15, weight: .semibold))
                .foregroundStyle(transaction.amount > 0 ? Theme.green : Theme.red)
                .fixedSize()
        }
        .padding(.vertical, 10)
    }
}

private struct GroupBalanceRow: View {
    let balance: GroupBalance

    private var status: String {
        if balance.amount > 0 { return "You are owed" }
        if balance.amount < 0 { return "You owe" }
        return "Settled"
    }

    var body: some View {
        HStack(spacing: 14) {
            CategoryIcon(systemName: balance.icon, color: balance.color)
            VStack(alignment: .leading, spacing: 2) {
                Text(balance.name)
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundStyle(Theme.navy)
                Text(status)
                    .font(.system(size: 13))
                    .foregroundStyle(Theme.secondaryText)
            }
            Spacer(minLength: 8)
            Text(balance.amount.magnitude.currency())
                .font(.system(size: 15, weight: .semibold))
                .foregroundStyle(balance.amount < 0 ? Theme.red : Theme.green)
                .fixedSize()
        }
        .padding(.vertical, 10)
    }
}

private struct KeyInsightRow: View {
    let insight: CategoryInsight

    private var color: Color { insight.isPositive ? Theme.green : Theme.red }

    var body: some View {
        HStack(alignment: .top, spacing: 10) {
            Image(systemName: insight.isPositive ? "arrow.down" : "arrow.up")
                .font(.system(size: 16, weight: .bold))
                .foregroundStyle(color)
            Text(insight.headline)
                .font(.system(size: 18, weight: .bold))
                .foregroundStyle(color)
                .frame(width: 52, alignment: .leading)
            Text(insight.detail)
                .font(.system(size: 13))
                .foregroundStyle(Theme.secondaryText)
                .fixedSize(horizontal: false, vertical: true)
        }
        .accessibilityElement(children: .combine)
    }
}

// MARK: - Income vs expenses chart

private struct CashFlowChart: View {
    let points: [MonthlyCashFlow]

    var body: some View {
        Chart(points) { point in
            BarMark(
                x: .value("Month", point.month),
                y: .value("Amount", point.income),
                width: .fixed(14)
            )
            .foregroundStyle(by: .value("Series", "Income"))
            .position(by: .value("Series", "Income"))
            .cornerRadius(4)

            BarMark(
                x: .value("Month", point.month),
                y: .value("Amount", point.expenses),
                width: .fixed(14)
            )
            .foregroundStyle(by: .value("Series", "Expenses"))
            .position(by: .value("Series", "Expenses"))
            .cornerRadius(4)
        }
        .chartForegroundStyleScale([
            "Income": Theme.purple,
            "Expenses": Theme.orange,
        ])
        .chartLegend(position: .top, alignment: .leading)
        .chartYAxis {
            AxisMarks(position: .leading) { value in
                AxisGridLine().foregroundStyle(Theme.border)
                AxisValueLabel {
                    if let amount = value.as(Double.self) {
                        // Short form in the user's currency, e.g. "$1.2K" or "CA$800".
                        Text(amount, format: .currency(code: DisplayCurrency.shared.code)
                            .notation(.compactName).precision(.fractionLength(0...1)))
                    }
                }
            }
        }
        .frame(height: 180)
    }
}

// MARK: - Previews

/// Previews build their own data rather than sharing a fixture, so nothing
/// placeholder-shaped can leak into the running app.
private enum PreviewData {
    static let summary = DashboardSummary(
        month: "2026-11", spent: 2_352, personalSpent: 1_980, groupShare: 372,
        income: 4_800, budget: 4_000, remaining: 1_648,
        groupBalances: [
            GroupBalance(name: "Apartment", icon: "house.fill", color: Theme.orange, amount: 84.20),
            GroupBalance(name: "Montreal Trip", icon: "airplane", color: Theme.purple, amount: -42.50),
        ])

    static let derived = DashboardInsights(
        spending: [
            CategorySpending(category: .housing, share: 0.51),
            CategorySpending(category: .groceries, share: 0.21),
            CategorySpending(category: .dining, share: 0.16),
            CategorySpending(category: .other, share: 0.12),
        ],
        recent: [
            TransactionItem(merchant: "Loblaws", category: .groceries, date: .now, amount: -126.42),
            TransactionItem(merchant: "Paycheque", category: .income, date: .now, amount: 2_400),
        ],
        cashFlow: [
            MonthlyCashFlow(month: "Sep", income: 3_950, expenses: 3_000),
            MonthlyCashFlow(month: "Oct", income: 4_800, expenses: 2_352),
            MonthlyCashFlow(month: "Nov", income: 4_800, expenses: 2_352),
        ],
        insights: [
            CategoryInsight(category: .dining, headline: "34%",
                            detail: "Dining spending increased vs last month", isPositive: false),
        ],
        months: ["2026-11", "2026-10", "2026-09"])
}

#Preview {
    DashboardView(userName: "Yazan", state: .loaded(PreviewData.summary),
                  derived: PreviewData.derived, selectedMonth: "2026-11")
        .background(Theme.background)
        .environment(SessionStore(previewUser: .preview))
}

#Preview("Empty") {
    DashboardView(state: .loaded(DashboardSummary(month: "2026-11", spent: 0, income: 0)))
        .background(Theme.background)
        .environment(SessionStore(previewUser: .preview))
}

#Preview("No budget") {
    DashboardView(state: .loaded(DashboardSummary(month: "2026-11", spent: 145, income: 900)),
                  derived: PreviewData.derived)
        .background(Theme.background)
        .environment(SessionStore(previewUser: .preview))
}

#Preview("Over budget") {
    DashboardView(state: .loaded(DashboardSummary(month: "2026-11", spent: 845, personalSpent: 700,
                                                  groupShare: 145, income: 900, budget: 750,
                                                  remaining: -95,
                                                  groupBalances: PreviewData.summary.groupBalances)),
                  derived: PreviewData.derived)
        .background(Theme.background)
        .environment(SessionStore(previewUser: .preview))
}

#Preview("Error") {
    DashboardView(state: .failed("Can't reach the MoneyMate server at http://127.0.0.1:8080."))
        .background(Theme.background)
        .environment(SessionStore(previewUser: .preview))
}

#Preview("Wide", traits: .fixedLayout(width: 940, height: 1400)) {
    DashboardView(userName: "Yazan", state: .loaded(PreviewData.summary), derived: PreviewData.derived)
        .background(Theme.background)
        .environment(\.horizontalSizeClass, .regular)
}
