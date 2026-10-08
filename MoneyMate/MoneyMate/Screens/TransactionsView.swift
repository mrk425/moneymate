//
//  TransactionsView.swift
//  MoneyMate
//
//  Transactions screen: filter bar, summary stats, and transactions grouped by month.
//  UI only. Filtering, searching and totals will be provided by the C++ core;
//  the filter/search state here is just captured so it can be passed along later.
//

import SwiftUI

enum TransactionFilter: String, CaseIterable, Identifiable {
    case all, income, expenses
    var id: Self { self }
    var title: String { rawValue.capitalized }
}

struct TransactionsView: View {
    var summary: TransactionsSummary = SampleData.transactionsSummary
    var sections: [TransactionSection] = SampleData.transactionSections

    @State private var filter: TransactionFilter = .all
    @State private var searchText = ""

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 24) {
                PageHeader(
                    title: "Transactions",
                    subtitle: "Track and manage all your income and expenses",
                    actionTitle: "Add"
                ) {
                    // TODO: Present add-transaction flow.
                }

                FilterBar(filter: $filter, searchText: $searchText)

                SummaryCard(summary: summary)

                ForEach(sections) { section in
                    MonthSectionCard(section: section)
                }
            }
            .padding(28)
        }
        .scrollIndicators(.hidden)
    }
}

// MARK: - Filter bar

private struct FilterBar: View {
    @Binding var filter: TransactionFilter
    @Binding var searchText: String

    var body: some View {
        ViewThatFits(in: .horizontal) {
            HStack(spacing: 12) {
                pills
                searchField
                filterButton
            }
            VStack(spacing: 12) {
                pills.frame(maxWidth: .infinity, alignment: .leading)
                HStack(spacing: 12) {
                    searchField
                    filterButton
                }
            }
        }
    }

    private var pills: some View {
        HStack(spacing: 8) {
            ForEach(TransactionFilter.allCases) { option in
                let isSelected = option == filter
                Button(option.title) { filter = option }
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundStyle(isSelected ? .white : Theme.secondaryText)
                    .padding(.horizontal, 22)
                    .padding(.vertical, 10)
                    .background(
                        isSelected ? Theme.purple : Theme.card,
                        in: RoundedRectangle(cornerRadius: 12, style: .continuous)
                    )
                    .overlay(
                        RoundedRectangle(cornerRadius: 12, style: .continuous)
                            .stroke(isSelected ? .clear : Theme.border, lineWidth: 1)
                    )
                    .buttonStyle(.plain)
                    .accessibilityAddTraits(isSelected ? .isSelected : [])
            }
        }
        .fixedSize()
    }

    private var searchField: some View {
        HStack(spacing: 8) {
            Image(systemName: "magnifyingglass")
                .foregroundStyle(Theme.secondaryText)
            TextField("Search transactions...", text: $searchText)
                .textFieldStyle(.plain)
        }
        .padding(.horizontal, 14)
        .padding(.vertical, 10)
        .frame(minWidth: 220)
        .background(Theme.card, in: RoundedRectangle(cornerRadius: 12, style: .continuous))
        .overlay(
            RoundedRectangle(cornerRadius: 12, style: .continuous)
                .stroke(Theme.border, lineWidth: 1)
        )
    }

    private var filterButton: some View {
        Button {
            // TODO: Present advanced filters.
        } label: {
            Image(systemName: "line.3.horizontal.decrease")
                .font(.system(size: 16, weight: .semibold))
                .foregroundStyle(Theme.navy)
                .frame(width: 42, height: 42)
                .background(Theme.card, in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                .overlay(
                    RoundedRectangle(cornerRadius: 12, style: .continuous)
                        .stroke(Theme.border, lineWidth: 1)
                )
        }
        .buttonStyle(.plain)
        .accessibilityLabel("Filters")
    }
}

// MARK: - Summary

private struct SummaryCard: View {
    let summary: TransactionsSummary

    var body: some View {
        ViewThatFits(in: .horizontal) {
            HStack(spacing: 24) { stats }
            VStack(alignment: .leading, spacing: 16) { stats }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .cardStyle()
    }

    @ViewBuilder
    private var stats: some View {
        StatItem(icon: "arrow.down.left", color: Theme.green,
                 value: summary.totalIncome.currency(), label: "Total Income")
        Spacer(minLength: 0)
        StatItem(icon: "arrow.up.right", color: Theme.purple,
                 value: summary.totalExpenses.currency(), label: "Total Expenses")
        Spacer(minLength: 0)
        HStack(alignment: .top, spacing: 12) {
            StatItem(icon: "wallet.bifold.fill", color: Theme.orange,
                     value: summary.netBalance.currency(), label: "Net Balance")
            ChangeBadge(change: summary.netChange)
        }
    }
}

private struct StatItem: View {
    let icon: String
    let color: Color
    let value: String
    let label: String

    var body: some View {
        HStack(spacing: 14) {
            CategoryIcon(systemName: icon, color: color, size: 48)
            VStack(alignment: .leading, spacing: 2) {
                Text(value)
                    .font(.system(size: 20, weight: .bold))
                    .foregroundStyle(Theme.navy)
                Text(label)
                    .font(.system(size: 13))
                    .foregroundStyle(Theme.secondaryText)
            }
        }
        .accessibilityElement(children: .combine)
    }
}

/// "↑ 12%  vs last month" pill. Green when positive, red when negative.
struct ChangeBadge: View {
    let change: Double
    /// When true, a decrease is good (e.g. spending), so colours are flipped.
    var lowerIsBetter = false

    private var isGood: Bool { lowerIsBetter ? change <= 0 : change >= 0 }

    var body: some View {
        VStack(alignment: .leading, spacing: 2) {
            Label(abs(change).formatted(.percent.precision(.fractionLength(0))),
                  systemImage: change >= 0 ? "arrow.up" : "arrow.down")
                .font(.system(size: 13, weight: .semibold))
                .foregroundStyle(isGood ? Theme.green : Theme.red)
            Text("vs last month")
                .font(.system(size: 11))
                .foregroundStyle(Theme.secondaryText)
        }
    }
}

// MARK: - Month section

private struct MonthSectionCard: View {
    let section: TransactionSection
    @State private var isExpanded = true

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            Button {
                withAnimation(.snappy) { isExpanded.toggle() }
            } label: {
                HStack {
                    Text(section.title)
                        .font(.system(size: 18, weight: .bold))
                        .foregroundStyle(Theme.navy)
                    Spacer()
                    Text(section.total.currency(signed: true))
                        .font(.system(size: 14, weight: .medium))
                        .foregroundStyle(Theme.secondaryText)
                    Image(systemName: "chevron.down")
                        .font(.system(size: 13, weight: .semibold))
                        .foregroundStyle(Theme.secondaryText)
                        .rotationEffect(.degrees(isExpanded ? 0 : -90))
                }
                .contentShape(Rectangle())
            }
            .buttonStyle(.plain)

            if isExpanded {
                VStack(spacing: 0) {
                    ForEach(section.transactions) { transaction in
                        TransactionRow(transaction: transaction)
                        if transaction.id != section.transactions.last?.id {
                            Divider().overlay(Theme.border)
                        }
                    }
                }
                .padding(.top, 8)
            }
        }
        .cardStyle()
    }
}

private struct TransactionRow: View {
    let transaction: TransactionItem

    private var isIncome: Bool { transaction.amount > 0 }

    var body: some View {
        Button {
            // TODO: Show transaction details.
        } label: {
            HStack(spacing: 16) {
                VStack(spacing: 0) {
                    Text(transaction.date.formatted(.dateTime.month(.abbreviated)))
                        .font(.system(size: 11))
                        .foregroundStyle(Theme.secondaryText)
                    Text(transaction.date.formatted(.dateTime.day()))
                        .font(.system(size: 16, weight: .semibold))
                        .foregroundStyle(Theme.navy)
                }
                .frame(width: 34)

                CategoryIcon(transaction.category)

                VStack(alignment: .leading, spacing: 2) {
                    Text(transaction.merchant)
                        .font(.system(size: 16, weight: .semibold))
                        .foregroundStyle(Theme.navy)
                    Text(transaction.category.title)
                        .font(.system(size: 13))
                        .foregroundStyle(Theme.secondaryText)
                }

                Spacer(minLength: 8)

                Text(transaction.amount.currency(signed: true))
                    .font(.system(size: 16, weight: .semibold))
                    .foregroundStyle(isIncome ? Theme.green : Theme.red)
                    .fixedSize()

                Image(systemName: "chevron.right")
                    .font(.system(size: 13, weight: .semibold))
                    .foregroundStyle(Theme.secondaryText.opacity(0.6))
            }
            .padding(.vertical, 12)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
    }
}

#Preview {
    TransactionsView()
        .background(Theme.background)
}
