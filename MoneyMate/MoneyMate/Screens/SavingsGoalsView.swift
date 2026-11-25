//
//  SavingsGoalsView.swift
//  MoneyMate
//
//  Savings screen: what the user is saving toward and how far along each goal is,
//  loaded from /api/v1/savings-goals (soonest target date first). Tap a goal to see
//  and add the contributions behind its progress.
//
//  Story #13. Creating and editing the goals themselves is story #12.
//

import SwiftUI

struct SavingsGoalsView: View {
    @Environment(SessionStore.self) private var session

    @State private var goals: [APISavingsGoal] = []
    @State private var hasLoaded = false
    @State private var errorMessage: String?
    @State private var selected: APISavingsGoal?

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 24) {
                PageHeader(
                    title: "Savings",
                    subtitle: "What you're saving toward, and how far along you are"
                )

                if let errorMessage {
                    Text(errorMessage)
                        .font(.system(size: 14))
                        .foregroundStyle(Theme.red)
                } else if !hasLoaded {
                    ProgressView().frame(maxWidth: .infinity)
                } else if goals.isEmpty {
                    Text("No savings goals yet. Add one to start putting money aside for it.")
                        .font(.system(size: 14))
                        .foregroundStyle(Theme.secondaryText)
                }

                if !goals.isEmpty {
                    summary

                    VStack(spacing: 0) {
                        ForEach(goals) { goal in
                            Button { selected = goal } label: { GoalRow(goal: goal) }
                                .buttonStyle(.plain)
                            if goal.id != goals.last?.id {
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
        // The sheet reloads on dismiss, since contributions change the goal's progress.
        .sheet(item: $selected, onDismiss: { Task { await load() } }) { goal in
            SavingsGoalDetailView(goal: goal)
        }
    }

    /// Totals across every goal, so the user sees the whole picture before the per-goal rows.
    @ViewBuilder
    private var summary: some View {
        let saved = goals.reduce(0) { $0 + $1.savedCents }
        let target = goals.reduce(0) { $0 + $1.targetAmountCents }
        let complete = goals.filter(\.isComplete).count

        VStack(alignment: .leading, spacing: 12) {
            HStack(alignment: .firstTextBaseline, spacing: 8) {
                Text(Money.decimal(saved).currency())
                    .font(.system(size: 30, weight: .bold))
                    .foregroundStyle(Theme.navy)
                Text("saved of \(Money.decimal(target).currency())")
                    .font(.system(size: 14))
                    .foregroundStyle(Theme.secondaryText)
            }
            ProgressBar(progress: target > 0 ? Double(saved) / Double(target) : 0)
            Text(complete == 0
                 ? "\(goals.count) goal\(goals.count == 1 ? "" : "s") on the go"
                 : "\(complete) of \(goals.count) reached")
                .font(.system(size: 13))
                .foregroundStyle(Theme.secondaryText)
        }
        .padding(20)
        .frame(maxWidth: .infinity, alignment: .leading)
        .cardStyle()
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

// MARK: - Row

private struct GoalRow: View {
    let goal: APISavingsGoal

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(spacing: 14) {
                CategoryIcon(systemName: goal.isComplete ? "checkmark.seal.fill" : "target",
                             color: goal.isComplete ? Theme.green : Theme.purple)

                VStack(alignment: .leading, spacing: 2) {
                    Text(goal.name)
                        .font(.system(size: 16, weight: .semibold))
                        .foregroundStyle(Theme.navy)
                    Text(detail)
                        .font(.system(size: 13))
                        .foregroundStyle(Theme.secondaryText)
                }

                Spacer(minLength: 8)

                VStack(alignment: .trailing, spacing: 2) {
                    Text(Money.decimal(goal.savedCents).currency())
                        .font(.system(size: 16, weight: .semibold))
                        .foregroundStyle(Theme.navy)
                    Text("of \(Money.decimal(goal.targetAmountCents).currency())")
                        .font(.system(size: 12))
                        .foregroundStyle(Theme.secondaryText)
                }
                .fixedSize()

                Image(systemName: "chevron.right")
                    .font(.system(size: 13, weight: .semibold))
                    .foregroundStyle(Theme.secondaryText)
            }

            ProgressBar(progress: Double(goal.percentComplete) / 100,
                        color: goal.isComplete ? Theme.green : Theme.purple,
                        height: 8)
        }
        .padding(18)
        .contentShape(Rectangle())
    }

    /// The line under the goal's name: what's left to do, or that it's done.
    private var detail: String {
        if goal.isComplete { return "Reached · \(goal.percentComplete)%" }
        if goal.daysLeft == 0 {
            return "Due now · \(Money.decimal(goal.remainingCents).currency()) to go"
        }
        return "\(goal.percentComplete)% · "
            + "\(Money.decimal(goal.weeklyNeededCents).currency())/week for \(goal.daysLeft) days"
    }
}

#Preview {
    SavingsGoalsView()
        .environment(SessionStore(previewUser: .preview))
}
