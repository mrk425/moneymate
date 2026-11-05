//
//  PersonalExpenseSheet.swift
//  MoneyMate
//
//  Form for adding or editing one of the user's own income or expense entries.
//  Editing also offers Delete.
//

import SwiftUI

struct PersonalExpenseSheet: View {
    @Environment(SessionStore.self) private var session
    @Environment(\.dismiss) private var dismiss

    /// When set, the form edits this expense instead of adding a new one.
    var existing: APIPersonalExpense? = nil
    let onSaved: () async -> Void

    @State private var didPrefill = false
    @State private var type: EntryType = .expense
    @State private var title = ""
    @State private var category: TransactionCategory = .other
    @State private var amount = ""
    @State private var date = Date.now
    @State private var errorMessage: String?
    @State private var isSaving = false
    @State private var isConfirmingDelete = false

    var body: some View {
        FormSheet(title: existing == nil ? "Add Entry" : "Edit Entry",
                  isSaving: isSaving, errorMessage: errorMessage) {
            Section {
                Picker("Type", selection: $type) {
                    ForEach(EntryType.allCases) { Text($0.title).tag($0) }
                }
                .pickerStyle(.segmented)
                TextField("Title", text: $title)
                TextField("Amount", text: $amount)
                    .keyboardType(.decimalPad)
                Picker("Category", selection: $category) {
                    ForEach(type.categories) { Text($0.title).tag($0) }
                }
                DatePicker("Date", selection: $date, displayedComponents: .date)
            }

            if existing != nil {
                Section {
                    Button("Delete Entry", role: .destructive) { isConfirmingDelete = true }
                        .disabled(isSaving)
                }
            }
        } onSave: {
            await save()
        }
        .onAppear(perform: prefill)
        .onChange(of: type) { _, newType in
            if !newType.categories.contains(category) { category = newType == .income ? .income : .other }
        }
        .confirmationDialog("Delete this entry?", isPresented: $isConfirmingDelete, titleVisibility: .visible) {
            Button("Delete", role: .destructive) { Task { await delete() } }
        } message: {
            Text("This can't be undone.")
        }
    }

    private func prefill() {
        guard let existing, !didPrefill else { return }
        didPrefill = true
        type = EntryType(rawValue: existing.type) ?? .expense
        title = existing.title
        category = TransactionCategory(serverName: existing.category)
        amount = Money.text(existing.amountCents)
        date = CalendarDay.date(from: existing.date) ?? .now
    }

    private func save() async {
        let trimmedTitle = title.trimmingCharacters(in: .whitespacesAndNewlines)
        // Same limits as Validation.cc validatePersonalExpense (title measured in UTF-8 bytes).
        guard !trimmedTitle.isEmpty, trimmedTitle.utf8.count <= 100 else {
            errorMessage = "Title must be 1 to 100 characters."
            return
        }
        guard let amountCents = Money.cents(from: amount) else {
            errorMessage = "Enter a valid amount, like 12.50."
            return
        }
        let request = PersonalExpenseRequest(title: trimmedTitle, category: category.rawValue,
                                             amountCents: amountCents, date: CalendarDay.text(from: date),
                                             type: type.rawValue)
        await run {
            if let existing {
                try await session.updatePersonalExpense(id: existing.id, request)
            } else {
                try await session.createPersonalExpense(request)
            }
        }
    }

    private func delete() async {
        guard let existing else { return }
        await run { try await session.deletePersonalExpense(id: existing.id) }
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
