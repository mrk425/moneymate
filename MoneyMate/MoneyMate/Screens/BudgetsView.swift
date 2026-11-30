//
//  BudgetsView.swift
//  MoneyMate
//
//  Budgets screen (story #8): the user's weekly and monthly budgets from /api/v1/budgets,
//  each with what has been spent so far this week or this month against its limits
//  (from the budget report routes). Add Budget or a card's Edit button opens BudgetSheet.
//

import SwiftUI

struct BudgetsView: View {
    private enum Sheet: Identifiable {
        case add
        case edit(APIBudget)

        var id: String {
            switch self {
            case .add: "add"
            case .edit(let budget): "edit-\(budget.id)"
            }
        }
    }

    /// A budget with its report for the current period. The report is nil if it couldn't load.
    private struct Entry: Identifiable {
        let budget: APIBudget
        let report: APIBudgetReport?
        var id: Int64 { budget.id }
    }

    @Environment(SessionStore.self) private var session

    @State private var entries: [Entry] = []
    @State private var period = BudgetPeriod.current()
    @State private var hasLoaded = false
    @State private var errorMessage: String?
    @State private var sheet: Sheet?

    /// Story #9: unread 80% and 100% alerts written by BudgetAlertService, shown above the
    /// budgets themselves so someone about to overspend sees it before the numbers.
    @State private var alerts: [APINotification] = []
    @State private var dismissing: Set<Int64> = []

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 24) {
                PageHeader(
                    title: "Budgets",
                    subtitle: "Set weekly or monthly limits and see how much is left",
                    actionTitle: "Add Budget"
                ) {
                    sheet = .add
                }

                if !alerts.isEmpty {
                    BudgetAlertsCard(alerts: alerts, dismissing: dismissing) { alert in
                        Task { await dismiss(alert) }
                    }
                }

                if let errorMessage {
                    Text(errorMessage)
                        .font(.system(size: 14))
                        .foregroundStyle(Theme.red)
                } else if !hasLoaded {
                    ProgressView().frame(maxWidth: .infinity)
                } else if entries.isEmpty {
                    Text("No budgets yet. Tap Add Budget to set a weekly or monthly limit for each category.")
                        .font(.system(size: 14))
                        .foregroundStyle(Theme.secondaryText)
                }

                ForEach(entries) { entry in
                    BudgetCard(budget: entry.budget, report: entry.report,
                               periodTitle: period.title(for: entry.budget.budgetFrequency)) {
                        sheet = .edit(entry.budget)
                    }
                }
            }
            .padding(28)
        }
        .scrollIndicators(.hidden)
        .refreshable {
            await load()
            await loadAlerts()
        }
        // Runs again when "Budget month starts on" changes, so the monthly figures follow it.
        .task(id: monthStartDay) {
            await load()
            await loadAlerts()
        }
        .sheet(item: $sheet) { sheet in
            switch sheet {
            case .add:
                BudgetSheet { await load() }
            case .edit(let budget):
                BudgetSheet(existing: budget) { await load() }
            }
        }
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

    /// The user's "Budget month starts on" setting; the backend measures monthly budgets the same way.
    private var monthStartDay: Int { session.user?.preferences.monthStartDay ?? 1 }

    /// Weekly budgets first, then monthly, each in the order the server lists them.
    private func load() async {
        let period = BudgetPeriod.current(monthStartDay: monthStartDay)
        do {
            let budgets = try await session.budgets()
            var reports: [Int64: APIBudgetReport] = [:]
            await withTaskGroup(of: (Int64, APIBudgetReport?).self) { group in
                for budget in budgets {
                    group.addTask { (budget.id, try? await session.currentReport(for: budget, period: period)) }
                }
                for await (id, report) in group { reports[id] = report }
            }
            let ordered = budgets.filter { $0.budgetFrequency == .weekly } + budgets.filter { $0.budgetFrequency == .monthly }
            entries = ordered.map { Entry(budget: $0, report: reports[$0.id]) }
            self.period = period
            errorMessage = nil
            hasLoaded = true
        } catch where !error.isCancellation {
            errorMessage = error.localizedDescription
        } catch {}
    }
}

// MARK: - Budget alerts

/// Story #9: the unread budget threshold alerts, shown above the budgets themselves so
/// someone who is about to overspend sees it before the numbers.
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

// MARK: - Budget card

private struct BudgetCard: View {
    let budget: APIBudget
    let report: APIBudgetReport?
    let periodTitle: String
    let onEdit: () -> Void

    var body: some View {
        VStack(alignment: .leading, spacing: 18) {
            HStack(alignment: .top, spacing: 12) {
                VStack(alignment: .leading, spacing: 6) {
                    HStack(spacing: 8) {
                        Text(budget.name)
                            .font(.system(size: 18, weight: .bold))
                            .foregroundStyle(Theme.navy)
                        FrequencyPill(frequency: budget.budgetFrequency)
                    }
                    Text(periodTitle)
                        .font(.system(size: 13))
                        .foregroundStyle(Theme.secondaryText)
                }
                Spacer(minLength: 8)
                Button("Edit", action: onEdit)
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundStyle(Theme.purple)
                    .buttonStyle(.plain)
                    .accessibilityIdentifier("budget.edit.\(budget.name)")
            }

            if let report {
                totals(report.totals)
                Divider().overlay(Theme.border)
                VStack(spacing: 16) {
                    ForEach(report.categories, id: \.category) { line in
                        CategoryLimitRow(line: line)
                    }
                }
            } else {
                Text("Limit \(Money.decimal(budget.plannedCents).currency()). Spending for this period couldn't be loaded; pull to refresh.")
                    .font(.system(size: 13))
                    .foregroundStyle(Theme.secondaryText)
            }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .cardStyle()
    }

    private func totals(_ totals: APIBudgetReport.Line) -> some View {
        let over = totals.differenceCents < 0
        return VStack(alignment: .leading, spacing: 10) {
            HStack(alignment: .firstTextBaseline, spacing: 6) {
                Text(Money.decimal(totals.actualAmountCents).currency())
                    .font(.system(size: 28, weight: .bold))
                    .foregroundStyle(Theme.navy)
                Text("/ \(Money.decimal(totals.plannedAmountCents).currency())")
                    .font(.system(size: 17, weight: .medium))
                    .foregroundStyle(Theme.secondaryText)
                Spacer(minLength: 8)
                Text(BudgetText.remaining(totals))
                    .font(.system(size: 14, weight: .semibold))
                    .foregroundStyle(over ? Theme.red : Theme.green)
            }
            .lineLimit(1)
            .minimumScaleFactor(0.7)
            ProgressBar(progress: BudgetText.progress(totals), color: over ? Theme.red : Theme.teal, height: 12)
        }
        .accessibilityElement(children: .combine)
    }
}

private struct FrequencyPill: View {
    let frequency: BudgetFrequency

    var body: some View {
        Text(frequency.title)
            .font(.system(size: 12, weight: .semibold))
            .foregroundStyle(frequency == .weekly ? Theme.teal : Theme.purple)
            .padding(.horizontal, 10)
            .padding(.vertical, 4)
            .background((frequency == .weekly ? Theme.teal : Theme.purple).opacity(0.12), in: Capsule())
    }
}

private struct CategoryLimitRow: View {
    let line: APIBudgetReport.Line

    var body: some View {
        let category = TransactionCategory(serverName: line.category ?? "other")
        let over = line.differenceCents < 0
        HStack(spacing: 14) {
            CategoryIcon(category, size: 36)
            VStack(alignment: .leading, spacing: 6) {
                HStack {
                    Text(category.title)
                        .font(.system(size: 15, weight: .semibold))
                        .foregroundStyle(Theme.navy)
                    Spacer(minLength: 8)
                    Text("\(Money.decimal(line.actualAmountCents).currency()) / \(Money.decimal(line.plannedAmountCents).currency())")
                        .font(.system(size: 13, weight: .medium))
                        .foregroundStyle(over ? Theme.red : Theme.secondaryText)
                }
                ProgressBar(progress: BudgetText.progress(line), color: over ? Theme.red : category.color, height: 8)
            }
        }
        .accessibilityElement(children: .combine)
    }
}

// MARK: - Add / edit

struct BudgetSheet: View {
    @Environment(SessionStore.self) private var session
    @Environment(\.dismiss) private var dismiss

    /// When set, the form edits this budget instead of adding a new one.
    var existing: APIBudget? = nil
    let onSaved: () async -> Void

    @State private var didPrefill = false
    @State private var name = ""
    @State private var frequency: BudgetFrequency = .monthly
    @State private var amounts: [TransactionCategory: String] = [:]
    @State private var errorMessage: String?
    @State private var isSaving = false
    @State private var isConfirmingDelete = false

    var body: some View {
        FormSheet(title: existing == nil ? "Add Budget" : "Edit Budget",
                  isSaving: isSaving, errorMessage: errorMessage) {
            Section {
                TextField("Name (e.g. Fall term)", text: $name)
                Picker("Resets", selection: $frequency) {
                    ForEach(BudgetFrequency.allCases) { Text($0.title).tag($0) }
                }
                .pickerStyle(.segmented)
            } footer: {
                Text(frequency == .weekly
                     ? "Weeks run Monday to Sunday."
                     : "Starts again on the \(BudgetPeriod.ordinal(session.user?.preferences.monthStartDay ?? 1)) of each month. You can change this day in Settings.")
            }

            Section {
                ForEach(TransactionCategory.spending) { category in
                    HStack {
                        Label(category.title, systemImage: category.icon)
                            .foregroundStyle(Theme.navy)
                        Spacer()
                        TextField(category == .other ? "Required" : "No limit", text: binding(for: category))
                            .keyboardType(.decimalPad)
                            .multilineTextAlignment(.trailing)
                            .frame(maxWidth: 140)
                            .accessibilityIdentifier("budget.amount.\(category.rawValue)")
                    }
                }
            } header: {
                Text("Limit per category")
            } footer: {
                Text("Leave a category empty to skip it. Other is required and covers anything not listed.")
            }

            if existing != nil {
                Section {
                    Button("Delete Budget", role: .destructive) { isConfirmingDelete = true }
                        .disabled(isSaving)
                }
            }
        } onSave: {
            await save()
        }
        .onAppear(perform: prefill)
        .confirmationDialog("Delete this budget?", isPresented: $isConfirmingDelete, titleVisibility: .visible) {
            Button("Delete", role: .destructive) { Task { await delete() } }
        } message: {
            Text("Your transactions are kept.")
        }
    }

    private func binding(for category: TransactionCategory) -> Binding<String> {
        Binding(get: { amounts[category] ?? "" }, set: { amounts[category] = $0 })
    }

    private func prefill() {
        guard let existing, !didPrefill else { return }
        didPrefill = true
        name = existing.name
        frequency = existing.budgetFrequency
        amounts = BudgetForm.amounts(for: existing)
    }

    private func save() async {
        let trimmedName = name.trimmingCharacters(in: .whitespacesAndNewlines)
        // Same limits as Validation.cc validateBudget (name measured in UTF-8 bytes).
        guard !trimmedName.isEmpty, trimmedName.utf8.count <= 100 else {
            errorMessage = "Name must be 1 to 100 characters."
            return
        }
        let categories: [APIBudget.Category]
        switch BudgetForm.categories(from: amounts) {
        case .success(let value): categories = value
        case .failure(let error):
            errorMessage = error.localizedDescription
            return
        }
        let request = BudgetRequest(name: trimmedName, frequency: frequency.rawValue, categories: categories)
        await run {
            if let existing {
                try await session.updateBudget(id: existing.id, request)
            } else {
                try await session.createBudget(request)
            }
        }
    }

    private func delete() async {
        guard let existing else { return }
        await run { try await session.deleteBudget(id: existing.id) }
    }

    /// Runs one server call, then refreshes the list and closes, or shows the error.
    private func run(_ action: () async throws -> Void) async {
        errorMessage = nil
        isSaving = true
        defer { isSaving = false }
        do {
            try await action()
            await onSaved()
            dismiss()
        } catch {
            errorMessage = error.localizedDescription
        }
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
