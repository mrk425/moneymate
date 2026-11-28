//
//  GoalsView.swift
//  MoneyMate
//
//  Savings goals screen (story #12): what the user is saving toward, with a target amount and
//  date, loaded from /api/v1/savings-goals soonest first. Progress, days left and the weekly
//  amount needed are calculated by the backend. Tap Add Goal or a card to change them.
//

import SwiftUI

struct GoalsView: View {
    private enum Sheet: Identifiable {
        case add
        case edit(APISavingsGoal)

        var id: String {
            switch self {
            case .add: "add"
            case .edit(let goal): "edit-\(goal.id)"
            }
        }
    }

    @Environment(SessionStore.self) private var session

    @State private var goals: [APISavingsGoal] = []
    @State private var hasLoaded = false
    @State private var errorMessage: String?
    @State private var sheet: Sheet?

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 24) {
                PageHeader(
                    title: "Goals",
                    subtitle: "Save toward a laptop, a trip or an emergency fund",
                    actionTitle: "Add Goal"
                ) {
                    sheet = .add
                }

                if let errorMessage {
                    Text(errorMessage)
                        .font(.system(size: 14))
                        .foregroundStyle(Theme.red)
                } else if !hasLoaded {
                    ProgressView().frame(maxWidth: .infinity)
                } else if goals.isEmpty {
                    Text("No savings goals yet. Tap Add Goal to pick a target amount and a date to reach it by.")
                        .font(.system(size: 14))
                        .foregroundStyle(Theme.secondaryText)
                }

                ForEach(goals) { goal in
                    Button {
                        sheet = .edit(goal)
                    } label: {
                        GoalCard(goal: goal)
                    }
                    .buttonStyle(.plain)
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
                GoalSheet { await load() }
            case .edit(let goal):
                GoalSheet(existing: goal) { await load() }
            }
        }
    }

    private func load() async {
        do {
            goals = try await session.savingsGoals()
            errorMessage = nil
            hasLoaded = true
        } catch where !error.isCancellation {
            errorMessage = error.localizedDescription
        } catch {}
    }
}

private struct GoalCard: View {
    let goal: APISavingsGoal

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            HStack(spacing: 14) {
                CategoryIcon(systemName: goal.isComplete ? "checkmark.seal.fill" : "target",
                             color: goal.isComplete ? Theme.green : Theme.purple)
                VStack(alignment: .leading, spacing: 2) {
                    Text(goal.name)
                        .font(.system(size: 17, weight: .bold))
                        .foregroundStyle(Theme.navy)
                    Text(SavingsGoalText.deadline(goal))
                        .font(.system(size: 13))
                        .foregroundStyle(Theme.secondaryText)
                }
                Spacer(minLength: 8)
                Image(systemName: "chevron.right")
                    .font(.system(size: 13, weight: .semibold))
                    .foregroundStyle(Theme.secondaryText.opacity(0.6))
            }

            HStack(alignment: .firstTextBaseline, spacing: 6) {
                Text(Money.decimal(goal.savedCents).currency())
                    .font(.system(size: 24, weight: .bold))
                    .foregroundStyle(Theme.navy)
                Text("of \(Money.decimal(goal.targetAmountCents).currency())")
                    .font(.system(size: 15, weight: .medium))
                    .foregroundStyle(Theme.secondaryText)
                Spacer(minLength: 8)
                Text("\(goal.percentComplete)%")
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundStyle(Theme.navy)
            }
            .lineLimit(1)
            .minimumScaleFactor(0.7)

            ProgressBar(progress: SavingsGoalText.progress(goal), color: goal.isComplete ? Theme.green : Theme.purple,
                        height: 12)

            Text(SavingsGoalText.pace(goal))
                .font(.system(size: 13, weight: .semibold))
                .foregroundStyle(goal.isComplete ? Theme.green : Theme.secondaryText)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .contentShape(Rectangle())
        .cardStyle()
        .accessibilityElement(children: .combine)
    }
}

struct GoalSheet: View {
    @Environment(SessionStore.self) private var session
    @Environment(\.dismiss) private var dismiss

    /// When set, the form edits this goal instead of adding a new one.
    var existing: APISavingsGoal? = nil
    let onSaved: () async -> Void

    @State private var didPrefill = false
    @State private var name = ""
    @State private var amount = ""
    @State private var targetDate = Calendar.current.date(byAdding: .month, value: 3, to: .now) ?? .now
    @State private var errorMessage: String?
    @State private var isSaving = false
    @State private var isConfirmingDelete = false

    var body: some View {
        FormSheet(title: existing == nil ? "Add Goal" : "Edit Goal",
                  isSaving: isSaving, errorMessage: errorMessage) {
            Section {
                TextField("What are you saving for?", text: $name)
                TextField("Target amount", text: $amount)
                    .keyboardType(.decimalPad)
                if existing == nil {
                    // The backend refuses a new goal dated in the past.
                    DatePicker("Reach it by", selection: $targetDate,
                               in: Calendar.current.startOfDay(for: .now)..., displayedComponents: .date)
                } else {
                    DatePicker("Reach it by", selection: $targetDate, displayedComponents: .date)
                }
            }

            if let existing {
                Section("Progress") {
                    LabeledContent("Saved", value: Money.decimal(existing.savedCents).currency())
                    LabeledContent("Still to save", value: Money.decimal(existing.remainingCents).currency())
                }
                Section {
                    Button("Delete Goal", role: .destructive) { isConfirmingDelete = true }
                        .disabled(isSaving)
                }
            }
        } onSave: {
            await save()
        }
        .onAppear(perform: prefill)
        .confirmationDialog("Delete this goal?", isPresented: $isConfirmingDelete, titleVisibility: .visible) {
            Button("Delete", role: .destructive) { Task { await delete() } }
        } message: {
            Text("Money saved toward it is removed from the goal too.")
        }
    }

    private func prefill() {
        guard let existing, !didPrefill else { return }
        didPrefill = true
        name = existing.name
        amount = Money.text(existing.targetAmountCents)
        targetDate = CalendarDay.date(from: existing.targetDate) ?? .now
    }

    private func save() async {
        let trimmedName = name.trimmingCharacters(in: .whitespacesAndNewlines)
        // Same limits as the backend's goal validation (name measured in UTF-8 bytes).
        guard !trimmedName.isEmpty, trimmedName.utf8.count <= 100 else {
            errorMessage = "Name must be 1 to 100 characters."
            return
        }
        guard let amountCents = Money.cents(from: amount) else {
            errorMessage = "Enter a valid amount, like 1500 or 250.50."
            return
        }
        let request = SavingsGoalRequest(name: trimmedName, targetAmountCents: amountCents,
                                         targetDate: CalendarDay.text(from: targetDate))
        await run {
            if let existing {
                try await session.updateSavingsGoal(id: existing.id, request)
            } else {
                try await session.createSavingsGoal(request)
            }
        }
    }

    private func delete() async {
        guard let existing else { return }
        await run { try await session.deleteSavingsGoal(id: existing.id) }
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
    GoalsView()
        .background(Theme.background)
        .environment(SessionStore(previewUser: .preview))
}
