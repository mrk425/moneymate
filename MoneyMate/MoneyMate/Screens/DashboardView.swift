//
//  DashboardView.swift
//  MoneyMate
//
//  Created by Yazan Shehada on 08/10/2026.
//
//  Dashboard screen: greeting, summary cards, monthly budget, spending by
//  category, recent transactions, group balances, upcoming payments,
//  income vs expenses, and key insights.
//  Group balances come from the backend through AppShell. Everything else
//  is still placeholder data, supplied pre-calculated (from the C++ core later).
//  onNavigate is called by the "See all" buttons so AppShell can switch sections.
//

import Charts
import SwiftUI

struct DashboardView: View {
    var userName: String? = nil
    var overview: BudgetOverview = SampleData.budgetOverview
    var totalIncome: Decimal = SampleData.transactionsSummary.totalIncome
    var spending: [CategorySpending] = SampleData.spendingByCategory
    var recentTransactions: [TransactionItem] = Array((SampleData.transactionSections.first?.transactions ?? []).prefix(4))
    var groupBalances: [GroupBalance] = SampleData.groupBalances
    var upcomingPayments: [UpcomingPayment] = SampleData.upcomingPayments
    var cashFlow: [MonthlyCashFlow] = SampleData.cashFlow
    var insights: [CategoryInsight] = SampleData.categoryInsights
    var onNavigate: (AppSection) -> Void = { _ in }

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 24) {
                header

                ViewThatFits(in: .horizontal) {
                    HStack(spacing: 16) { statCards }
                    LazyVGrid(columns: [GridItem(.adaptive(minimum: 220), spacing: 16)], spacing: 16) { statCards }
                }

                TwoColumns {
                    DashboardCard(title: "Monthly Budget") {
                        MonthlyBudgetContent(overview: overview)
                    }
                } trailing: {
                    DashboardCard(title: "Spending by Category") {
                        SpendingDonut(spending: spending, total: overview.spent)
                    }
                }

                TwoColumns {
                    DashboardCard(title: "Recent Transactions", onSeeAll: { onNavigate(.transactions) }) {
                        RowList(items: recentTransactions) { RecentTransactionRow(transaction: $0) }
                    }
                } trailing: {
                    DashboardCard(title: "Group Balances", onSeeAll: { onNavigate(.groups) }) {
                        if groupBalances.isEmpty {
                            Text("No groups yet.")
                                .font(.system(size: 14))
                                .foregroundStyle(Theme.secondaryText)
                        }
                        RowList(items: groupBalances) { GroupBalanceRow(balance: $0) }
                    }
                }

                TwoColumns {
                    DashboardCard(title: "Upcoming Payments", onSeeAll: { onNavigate(.recurring) }) {
                        RowList(items: upcomingPayments) { UpcomingPaymentRow(payment: $0) }
                    }
                } trailing: {
                    VStack(spacing: 24) {
                        DashboardCard(title: "Monthly Income vs Expenses") {
                            CashFlowChart(points: cashFlow)
                        }
                        DashboardCard(title: "Key Insights", onSeeAll: { onNavigate(.reports) }) {
                            VStack(alignment: .leading, spacing: 14) {
                                ForEach(insights) { KeyInsightRow(insight: $0) }
                            }
                        }
                    }
                }
            }
            .padding(28)
        }
        .scrollIndicators(.hidden)
    }

    private var header: some View {
        ViewThatFits(in: .horizontal) {
            HStack(alignment: .top) {
                greeting
                Spacer(minLength: 16)
                DashboardMonthMenu(title: overview.monthTitle)
            }
            VStack(alignment: .leading, spacing: 16) {
                greeting
                DashboardMonthMenu(title: overview.monthTitle)
            }
        }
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
        DashboardStatCard(icon: "wallet.bifold.fill", color: Theme.green,
                          value: overview.remaining.currency(), label: "Remaining Budget")
        DashboardStatCard(icon: "creditcard.fill", color: Theme.purple,
                          value: overview.spent.currency(), label: "Spent This Month")
        DashboardStatCard(icon: "banknote.fill", color: Theme.orange,
                          value: totalIncome.currency(), label: "Total Income")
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

private struct DashboardMonthMenu: View {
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

private struct DashboardStatCard: View {
    let icon: String
    let color: Color
    let value: String
    let label: String

    var body: some View {
        HStack(spacing: 14) {
            CategoryIcon(systemName: icon, color: color, size: 52)
            VStack(alignment: .leading, spacing: 2) {
                Text(value)
                    .font(.system(size: 22, weight: .bold))
                    .foregroundStyle(Theme.navy)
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
    let overview: BudgetOverview

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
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

            Text("\(overview.remaining.currency()) left this month")
                .font(.system(size: 13))
                .foregroundStyle(Theme.secondaryText)
        }
    }
}

private struct SpendingDonut: View {
    let spending: [CategorySpending]
    let total: Decimal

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
                    Text("Total Spent")
                        .font(.system(size: 11))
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
                        Spacer(minLength: 12)
                        Text(item.share.formatted(.percent.precision(.fractionLength(0))))
                            .font(.system(size: 13, weight: .semibold))
                            .foregroundStyle(Theme.navy)
                    }
                }
            }
            .frame(minWidth: 150)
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

private struct UpcomingPaymentRow: View {
    let payment: UpcomingPayment

    var body: some View {
        HStack(spacing: 14) {
            CategoryIcon(systemName: payment.icon, color: payment.color)
            VStack(alignment: .leading, spacing: 2) {
                Text(payment.name)
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundStyle(Theme.navy)
                Text(payment.dueDate.formatted(date: .long, time: .omitted))
                    .font(.system(size: 13))
                    .foregroundStyle(Theme.secondaryText)
            }
            Spacer(minLength: 8)
            Text(payment.amount.currency())
                .font(.system(size: 15, weight: .semibold))
                .foregroundStyle(Theme.navy)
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
                        Text("$\(amount / 1000, format: .number.precision(.fractionLength(0...1)))k")
                    }
                }
            }
        }
        .frame(height: 180)
    }
}

#Preview {
    DashboardView()
        .background(Theme.background)
}

#Preview("Wide", traits: .fixedLayout(width: 940, height: 1400)) {
    DashboardView()
        .background(Theme.background)
        .environment(\.horizontalSizeClass, .regular)
}
