//
//  BudgetsView.swift
//  MoneyMate
//
//  Budgets screen: month picker, total budget card, per-category budgets,
//  spending trend chart, and category insights.
//  UI only. All amounts/percentages are supplied pre-calculated (from the C++ core later).
//

import Charts
import SwiftUI

struct BudgetsView: View {
    var overview: BudgetOverview = SampleData.budgetOverview
    var categories: [CategoryBudget] = SampleData.categoryBudgets
    var trend: [SpendingTrendPoint] = SampleData.spendingTrend
    var insights: [CategoryInsight] = SampleData.categoryInsights

    @Environment(SessionStore.self) private var session

    /// Story #9: unread 80% and 100% alerts written by BudgetAlertService. The rest of this
    /// screen is still sample data, so these are loaded on their own.
    @State private var alerts: [APINotification] = []
    @State private var dismissing: Set<Int64> = []

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 24) {
                PageHeader(
                    title: "Budgets",
                    subtitle: "Set limits, track your spending and stay on top of your goals",
                    actionTitle: "Add Budget"
                ) {
                    // TODO: Present add-budget flow.
                }

                if !alerts.isEmpty {
                    BudgetAlertsCard(alerts: alerts, dismissing: dismissing) { alert in
                        Task { await dismiss(alert) }
                    }
                }

                MonthPicker(title: overview.monthTitle)

                TotalBudgetCard(overview: overview)

                CategoryBudgetsCard(categories: categories)

                ViewThatFits(in: .horizontal) {
                    HStack(alignment: .top, spacing: 24) {
                        SpendingTrendCard(points: trend)
                            .frame(minWidth: 380)
                        InsightsCard(insights: insights)
                            .frame(width: 300)
                    }
                    VStack(spacing: 24) {
                        SpendingTrendCard(points: trend)
                        InsightsCard(insights: insights)
                    }
                }
            }
            .padding(28)
        }
        .scrollIndicators(.hidden)
        .task { await loadAlerts() }
        .refreshable { await loadAlerts() }
    }

    /// A failure here leaves the rest of the screen usable, so it is deliberately silent:
    /// an alert that cannot be fetched is not worth blocking the budgets on.
    private func loadAlerts() async {
        guard session.user != nil else { return }
        let fetched = try? await session.notifications()
        alerts = (fetched ?? []).filter { $0.isBudgetAlert && !$0.isRead }
    }

    private func dismiss(_ alert: APINotification) async {
        dismissing.insert(alert.id)
        defer { dismissing.remove(alert.id) }
        do {
            try await session.markNotificationRead(id: alert.id)
            alerts.removeAll { $0.id == alert.id }
        } catch {
            // Keep the alert on screen; marking read is idempotent so a retry is safe.
        }
    }
}

// MARK: - Budget alerts

/// Story #9: shows the unread budget threshold alerts above the budget itself, so someone
/// who is about to overspend sees it before the numbers.
private struct BudgetAlertsCard: View {
    let alerts: [APINotification]
    let dismissing: Set<Int64>
    let onDismiss: (APINotification) -> Void

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text(alerts.count == 1 ? "Budget Alert" : "Budget Alerts")
                .font(.headline)
                .foregroundStyle(Theme.navy)

            ForEach(alerts) { alert in
                row(for: alert)
                if alert.id != alerts.last?.id {
                    Divider()
                }
            }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .cardStyle()
    }

    @ViewBuilder
    private func row(for alert: APINotification) -> some View {
        HStack(alignment: .top, spacing: 14) {
            CategoryIcon(systemName: isOverBudget(alert) ? "exclamationmark.octagon.fill"
                                                         : "exclamationmark.triangle.fill",
                         color: isOverBudget(alert) ? Theme.red : Theme.orange,
                         size: 44)
            VStack(alignment: .leading, spacing: 4) {
                Text(alert.message)
                    .font(.subheadline)
                    .foregroundStyle(Theme.navy)
                    .fixedSize(horizontal: false, vertical: true)
                Text(alert.createdAt.prefix(10))
                    .font(.caption)
                    .foregroundStyle(Theme.secondaryText)
            }
            Spacer(minLength: 8)
            if dismissing.contains(alert.id) {
                ProgressView()
            } else {
                Button("Dismiss") { onDismiss(alert) }
                    .font(.subheadline.weight(.semibold))
                    .foregroundStyle(Theme.purple)
                    .buttonStyle(.plain)
                    .accessibilityIdentifier("budget.alert.dismiss.\(alert.id)")
            }
        }
    }

    private func isOverBudget(_ alert: APINotification) -> Bool {
        alert.type == APINotification.budgetReachedType
    }
}

// MARK: - Month picker

private struct MonthPicker: View {
    let title: String

    var body: some View {
        Menu {
            // TODO: Populate with available months from the core.
            Button(title) {}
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

// MARK: - Total budget

private struct TotalBudgetCard: View {
    let overview: BudgetOverview

    var body: some View {
        ViewThatFits(in: .horizontal) {
            HStack(alignment: .center, spacing: 20) {
                CategoryIcon(systemName: "banknote.fill", color: Theme.green, size: 60)
                totals.frame(minWidth: 260)
                Spacer(minLength: 12)
                remaining
            }
            VStack(alignment: .leading, spacing: 16) {
                HStack(spacing: 16) {
                    CategoryIcon(systemName: "banknote.fill", color: Theme.green, size: 52)
                    Spacer()
                    remaining
                }
                totals
            }
        }
        .cardStyle()
    }

    private var totals: some View {
        VStack(alignment: .leading, spacing: 10) {
            Text("Total Budget")
                .font(.system(size: 14))
                .foregroundStyle(Theme.secondaryText)

            HStack(alignment: .firstTextBaseline, spacing: 6) {
                Text(overview.spent.currency())
                    .font(.system(size: 30, weight: .bold))
                    .foregroundStyle(Theme.navy)
                Text("/ \(overview.limit.currency())")
                    .font(.system(size: 18, weight: .medium))
                    .foregroundStyle(Theme.secondaryText)
            }
            .lineLimit(1)
            .minimumScaleFactor(0.7)

            HStack(spacing: 12) {
                ProgressBar(progress: overview.progress, color: Theme.teal, height: 12)
                Text(overview.progress.formatted(.percent.precision(.fractionLength(0))))
                    .font(.system(size: 14, weight: .semibold))
                    .foregroundStyle(Theme.navy)
            }
        }
    }

    private var remaining: some View {
        VStack(alignment: .leading, spacing: 14) {
            VStack(alignment: .leading, spacing: 2) {
                Text(overview.remaining.currency())
                    .font(.system(size: 20, weight: .bold))
                    .foregroundStyle(Theme.navy)
                Text("Remaining")
                    .font(.system(size: 13))
                    .foregroundStyle(Theme.secondaryText)
            }
            ChangeBadge(change: overview.changeVsLastMonth, lowerIsBetter: true)
        }
        .fixedSize()
    }
}

// MARK: - Category budgets

private struct CategoryBudgetsCard: View {
    let categories: [CategoryBudget]

    var body: some View {
        VStack(alignment: .leading, spacing: 20) {
            Text("Budgets by Category")
                .font(.system(size: 18, weight: .bold))
                .foregroundStyle(Theme.navy)

            ForEach(categories) { item in
                CategoryBudgetRow(item: item)
            }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .cardStyle()
    }
}

private struct CategoryBudgetRow: View {
    let item: CategoryBudget
    @Environment(\.horizontalSizeClass) private var horizontalSizeClass

    private var categoryName: some View {
        Text(item.category.title)
            .font(.system(size: 15, weight: .semibold))
            .foregroundStyle(Theme.navy)
            .lineLimit(1)
    }

    private var amounts: some View {
        HStack(spacing: 4) {
            Text(item.spent.currency())
                .font(.system(size: 14, weight: .semibold))
                .foregroundStyle(Theme.navy)
            Text("/ \(item.limit.currency())")
                .font(.system(size: 13))
                .foregroundStyle(Theme.secondaryText)
        }
        .fixedSize()
    }

    private var percent: some View {
        Text(item.progress.formatted(.percent.precision(.fractionLength(0))))
            .font(.system(size: 13, weight: .semibold))
            .foregroundStyle(Theme.secondaryText)
    }

    var body: some View {
        Button {
            // TODO: Show/edit category budget.
        } label: {
            HStack(spacing: 16) {
                CategoryIcon(item.category)

                if horizontalSizeClass == .compact {
                    // Narrow screens: name + percent on top, then amounts, then the bar.
                    VStack(alignment: .leading, spacing: 6) {
                        HStack {
                            categoryName
                            Spacer(minLength: 8)
                            percent
                        }
                        amounts
                        ProgressBar(progress: item.progress, color: item.category.color)
                    }
                } else {
                    categoryName
                        .frame(width: 140, alignment: .leading)

                    VStack(alignment: .leading, spacing: 6) {
                        amounts
                        ProgressBar(progress: item.progress, color: item.category.color)
                    }

                    percent
                        .frame(width: 44, alignment: .trailing)
                }

                Image(systemName: "chevron.right")
                    .font(.system(size: 13, weight: .semibold))
                    .foregroundStyle(Theme.secondaryText.opacity(0.6))
            }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
    }
}

// MARK: - Spending trend

private struct SpendingTrendCard: View {
    let points: [SpendingTrendPoint]

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            HStack {
                Text("Spending Trend")
                    .font(.system(size: 18, weight: .bold))
                    .foregroundStyle(Theme.navy)
                Spacer()
                Menu {
                    // TODO: Range options once the core supports them.
                    Button("Last 6 Months") {}
                } label: {
                    HStack(spacing: 4) {
                        Text("Last 6 Months")
                        Image(systemName: "chevron.down")
                    }
                    .font(.system(size: 13, weight: .medium))
                    .foregroundStyle(Theme.secondaryText)
                }
            }

            Chart(points) { point in
                BarMark(
                    x: .value("Month", point.month),
                    y: .value("Amount", point.spending),
                    width: .fixed(14)
                )
                .foregroundStyle(by: .value("Series", "Spending"))
                .position(by: .value("Series", "Spending"))
                .clipShape(Capsule())

                BarMark(
                    x: .value("Month", point.month),
                    y: .value("Amount", point.budget),
                    width: .fixed(14)
                )
                .foregroundStyle(by: .value("Series", "Budget"))
                .position(by: .value("Series", "Budget"))
                .clipShape(Capsule())
            }
            .chartForegroundStyleScale([
                "Spending": Theme.purple,
                "Budget": Theme.purpleSoft,
            ])
            .chartLegend(position: .top, alignment: .leading)
            .chartYAxis {
                AxisMarks(position: .leading) { value in
                    AxisGridLine().foregroundStyle(Theme.border)
                    AxisValueLabel {
                        if let amount = value.as(Double.self) {
                            Text("\(amount / 1000, format: .number.precision(.fractionLength(0...1)))k")
                        }
                    }
                }
            }
            .frame(height: 220)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .cardStyle()
    }
}

// MARK: - Insights

private struct InsightsCard: View {
    let insights: [CategoryInsight]

    var body: some View {
        VStack(alignment: .leading, spacing: 18) {
            Text("Category Insights")
                .font(.system(size: 18, weight: .bold))
                .foregroundStyle(Theme.navy)

            ForEach(insights) { insight in
                HStack(alignment: .top, spacing: 12) {
                    CategoryIcon(insight.category, size: 36)
                    VStack(alignment: .leading, spacing: 2) {
                        Label(insight.headline, systemImage: insight.isPositive ? "arrow.down" : "arrow.up")
                            .font(.system(size: 15, weight: .bold))
                            .foregroundStyle(insight.isPositive ? Theme.green : Theme.red)
                        Text(insight.detail)
                            .font(.system(size: 13))
                            .foregroundStyle(Theme.secondaryText)
                            .fixedSize(horizontal: false, vertical: true)
                    }
                }
                .accessibilityElement(children: .combine)
            }

            HStack(alignment: .top, spacing: 10) {
                Image(systemName: "lightbulb.fill")
                    .foregroundStyle(Theme.purple)
                VStack(alignment: .leading, spacing: 2) {
                    Text("Tip")
                        .font(.system(size: 14, weight: .semibold))
                        .foregroundStyle(Theme.navy)
                    Text("Set a dining budget alert to stay on track this month.")
                        .font(.system(size: 13))
                        .foregroundStyle(Theme.secondaryText)
                        .fixedSize(horizontal: false, vertical: true)
                }
            }
            .padding(14)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(Theme.purpleSoft, in: RoundedRectangle(cornerRadius: 14, style: .continuous))
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .cardStyle()
    }
}

#Preview {
    BudgetsView()
        .background(Theme.background)
        .environment(SessionStore(previewUser: .preview))
}

#Preview("Wide", traits: .fixedLayout(width: 940, height: 1400)) {
    BudgetsView()
        .background(Theme.background)
        .environment(\.horizontalSizeClass, .regular)
        .environment(SessionStore(previewUser: .preview))
}
