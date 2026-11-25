//
//  SavingsGoalDetailView.swift
//  MoneyMate
//
//  Story #13: progress toward one savings goal, and the contributions behind it.
//  Loaded from /api/v1/savings-goals/{id}/contributions; see
//  backend/docs/goal-contributions-api.md.
//

import SwiftUI

struct SavingsGoalDetailView: View {
    @Environment(SessionStore.self) private var session
    @Environment(\.dismiss) private var dismiss

    /// The goal as last seen. Replaced by the server's copy after every change, since it
    /// recalculates progress on each response.
    @State var goal: APISavingsGoal

    @State private var contributions: [APIGoalContribution]?
    @State private var errorMessage: String?
    @State private var isAdding = false
    @State private var isWorking = false

    var body: some View {
        NavigationStack {
            List {
                progress

                Section {
                    Button("Add Contribution") { isAdding = true }
                        .disabled(isWorking)
                } footer: {
                    Text("Contributions are savings, not spending, so they don't affect your "
                         + "budgets, dashboard or reports.")
                }

                history
            }
            .navigationTitle(goal.name)
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .confirmationAction) {
                    if isWorking { ProgressView() } else { Button("Done") { dismiss() } }
                }
            }
            .task { await load() }
            .refreshable { await load() }
            .sheet(isPresented: $isAdding) {
                AddContributionSheet(goal: goal) { result in
                    // The server returns the goal's new progress with the contribution.
                    goal = result.goal
                    await load()
                }
            }
        }
    }

    @ViewBuilder
    private var progress: some View {
        Section {
            VStack(alignment: .leading, spacing: 10) {
                HStack(alignment: .firstTextBaseline) {
                    Text(Money.decimal(goal.savedCents).currency())
                        .font(.system(size: 28, weight: .bold))
                        .foregroundStyle(Theme.navy)
                    Text("of \(Money.decimal(goal.targetAmountCents).currency())")
                        .font(.system(size: 14))
                        .foregroundStyle(Theme.secondaryText)
                    Spacer(minLength: 8)
                    Text("\(goal.percentComplete)%")
                        .font(.system(size: 17, weight: .semibold))
                        .foregroundStyle(goal.isComplete ? Theme.green : Theme.purple)
                }
                ProgressBar(progress: Double(goal.percentComplete) / 100,
                            color: goal.isComplete ? Theme.green : Theme.purple)
            }
            .padding(.vertical, 4)

            if goal.isComplete {
                Label("Goal reached", systemImage: "checkmark.seal.fill")
                    .foregroundStyle(Theme.green)
            } else {
                LabeledContent("Still to save",
                               value: Money.decimal(goal.remainingCents).currency())
                LabeledContent("Per week to finish on time",
                               value: Money.decimal(goal.weeklyNeededCents).currency())
                LabeledContent("Days left", value: "\(goal.daysLeft)")
            }
        } footer: {
            Text("Target \(goal.targetDate).")
        }
    }

    @ViewBuilder
    private var history: some View {
        Section("Contributions") {
            if let errorMessage {
                Text(errorMessage).foregroundStyle(Theme.red)
            } else if let contributions {
                if contributions.isEmpty {
                    Text("Nothing saved yet.").foregroundStyle(Theme.secondaryText)
                }
                ForEach(contributions) { contribution in
                    VStack(alignment: .leading, spacing: 2) {
                        LabeledContent(contribution.date,
                                       value: Money.decimal(contribution.amountCents).currency())
                        if let note = contribution.note, !note.isEmpty {
                            Text(note)
                                .font(.system(size: 13))
                                .foregroundStyle(Theme.secondaryText)
                        }
                    }
                    .swipeActions {
                        Button("Delete", role: .destructive) {
                            Task { await delete(contribution) }
                        }
                    }
                }
            } else {
                ProgressView()
            }
        }
    }

    private func load() async {
        do {
            contributions = try await session.goalContributions(goalId: goal.id)
            // Progress changes with every contribution, so re-read the goal alongside them.
            if let fresh = try await session.savingsGoals().first(where: { $0.id == goal.id }) {
                goal = fresh
            }
            errorMessage = nil
        } catch where !error.isCancellation {
            errorMessage = error.localizedDescription
        } catch {}
    }

    private func delete(_ contribution: APIGoalContribution) async {
        isWorking = true
        defer { isWorking = false }
        do {
            try await session.deleteGoalContribution(goalId: goal.id, contributionId: contribution.id)
            await load()
        } catch where !error.isCancellation {
            errorMessage = error.localizedDescription
        } catch {}
    }
}

// MARK: - Add contribution

private struct AddContributionSheet: View {
    @Environment(SessionStore.self) private var session
    @Environment(\.dismiss) private var dismiss

    let goal: APISavingsGoal
    let onAdded: (APIGoalContributionResult) async -> Void

    @State private var amount = ""
    @State private var date = Date.now
    @State private var note = ""
    @State private var errorMessage: String?
    @State private var isSaving = false

    var body: some View {
        FormSheet(title: "Add Contribution", isSaving: isSaving, errorMessage: errorMessage) {
            Section {
                TextField("Amount", text: $amount)
                    .keyboardType(.decimalPad)
                // The server refuses a future date, so the picker cannot offer one.
                DatePicker("Date", selection: $date, in: ...Date.now, displayedComponents: .date)
                TextField("Note (optional)", text: $note)
            } footer: {
                Text("Up to 200 characters. Delete a contribution to undo a mistake.")
            }
        } onSave: {
            await save()
        }
    }

    private func save() async {
        guard let amountCents = Money.cents(from: amount), amountCents > 0 else {
            errorMessage = "Enter a valid amount, like 25.00."
            return
        }
        let trimmed = note.trimmingCharacters(in: .whitespacesAndNewlines)
        guard trimmed.count <= 200 else {
            errorMessage = "The note must be 200 characters or fewer."
            return
        }
        isSaving = true
        defer { isSaving = false }
        do {
            let result = try await session.addGoalContribution(
                goalId: goal.id,
                GoalContributionRequest(amountCents: amountCents,
                                        date: CalendarDay.text(from: date),
                                        note: trimmed.isEmpty ? nil : trimmed))
            await onAdded(result)
            dismiss()
        } catch {
            errorMessage = error.localizedDescription
        }
    }
}

#Preview {
    SavingsGoalDetailView(goal: APISavingsGoal(
        id: 1, name: "New laptop", targetAmountCents: 150000, targetDate: "2027-04-30",
        createdAt: "2026-11-24T18:05:00Z", savedCents: 120000, remainingCents: 30000,
        percentComplete: 80, isComplete: false, contributionCount: 4, daysLeft: 157,
        weeklyNeededCents: 1305))
        .environment(SessionStore(previewUser: .preview))
}
