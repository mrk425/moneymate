//
//  ManageCategoriesSheet.swift
//  MoneyMate
//
//  Manage categories: add, rename, restyle and delete the user's own spending categories
//  (/api/v1/categories, backend/docs/categories-api.md). They appear next to the built-in
//  ones when adding a transaction, a recurring bill or a budget. Group expenses keep the
//  built-in list, since the other members don't have these categories.
//

import SwiftUI

struct ManageCategoriesSheet: View {
    private enum Editor: Identifiable {
        case add
        case edit(APICategory)

        var id: String {
            switch self {
            case .add: "add"
            case .edit(let category): "edit-\(category.id)"
            }
        }
    }

    @Environment(SessionStore.self) private var session
    @Environment(\.dismiss) private var dismiss

    @State private var editor: Editor?
    @State private var errorMessage: String?
    @State private var pendingDelete: APICategory?

    private var catalog: CategoryCatalog { CategoryCatalog.shared }
    private var builtIn: [TransactionCategory] { TransactionCategory.builtIn }

    var body: some View {
        NavigationStack {
            List {
                Section {
                    ForEach(catalog.categories) { category in
                        Button {
                            editor = .edit(category)
                        } label: {
                            HStack(spacing: 14) {
                                CategoryIcon(TransactionCategory(rawValue: category.key), size: 36)
                                Text(category.name)
                                    .font(.system(size: 16, weight: .semibold))
                                    .foregroundStyle(Theme.navy)
                                Spacer()
                                Image(systemName: "chevron.right")
                                    .font(.system(size: 13, weight: .semibold))
                                    .foregroundStyle(Theme.secondaryText.opacity(0.6))
                            }
                            .contentShape(Rectangle())
                        }
                        .buttonStyle(.plain)
                        .swipeActions {
                            Button("Delete", role: .destructive) { pendingDelete = category }
                        }
                    }
                    Button {
                        editor = .add
                    } label: {
                        Label("Add category", systemImage: "plus.circle.fill")
                            .font(.system(size: 16, weight: .semibold))
                            .foregroundStyle(Theme.purple)
                    }
                    .disabled(catalog.categories.count >= Self.maxCategories)
                } header: {
                    Text("Your categories")
                } footer: {
                    if catalog.categories.isEmpty {
                        Text("Add your own categories, like Coffee or Pets, to sort spending your way.")
                    } else {
                        Text("Tap one to rename it. Deleting one moves its transactions, recurring bills and budget amounts to Other.")
                    }
                }

                if let errorMessage {
                    Section {
                        Text(errorMessage).foregroundStyle(Theme.red)
                    }
                }

                Section {
                    ForEach(builtIn) { category in
                        HStack(spacing: 14) {
                            CategoryIcon(category, size: 36)
                            Text(category.title)
                                .font(.system(size: 16))
                                .foregroundStyle(Theme.navy)
                        }
                    }
                } header: {
                    Text("Built-in")
                } footer: {
                    Text("Built-in categories can't be changed. Group expenses always use these.")
                }
            }
            .navigationTitle("Manage Categories")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .confirmationAction) {
                    Button("Done") { dismiss() }
                }
            }
            .refreshable { await reload() }
            .task { await reload() }
            .sheet(item: $editor) { editor in
                switch editor {
                case .add: CategoryEditorSheet()
                case .edit(let category): CategoryEditorSheet(existing: category)
                }
            }
            .confirmationDialog("Delete \(pendingDelete?.name ?? "category")?",
                                isPresented: Binding(get: { pendingDelete != nil },
                                                     set: { if !$0 { pendingDelete = nil } }),
                                titleVisibility: .visible) {
                Button("Delete", role: .destructive) {
                    if let category = pendingDelete { Task { await delete(category) } }
                }
            } message: {
                Text("Its transactions, recurring bills and budget amounts move to Other.")
            }
        }
    }

    static let maxCategories = 50

    private func reload() async {
        do {
            try await session.refreshCategories()
            errorMessage = nil
        } catch where !error.isCancellation {
            errorMessage = error.localizedDescription
        } catch {}
    }

    private func delete(_ category: APICategory) async {
        do {
            try await session.deleteCategory(id: category.id)
            errorMessage = nil
        } catch {
            errorMessage = error.localizedDescription
        }
    }
}

/// Add or edit one category: its name, colour and icon.
struct CategoryEditorSheet: View {
    var existing: APICategory? = nil

    @Environment(SessionStore.self) private var session
    @Environment(\.dismiss) private var dismiss

    @State private var name = ""
    @State private var icon = CategoryPalette.icons[0]
    @State private var color = "purple"
    @State private var didPrefill = false
    @State private var isSaving = false
    @State private var errorMessage: String?

    private let columns = [GridItem(.adaptive(minimum: 44), spacing: 12)]

    var body: some View {
        FormSheet(title: existing == nil ? "New Category" : "Edit Category",
                  isSaving: isSaving, errorMessage: errorMessage) {
            Section {
                HStack(spacing: 14) {
                    CategoryIcon(systemName: icon, color: CategoryPalette.color(named: color), size: 44)
                    TextField("Name (e.g. Coffee)", text: $name)
                        .textInputAutocapitalization(.words)
                }
            } footer: {
                Text("Up to 30 characters.")
            }

            Section("Colour") {
                LazyVGrid(columns: columns, spacing: 12) {
                    ForEach(CategoryPalette.colors, id: \.self) { option in
                        Button {
                            color = option
                        } label: {
                            Circle()
                                .fill(CategoryPalette.color(named: option))
                                .frame(width: 32, height: 32)
                                .overlay {
                                    if option == color {
                                        Image(systemName: "checkmark")
                                            .font(.system(size: 13, weight: .bold))
                                            .foregroundStyle(.white)
                                    }
                                }
                                .frame(width: 44, height: 44)
                        }
                        .buttonStyle(.plain)
                        .accessibilityLabel(option.capitalized)
                        .accessibilityAddTraits(option == color ? .isSelected : [])
                    }
                }
                .padding(.vertical, 4)
            }

            Section("Icon") {
                LazyVGrid(columns: columns, spacing: 12) {
                    ForEach(CategoryPalette.icons, id: \.self) { option in
                        Button {
                            icon = option
                        } label: {
                            Image(systemName: option)
                                .font(.system(size: 18, weight: .semibold))
                                .foregroundStyle(option == icon ? .white : Theme.navy)
                                .frame(width: 44, height: 44)
                                .background(option == icon ? CategoryPalette.color(named: color) : Theme.background,
                                            in: RoundedRectangle(cornerRadius: 10, style: .continuous))
                        }
                        .buttonStyle(.plain)
                        .accessibilityLabel(option)
                        .accessibilityAddTraits(option == icon ? .isSelected : [])
                    }
                }
                .padding(.vertical, 4)
            }
        } onSave: {
            await save()
        }
        .onAppear(perform: prefill)
    }

    private func prefill() {
        guard !didPrefill else { return }
        didPrefill = true
        guard let existing else { return }
        name = existing.name
        icon = existing.icon
        color = existing.color
    }

    private func save() async {
        let trimmed = name.trimmingCharacters(in: .whitespacesAndNewlines)
        if let problem = CategoryForm.problem(name: trimmed, except: existing?.id) {
            errorMessage = problem
            return
        }
        isSaving = true
        defer { isSaving = false }
        let request = CategoryRequest(name: trimmed, icon: icon, color: color)
        do {
            if let existing {
                try await session.updateCategory(id: existing.id, request)
            } else {
                try await session.createCategory(request)
            }
            dismiss()
        } catch {
            errorMessage = error.localizedDescription
        }
    }
}

/// The checks the backend makes, run first so the user gets an answer without a round trip.
enum CategoryForm {
    static func problem(name: String, except id: Int64? = nil,
                        catalog: CategoryCatalog = .shared) -> String? {
        if name.isEmpty { return "Enter a name." }
        if name.count > 30 { return "Use 30 characters or fewer." }
        if catalog.isTaken(name, except: id) { return "You already have a category called \(name)." }
        return nil
    }
}

#Preview {
    ManageCategoriesSheet()
        .environment(SessionStore(previewUser: .preview))
}
