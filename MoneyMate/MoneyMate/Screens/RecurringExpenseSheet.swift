//
//  RecurringExpenseSheet.swift
//  MoneyMate
//
//  Form for registering or editing a recurring expense. Editing also offers Delete.
//

import SwiftUI

struct RecurringExpenseSheet: View {
    @Environment(SessionStore.self) private var session
    @Environment(\.dismiss) private var dismiss

    /// When set, the form edits this recurring expense instead of adding a new one.
    var existing: APIRecurringExpense? = nil
    let onSaved: () async -> Void

    @State private var didPrefill = false
    @State private var title = ""
    @State private var amount = ""
    @State private var category: TransactionCategory = .housing
    @State private var frequency: RecurrenceFrequency = .monthly
    @State private var startDate = Date.now
    @State private var errorMessage: String?
    @State private var isSaving = false
    @State private var isConfirmingDelete = false

    var body: some View {
        FormSheet(title: existing == nil ? "Add Recurring Expense" : "Edit Recurring Expense",
                  isSaving: isSaving, errorMessage: errorMessage) {
            Section {
                TextField("Title (e.g. Rent)", text: $title)
                TextField("Amount", text: $amount)
                    .keyboardType(.decimalPad)
                Picker("Category", selection: $category) {
                    ForEach(TransactionCategory.spending) { Text($0.title).tag($0) }
                }
            }

            Section {
                Picker("Repeats", selection: $frequency) {
                    ForEach(RecurrenceFrequency.allCases) { Text($0.title).tag($0) }
                }
                DatePicker("First due", selection: $startDate, displayedComponents: .date)
            } footer: {
                Text("Due on this date, then every period after it.")
            }

            if existing != nil {
                Section {
                    Button("Delete Recurring Expense", role: .destructive) { isConfirmingDelete = true }
                        .disabled(isSaving)
                }
            }
        } onSave: {
            await save()
        }
        .onAppear(perform: prefill)
        .confirmationDialog("Delete this recurring expense?", isPresented: $isConfirmingDelete,
                            titleVisibility: .visible) {
            Button("Delete", role: .destructive) { Task { await delete() } }
        } message: {
            Text("Transactions you already recorded are not affected.")
        }
    }

    private func prefill() {
        guard let existing, !didPrefill else { return }
        didPrefill = true
        title = existing.title
        amount = Money.text(existing.amountCents)
        category = TransactionCategory(serverName: existing.category)
        frequency = RecurrenceFrequency(serverName: existing.frequency)
        startDate = CalendarDay.date(from: existing.startDate) ?? .now
    }

    private func save() async {
        let trimmedTitle = title.trimmingCharacters(in: .whitespacesAndNewlines)
        // Same limits as Validation.cc validateRecurringExpense (title measured in UTF-8 bytes).
        guard !trimmedTitle.isEmpty, trimmedTitle.utf8.count <= 100 else {
            errorMessage = "Title must be 1 to 100 characters."
            return
        }
        guard let amountCents = Money.cents(from: amount) else {
            errorMessage = "Enter a valid amount, like 12.50."
            return
        }
        let request = RecurringExpenseRequest(title: trimmedTitle, category: category.rawValue,
                                              amountCents: amountCents, frequency: frequency.rawValue,
                                              startDate: CalendarDay.text(from: startDate))
        await run {
            if let existing {
                try await session.updateRecurringExpense(id: existing.id, request)
            } else {
                try await session.createRecurringExpense(request)
            }
        }
    }

    private func delete() async {
        guard let existing else { return }
        await run { try await session.deleteRecurringExpense(id: existing.id) }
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
    RecurringExpenseSheet { }
        .environment(SessionStore(previewUser: .preview))
}
