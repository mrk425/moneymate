//
//  RecurringView.swift
//  MoneyMate
//
//  Recurring screen: the bills the user pays on a schedule (rent, phone, subscriptions),
//  loaded from /api/v1/recurring-expenses, soonest due first. Tap Add or a row to change them.
//

import SwiftUI

struct RecurringView: View {
    private enum Sheet: Identifiable {
        case add
        case edit(APIRecurringExpense)

        var id: String {
            switch self {
            case .add: "add"
            case .edit(let expense): "edit-\(expense.id)"
            }
        }
    }

    @Environment(SessionStore.self) private var session

    @State private var expenses: [APIRecurringExpense] = []
    @State private var hasLoaded = false
    @State private var errorMessage: String?
    @State private var sheet: Sheet?
    /// Story #11: this month's entries, used to tell which due bills are already recorded.
    @State private var entries: [APIPersonalExpense] = []
    @State private var recording: Set<Int64> = []

    /// Bills whose due date has arrived and that have not been recorded yet.
    private var due: [APIRecurringExpense] {
        expenses.filter {
            RecurringSchedule.isDue($0) && !RecurringSchedule.isAlreadyRecorded($0, in: entries)
        }
    }

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 24) {
                PageHeader(
                    title: "Recurring",
                    subtitle: "Rent, bills and subscriptions you pay on a schedule",
                    actionTitle: "Add"
                ) {
                    sheet = .add
                }

                if let errorMessage {
                    Text(errorMessage)
                        .font(.system(size: 14))
                        .foregroundStyle(Theme.red)
                } else if !hasLoaded {
                    ProgressView().frame(maxWidth: .infinity)
                } else if expenses.isEmpty {
                    Text("No recurring expenses yet. Tap Add to register rent, a phone bill or a subscription.")
                        .font(.system(size: 14))
                        .foregroundStyle(Theme.secondaryText)
                }

                if !due.isEmpty {
                    DueNowCard(due: due, recording: recording) { expense in
                        Task { await record(expense) }
                    }
                }

                if !expenses.isEmpty {
                    VStack(spacing: 0) {
                        ForEach(expenses) { expense in
                            Button {
                                sheet = .edit(expense)
                            } label: {
                                RecurringRow(expense: expense)
                            }
                            .buttonStyle(.plain)
                            if expense.id != expenses.last?.id {
                                Divider().overlay(Theme.border)
                            }
                        }
                    }
                    .cardStyle()
                }
            }
            .padding(28)
        }
        .scrollIndicators(.hidden)
        .refreshable { await load() }
        .task { await load() }
        .sheet(item: $sheet) { sheet in
            switch sheet {
            case .add:
                RecurringExpenseSheet { await load() }
            case .edit(let expense):
                RecurringExpenseSheet(existing: expense) { await load() }
            }
        }
    }

    private func load() async {
        do {
            async let recurring = session.recurringExpenses()
            async let personal = session.personalExpenses()
            expenses = try await recurring
            entries = try await personal
            errorMessage = nil
            hasLoaded = true
        } catch where !error.isCancellation {
            errorMessage = error.localizedDescription
        } catch {}
    }

    /// Records a due bill as a personal expense dated on its due date, then reloads so it
    /// moves out of the due list.
    private func record(_ expense: APIRecurringExpense) async {
        recording.insert(expense.id)
        defer { recording.remove(expense.id) }
        do {
            try await session.createPersonalExpense(RecurringSchedule.entry(for: expense))
            await load()
        } catch where !error.isCancellation {
            errorMessage = error.localizedDescription
        } catch {}
    }
}

// MARK: - Due now

/// Story #11. The backend works out when a bill is next due but never posts it, so the app
/// shows what has come due and records it in one tap.
private struct DueNowCard: View {
    let due: [APIRecurringExpense]
    let recording: Set<Int64>
    let onRecord: (APIRecurringExpense) -> Void

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text(due.count == 1 ? "1 bill due" : "\(due.count) bills due")
                .font(.system(size: 17, weight: .semibold))
                .foregroundStyle(Theme.navy)

            ForEach(due) { expense in
                HStack(spacing: 14) {
                    CategoryIcon(TransactionCategory(serverName: expense.category), size: 40)
                    VStack(alignment: .leading, spacing: 2) {
                        Text(expense.title)
                            .font(.system(size: 15, weight: .semibold))
                            .foregroundStyle(Theme.navy)
                        Text(RecurringSchedule.detail(expense))
                            .font(.system(size: 12))
                            .foregroundStyle(Theme.secondaryText)
                    }
                    Spacer(minLength: 8)
                    Text(Money.decimal(expense.amountCents).currency())
                        .font(.system(size: 15, weight: .semibold))
                        .foregroundStyle(Theme.navy)
                        .fixedSize()
                    if recording.contains(expense.id) {
                        ProgressView()
                    } else {
                        Button("Record") { onRecord(expense) }
                            .font(.system(size: 14, weight: .semibold))
                            .foregroundStyle(Theme.purple)
                            .buttonStyle(.plain)
                            .accessibilityIdentifier("recurring.record.\(expense.id)")
                    }
                }
                if expense.id != due.last?.id {
                    Divider().overlay(Theme.border)
                }
            }

            Text("Recording adds it to your transactions on its due date.")
                .font(.system(size: 12))
                .foregroundStyle(Theme.secondaryText)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .cardStyle()
    }
}

private struct RecurringRow: View {
    let expense: APIRecurringExpense

    var body: some View {
        HStack(spacing: 14) {
            CategoryIcon(TransactionCategory(serverName: expense.category))

            VStack(alignment: .leading, spacing: 2) {
                Text(expense.title)
                    .font(.system(size: 16, weight: .semibold))
                    .foregroundStyle(Theme.navy)
                Text(RecurringSchedule.detail(expense))
                    .font(.system(size: 13))
                    .foregroundStyle(Theme.secondaryText)
            }

            Spacer(minLength: 8)

            Text(Money.decimal(expense.amountCents).currency())
                .font(.system(size: 16, weight: .semibold))
                .foregroundStyle(Theme.navy)
                .fixedSize()

            Image(systemName: "chevron.right")
                .font(.system(size: 13, weight: .semibold))
                .foregroundStyle(Theme.secondaryText.opacity(0.6))
        }
        .padding(.vertical, 12)
        .contentShape(Rectangle())
    }
}

#Preview {
    RecurringView()
        .background(Theme.background)
        .environment(SessionStore(previewUser: .preview))
}
