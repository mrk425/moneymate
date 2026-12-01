//
//  TransactionsView.swift
//  MoneyMate
//
//  Transactions screen: filter bar, summary stats, and the user's personal income and
//  expenses grouped by month, loaded from /api/v1/personal-expenses. Tap Add or a row to change them.
//
//  The list includes the user's share of group expenses, which the backend adds to their
//  personal spending and budgets (story #18). Those rows are tagged and are not editable
//  here, so this screen's totals match the dashboard's without pretending the user entered
//  them.
//

import SwiftUI

enum TransactionFilter: String, CaseIterable, Identifiable {
    case all, income, expenses
    var id: Self { self }
    var title: String { rawValue.capitalized }
}

struct TransactionsView: View {
    private enum Sheet: Identifiable {
        case add
        case edit(APIPersonalExpense)

        var id: String {
            switch self {
            case .add: "add"
            case .edit(let expense): "edit-\(expense.id)"
            }
        }
    }

    @Environment(SessionStore.self) private var session

    @State private var expenses: [APIPersonalExpense] = []
    @State private var hasLoaded = false
    @State private var errorMessage: String?
    @State private var sheet: Sheet?
    @State private var filter: TransactionFilter = .all
    @State private var searchText = ""
    /// The filter sheet's choices, applied by the backend.
    @State private var filters = TransactionFilters()
    /// What the backend returned for `filters`; nil until it answers (or with no filters).
    @State private var filtered: [APIPersonalExpense]?
    @State private var isShowingFilters = false
    /// Why a tapped row can't be edited; nil when no note is showing.
    @State private var lockedNote: String?

    /// The entries the list starts from: everything, or the backend's filtered list.
    private var listed: [APIPersonalExpense] {
        filters.isActive ? (filtered ?? []) : expenses
    }

    private var sections: [TransactionSection] {
        PersonalExpenseLedger.sections(PersonalExpenseLedger.visible(listed, filter: filter, search: searchText))
    }

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 24) {
                PageHeader(
                    title: "Transactions",
                    subtitle: "Track and manage all your income and expenses",
                    actionTitle: "Add"
                ) {
                    sheet = .add
                }

                FilterBar(filter: $filter, searchText: $searchText, activeFilters: filters.activeCount) {
                    isShowingFilters = true
                }

                if filters.isActive {
                    ActiveFiltersRow(filters: filters) { filters = TransactionFilters() }
                }

                SummaryCard(summary: PersonalExpenseLedger.summary(expenses))

                if let errorMessage {
                    Text(errorMessage)
                        .font(.system(size: 14))
                        .foregroundStyle(Theme.red)
                } else if !hasLoaded || (filters.isActive && filtered == nil) {
                    ProgressView().frame(maxWidth: .infinity)
                } else if sections.isEmpty {
                    Text(expenses.isEmpty ? "No entries yet. Tap Add to record income or an expense." : "Nothing matches.")
                        .font(.system(size: 14))
                        .foregroundStyle(Theme.secondaryText)
                }

                ForEach(sections) { section in
                    MonthSectionCard(section: section) { item in
                        guard let expense = listed.first(where: { $0.id == item.expenseId }) else { return }
                        if expense.isEditable {
                            sheet = .edit(expense)
                        } else {
                            lockedNote = expense.source.lockedReason
                        }
                    }
                }
            }
            .padding(28)
        }
        .scrollIndicators(.hidden)
        .refreshable { await load() }
        .task { await load() }
        // Show the spinner rather than the last filters' results while new ones load.
        .onChange(of: filters) { _, _ in filtered = nil }
        .task(id: filters) { await loadFiltered() }
        .sheet(isPresented: $isShowingFilters) {
            TransactionFiltersSheet(filters: $filters)
        }
        .sheet(item: $sheet) { sheet in
            switch sheet {
            case .add:
                PersonalExpenseSheet { await load() }
            case .edit(let expense):
                PersonalExpenseSheet(existing: expense) { await load() }
            }
        }
        .alert("Added by a group",
               isPresented: Binding(get: { lockedNote != nil },
                                    set: { if !$0 { lockedNote = nil } })) {
            Button("OK", role: .cancel) {}
        } message: {
            Text(lockedNote ?? "")
        }
    }

    private func load() async {
        do {
            expenses = try await session.personalExpenses()
            errorMessage = nil
        } catch where !error.isCancellation {
            errorMessage = error.localizedDescription
        } catch {}
        hasLoaded = true
        if filters.isActive { await loadFiltered() }
    }

    /// Asks the backend for the entries matching the filter sheet.
    private func loadFiltered() async {
        guard filters.isActive else {
            filtered = nil
            return
        }
        let wanted = filters
        do {
            let result = try await session.personalExpenses(filters: wanted)
            // A newer choice may have replaced these filters while the request was out.
            guard wanted == filters else { return }
            filtered = result
            errorMessage = nil
        } catch where !error.isCancellation {
            errorMessage = error.localizedDescription
        } catch {}
    }
}

// MARK: - Filter bar

private struct FilterBar: View {
    @Binding var filter: TransactionFilter
    @Binding var searchText: String
    /// How many filter-sheet filters are on, shown as a badge on the button.
    let activeFilters: Int
    let onShowFilters: () -> Void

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
        Button(action: onShowFilters) {
            Image(systemName: "line.3.horizontal.decrease")
                .font(.system(size: 16, weight: .semibold))
                .foregroundStyle(activeFilters > 0 ? .white : Theme.navy)
                .frame(width: 42, height: 42)
                .background(activeFilters > 0 ? Theme.purple : Theme.card,
                            in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                .overlay(
                    RoundedRectangle(cornerRadius: 12, style: .continuous)
                        .stroke(activeFilters > 0 ? .clear : Theme.border, lineWidth: 1)
                )
                .overlay(alignment: .topTrailing) {
                    if activeFilters > 0 {
                        Text("\(activeFilters)")
                            .font(.system(size: 11, weight: .bold))
                            .foregroundStyle(Theme.purple)
                            .frame(minWidth: 18, minHeight: 18)
                            .background(.white, in: Circle())
                            .overlay(Circle().stroke(Theme.purple, lineWidth: 1.5))
                            .offset(x: 6, y: -6)
                    }
                }
        }
        .buttonStyle(.plain)
        .accessibilityLabel("Filters")
        .accessibilityValue(activeFilters > 0 ? "\(activeFilters) on" : "Off")
    }
}

/// What the filter sheet has applied, with a way to clear it.
private struct ActiveFiltersRow: View {
    let filters: TransactionFilters
    let onClear: () -> Void

    private var labels: [String] {
        var labels: [String] = []
        if let category = filters.category { labels.append(category.title) }
        if let source = filters.source { labels.append(source.filterTitle) }
        let range = TransactionDateRange.matching(from: filters.from, to: filters.to)
        if range == .custom {
            labels.append("\(filters.from ?? "…") to \(filters.to ?? "…")")
        } else if range != .anyTime {
            labels.append(range.title)
        }
        return labels
    }

    var body: some View {
        HStack(spacing: 8) {
            ScrollView(.horizontal, showsIndicators: false) {
                HStack(spacing: 8) {
                    ForEach(labels, id: \.self) { label in
                        SourceTag(text: label, color: Theme.purple)
                    }
                }
            }
            Button("Clear", action: onClear)
                .font(.system(size: 14, weight: .semibold))
                .foregroundStyle(Theme.purple)
                .accessibilityLabel("Clear filters")
        }
    }
}

// MARK: - Summary

private struct SummaryCard: View {
    let summary: TransactionsSummary

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            ViewThatFits(in: .horizontal) {
                HStack(spacing: 24) { stats }
                VStack(alignment: .leading, spacing: 16) { stats }
            }
            .frame(maxWidth: .infinity, alignment: .leading)

            // Spells out the gap between "what I entered" and "what I spent", so the
            // total here reads the same way as the dashboard's.
            if summary.hasGroupShare {
                Label("Total Expenses includes \(summary.groupShareExpenses.currency()) of group "
                      + "expense shares. Your own entries come to \(summary.ownExpenses.currency()).",
                      systemImage: "person.2.fill")
                    .font(.system(size: 13))
                    .foregroundStyle(Theme.secondaryText)
            }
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
    let onSelect: (TransactionItem) -> Void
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
                        TransactionRow(transaction: transaction) { onSelect(transaction) }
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
    let onTap: () -> Void

    private var isIncome: Bool { transaction.amount > 0 }

    private var tagColor: Color {
        switch transaction.source {
        case .personal, .recurring: Theme.purple
        case .groupShare, .groupSettlement: Theme.orange
        }
    }

    var body: some View {
        Button(action: onTap) {
            HStack(spacing: 12) {
                VStack(spacing: 0) {
                    Text(transaction.date.formatted(.dateTime.month(.abbreviated)))
                        .font(.system(size: 11))
                        .foregroundStyle(Theme.secondaryText)
                    Text(transaction.date.formatted(.dateTime.day()))
                        .font(.system(size: 16, weight: .semibold))
                        .foregroundStyle(Theme.navy)
                }
                .frame(width: 32)

                CategoryIcon(transaction.category, size: 40)

                // Takes the room the date, icon and amount leave. The category stays on one
                // line; on a narrow screen the tag moves under it instead of squeezing it.
                VStack(alignment: .leading, spacing: 3) {
                    Text(transaction.merchant)
                        .font(.system(size: 16, weight: .semibold))
                        .foregroundStyle(Theme.navy)
                        .lineLimit(2)
                    ViewThatFits(in: .horizontal) {
                        HStack(spacing: 6) { categoryText.fixedSize(horizontal: true, vertical: false); tagView }
                        // A long custom category name is cut short with "…" rather than wrapped.
                        VStack(alignment: .leading, spacing: 4) { categoryText; tagView }
                    }
                }
                .frame(maxWidth: .infinity, alignment: .leading)

                Text(transaction.amount.currency(signed: true))
                    .font(.system(size: 16, weight: .semibold))
                    .foregroundStyle(isIncome ? Theme.green : Theme.red)
                    .fixedSize()

                // A locked row opens a note rather than the editor, so it gets the
                // info glyph instead of the usual chevron.
                Image(systemName: transaction.source.isEditable ? "chevron.right" : "info.circle")
                    .font(.system(size: 13, weight: .semibold))
                    .foregroundStyle(Theme.secondaryText.opacity(0.6))
            }
            .padding(.vertical, 12)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
    }

    private var categoryText: some View {
        Text(transaction.category.title)
            .font(.system(size: 13))
            .foregroundStyle(Theme.secondaryText)
            .lineLimit(1)
    }

    @ViewBuilder
    private var tagView: some View {
        if let tag = transaction.source.tag {
            SourceTag(text: tag, color: tagColor)
        }
    }
}

/// Small pill marking where a row came from, e.g. "Group share".
private struct SourceTag: View {
    let text: String
    let color: Color

    var body: some View {
        Text(text)
            .font(.system(size: 11, weight: .semibold))
            .foregroundStyle(color)
            .padding(.horizontal, 7)
            .padding(.vertical, 2)
            .background(color.opacity(0.14), in: Capsule())
            .fixedSize()
    }
}

#Preview {
    TransactionsView()
        .background(Theme.background)
        .environment(SessionStore(previewUser: .preview))
}
