//
//  GroupsView.swift
//  MoneyMate
//
//  Lists the groups the signed-in user belongs to with their balance in each,
//  and creates new ones. All values come from the backend through SessionStore.
//

import SwiftUI

struct GroupsView: View {
    @Environment(SessionStore.self) private var session

    @State private var summaries: [GroupSummary] = []
    @State private var hasLoaded = false
    @State private var errorMessage: String?
    @State private var isCreating = false
    @State private var path: [APIGroup] = []

    var body: some View {
        NavigationStack(path: $path) {
            ScrollView {
                VStack(alignment: .leading, spacing: 24) {
                    PageHeader(title: "Groups", subtitle: "Split expenses and settle up",
                               actionTitle: "New Group") {
                        isCreating = true
                    }

                    if let errorMessage {
                        ErrorLabel(message: errorMessage)
                    }

                    if hasLoaded && summaries.isEmpty && errorMessage == nil {
                        EmptyGroups()
                    }

                    ForEach(summaries) { summary in
                        NavigationLink(value: summary.group) {
                            GroupRow(summary: summary)
                        }
                        .buttonStyle(.plain)
                    }
                }
                .padding(28)
                .frame(maxWidth: 820)
                .frame(maxWidth: .infinity, alignment: .leading)
            }
            .scrollIndicators(.hidden)
            .background(Theme.background)
            .refreshable { await load() }
            .task { await load() }
            .toolbar(.hidden, for: .navigationBar)
            .navigationDestination(for: APIGroup.self) { GroupDetailView(group: $0) }
            // Back from a group: it may have been renamed, settled or left, so reload.
            .onChange(of: path) { if path.isEmpty { Task { await load() } } }
            .sheet(isPresented: $isCreating) {
                NewGroupSheet { await load() }
            }
        }
    }

    private func load() async {
        do {
            summaries = try await session.groupSummaries()
            errorMessage = nil
            hasLoaded = true
        } catch where !error.isCancellation {
            errorMessage = error.localizedDescription
        } catch {}
    }
}

private struct GroupRow: View {
    let summary: GroupSummary

    var body: some View {
        HStack(spacing: 14) {
            CategoryIcon(systemName: "person.2.fill", color: Theme.purple)
            VStack(alignment: .leading, spacing: 2) {
                Text(summary.group.name)
                    .font(.system(size: 16, weight: .semibold))
                    .foregroundStyle(Theme.navy)
                Text(BalanceText.summary(netCents: summary.netCents))
                    .font(.system(size: 13))
                    .foregroundStyle(BalanceText.color(netCents: summary.netCents))
            }
            Spacer()
            Image(systemName: "chevron.right")
                .font(.system(size: 13, weight: .semibold))
                .foregroundStyle(Theme.secondaryText.opacity(0.6))
        }
        .frame(maxWidth: .infinity)
        .contentShape(Rectangle())
        .cardStyle()
    }
}

private struct EmptyGroups: View {
    var body: some View {
        VStack(spacing: 12) {
            CategoryIcon(systemName: "person.2.fill", color: Theme.purple, size: 72)
            Text("No groups yet")
                .font(.system(size: 20, weight: .bold))
                .foregroundStyle(Theme.navy)
            Text("Create a group to start splitting expenses.")
                .font(.system(size: 14))
                .foregroundStyle(Theme.secondaryText)
        }
        .frame(maxWidth: .infinity)
        .padding(.vertical, 40)
    }
}

private struct NewGroupSheet: View {
    @Environment(SessionStore.self) private var session
    @Environment(\.dismiss) private var dismiss

    let onCreated: () async -> Void
    @State private var name = ""
    @State private var errorMessage: String?
    @State private var isSaving = false

    var body: some View {
        FormSheet(title: "New Group", saveTitle: "Create", isSaving: isSaving, errorMessage: errorMessage) {
            Section("Group name") {
                TextField("Group name", text: $name)
            }
        } onSave: {
            await save()
        }
    }

    private func save() async {
        let trimmed = name.trimmingCharacters(in: .whitespacesAndNewlines)
        // Same limit as Validation.cc validateName (measured in UTF-8 bytes).
        guard !trimmed.isEmpty, trimmed.utf8.count <= 100 else {
            errorMessage = "Name must be 1 to 100 characters."
            return
        }
        isSaving = true
        defer { isSaving = false }
        do {
            _ = try await session.createGroup(name: trimmed)
            await onCreated()
            dismiss()
        } catch {
            errorMessage = error.localizedDescription
        }
    }
}

// MARK: - Shared with GroupDetailView

/// How a net balance reads, from the point of view of the person it belongs to.
enum BalanceText {
    static func summary(netCents: Int64) -> String {
        if netCents > 0 { return "You get back \(Money.decimal(netCents).currency())" }
        if netCents < 0 { return "You owe \(Money.decimal(-netCents).currency())" }
        return "Settled up"
    }

    static func color(netCents: Int64) -> Color {
        netCents > 0 ? Theme.green : netCents < 0 ? Theme.red : Theme.secondaryText
    }
}

struct ErrorLabel: View {
    let message: String

    var body: some View {
        Label(message, systemImage: "exclamationmark.circle.fill")
            .font(.system(size: 14))
            .foregroundStyle(Theme.red)
    }
}

/// Modal form with Cancel/Save, the shape shared by every group sheet.
struct FormSheet<Content: View>: View {
    @Environment(\.dismiss) private var dismiss

    let title: String
    var saveTitle = "Save"
    let isSaving: Bool
    let errorMessage: String?
    @ViewBuilder let content: Content
    let onSave: () async -> Void

    var body: some View {
        NavigationStack {
            Form {
                content
                if let errorMessage {
                    Section {
                        Text(errorMessage).foregroundStyle(Theme.red)
                    }
                }
            }
            .navigationTitle(title)
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button("Cancel") { dismiss() }
                }
                ToolbarItem(placement: .confirmationAction) {
                    if isSaving {
                        ProgressView()
                    } else {
                        Button(saveTitle) { Task { await onSave() } }
                    }
                }
            }
        }
        .interactiveDismissDisabled(isSaving)
    }
}

#Preview {
    GroupsView()
        .environment(SessionStore(previewUser: .preview))
}
