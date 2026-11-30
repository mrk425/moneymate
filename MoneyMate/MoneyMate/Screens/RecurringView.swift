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

                    // The backend posts each occurrence itself (RecurringExpenseService), so
                    // there is nothing for the user to record by hand.
                    Text("Each bill is added to your transactions automatically on its due date.")
                        .font(.system(size: 12))
                        .foregroundStyle(Theme.secondaryText)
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
            expenses = try await session.recurringExpenses()
            errorMessage = nil
            hasLoaded = true
        } catch where !error.isCancellation {
            errorMessage = error.localizedDescription
        } catch {}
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
