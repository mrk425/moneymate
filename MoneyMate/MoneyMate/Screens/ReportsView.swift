//
//  ReportsView.swift
//  MoneyMate
//
//  Reports screen: the end-of-month report from GET /api/v1/reports/month-end.
//  Income and spending, spending by category, budget performance and group activity,
//  with arrows to step between months.
//

import SwiftUI

struct ReportsView: View {
    @Environment(SessionStore.self) private var session

    @State private var month = DashboardAnalytics.currentMonth()
    @State private var report: APIMonthEndReport?
    @State private var errorMessage: String?

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 24) {
                PageHeader(title: "Reports", subtitle: "Look back on your month")

                MonthStepper(title: DashboardSummary.monthTitle(month),
                             canGoForward: month < DashboardAnalytics.currentMonth(),
                             onBack: { month = ReportMonth.shifted(month, by: -1) },
                             onForward: { month = ReportMonth.shifted(month, by: 1) })

                if let errorMessage {
                    Text(errorMessage)
                        .font(.system(size: 14))
                        .foregroundStyle(Theme.red)
                } else if let report {
                    OverviewCard(report: report)
                    ReportCard(title: "Spending by Category") { CategoryBreakdown(report: report) }
                    ReportCard(title: "Budgets") { BudgetPerformance(budgets: report.budgets) }
                    ReportCard(title: "Groups") { GroupActivityList(groups: report.groups) }
                } else {
                    ProgressView().frame(maxWidth: .infinity)
                }
            }
            .padding(28)
        }
        .scrollIndicators(.hidden)
        .refreshable { await load() }
        .task(id: month) { await load() }
    }

    private func load() async {
        if report?.month != month { report = nil }
        do {
            report = try await session.monthEndReport(month: month)
            errorMessage = nil
        } catch where !error.isCancellation {
            errorMessage = error.localizedDescription
        } catch {}
    }
}

// MARK: - Layout

private struct MonthStepper: View {
    let title: String
    let canGoForward: Bool
    let onBack: () -> Void
    let onForward: () -> Void

    var body: some View {
        HStack(spacing: 16) {
            Button(action: onBack) { Image(systemName: "chevron.left") }
                .accessibilityLabel("Previous month")
            Text(title)
                .font(.system(size: 18, weight: .bold))
                .foregroundStyle(Theme.navy)
                .frame(minWidth: 160)
            Button(action: onForward) { Image(systemName: "chevron.right") }
                .disabled(!canGoForward)
                .accessibilityLabel("Next month")
        }
        .font(.system(size: 16, weight: .semibold))
        .foregroundStyle(Theme.purple)
        .buttonStyle(.plain)
    }
}

private struct ReportCard<Content: View>: View {
    let title: String
    @ViewBuilder let content: Content

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            Text(title)
                .font(.system(size: 18, weight: .bold))
                .foregroundStyle(Theme.navy)
            content
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .cardStyle()
    }
}

private struct EmptyNote: View {
    let text: String

    var body: some View {
        Text(text)
            .font(.system(size: 14))
            .foregroundStyle(Theme.secondaryText)
    }
}

// MARK: - Sections

private struct OverviewCard: View {
    let report: APIMonthEndReport

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            ViewThatFits(in: .horizontal) {
                HStack(spacing: 32) { stats }
                VStack(alignment: .leading, spacing: 12) { stats }
            }
            Text("Spending: \(MonthEndReportText.spendingComparison(report))")
                .font(.system(size: 13))
                .foregroundStyle(Theme.secondaryText)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .cardStyle()
    }

    @ViewBuilder
    private var stats: some View {
        Stat(label: "Income", cents: report.incomeCents, color: Theme.green)
        Stat(label: "Spent", cents: report.spentCents, color: Theme.navy)
        Stat(label: "Net", cents: report.netCents, color: report.netCents < 0 ? Theme.red : Theme.green)
    }

    private struct Stat: View {
        let label: String
        let cents: Int64
        let color: Color

        var body: some View {
            VStack(alignment: .leading, spacing: 2) {
                Text(Money.decimal(cents).currency())
                    .font(.system(size: 22, weight: .bold))
                    .foregroundStyle(color)
                Text(label)
                    .font(.system(size: 13))
                    .foregroundStyle(Theme.secondaryText)
            }
            .accessibilityElement(children: .combine)
        }
    }
}

private struct CategoryBreakdown: View {
    let report: APIMonthEndReport

    var body: some View {
        if report.spendingByCategory.isEmpty {
            EmptyNote(text: "No spending recorded this month.")
        }
        VStack(spacing: 14) {
            ForEach(report.spendingByCategory, id: \.category) { total in
                let category = TransactionCategory(serverName: total.category)
                HStack(spacing: 14) {
                    CategoryIcon(category, size: 36)
                    VStack(alignment: .leading, spacing: 6) {
                        HStack {
                            Text(category.title)
                                .font(.system(size: 15, weight: .semibold))
                                .foregroundStyle(Theme.navy)
                            Spacer()
                            Text(Money.decimal(total.amountCents).currency())
                                .font(.system(size: 15, weight: .semibold))
                                .foregroundStyle(Theme.navy)
                        }
                        ProgressBar(progress: MonthEndReportText.share(total.amountCents, of: report.spentCents),
                                    color: category.color, height: 8)
                    }
                }
            }
        }
    }
}

private struct BudgetPerformance: View {
    let budgets: [APIBudgetReport]

    var body: some View {
        if budgets.isEmpty {
            EmptyNote(text: "You don't have any budgets yet.")
        }
        VStack(alignment: .leading, spacing: 18) {
            ForEach(budgets, id: \.budgetId) { budget in
                let over = budget.totals.differenceCents < 0
                VStack(alignment: .leading, spacing: 8) {
                    HStack {
                        Text(budget.budgetName)
                            .font(.system(size: 15, weight: .semibold))
                            .foregroundStyle(Theme.navy)
                        Spacer()
                        Text("\(Money.decimal(budget.totals.actualAmountCents).currency()) of \(Money.decimal(budget.totals.plannedAmountCents).currency())")
                            .font(.system(size: 14))
                            .foregroundStyle(Theme.secondaryText)
                    }
                    ProgressBar(progress: MonthEndReportText.share(budget.totals.actualAmountCents,
                                                                   of: budget.totals.plannedAmountCents),
                                color: over ? Theme.red : Theme.teal, height: 8)
                    Text(MonthEndReportText.budgetStatus(budget.totals))
                        .font(.system(size: 13, weight: .semibold))
                        .foregroundStyle(over ? Theme.red : Theme.green)
                    ForEach(MonthEndReportText.overspentCategories(budget), id: \.category) { line in
                        Text("\(TransactionCategory(serverName: line.category ?? "other").title) over by \(Money.decimal(-line.differenceCents).currency())")
                            .font(.system(size: 13))
                            .foregroundStyle(Theme.red)
                    }
                }
            }
        }
    }
}

private struct GroupActivityList: View {
    let groups: [APIMonthEndReport.GroupActivity]

    var body: some View {
        if groups.isEmpty {
            EmptyNote(text: "You're not in any groups yet.")
        }
        VStack(spacing: 0) {
            ForEach(groups) { group in
                HStack(alignment: .top, spacing: 14) {
                    CategoryIcon(systemName: "person.2.fill", color: Theme.purple, size: 36)
                    VStack(alignment: .leading, spacing: 4) {
                        Text(group.name)
                            .font(.system(size: 15, weight: .semibold))
                            .foregroundStyle(Theme.navy)
                        Text(MonthEndReportText.groupActivity(group))
                            .font(.system(size: 13))
                            .foregroundStyle(Theme.secondaryText)
                            .fixedSize(horizontal: false, vertical: true)
                        Text(BalanceText.summary(netCents: group.netCents))
                            .font(.system(size: 13, weight: .semibold))
                            .foregroundStyle(BalanceText.color(netCents: group.netCents))
                    }
                    Spacer(minLength: 0)
                }
                .padding(.vertical, 10)
                if group.id != groups.last?.id {
                    Divider().overlay(Theme.border)
                }
            }
        }
    }
}

#Preview {
    ReportsView()
        .background(Theme.background)
        .environment(SessionStore(previewUser: .preview))
}
