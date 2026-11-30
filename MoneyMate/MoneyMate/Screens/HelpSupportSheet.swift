//
//  HelpSupportSheet.swift
//  MoneyMate
//
//  Help & support: answers to the questions the app actually raises,
//  plus a route to the team's issue tracker.
//

import SwiftUI

struct HelpSupportSheet: View {
    @Environment(\.dismiss) private var dismiss

    private static let issuesURL = URL(string: "https://code.smithengineering.queensu.ca/elec376/Elec376_F26_group7/-/issues")!

    private var versionString: String {
        let info = Bundle.main.infoDictionary
        let version = info?["CFBundleShortVersionString"] as? String ?? "1.0"
        let build = info?["CFBundleVersion"] as? String ?? "1"
        return "MoneyMate \(version) (\(build))"
    }

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 20) {

                    HelpCard(title: "Getting started") {
                        HelpItem(question: "How do I add a transaction?",
                                 answer: "Open Transactions and tap the plus button. Pick a category, enter the amount and date, and choose whether it's an expense or income. It shows up on your dashboard straight away.")
                        HelpDivider()
                        HelpItem(question: "What's the difference between a transaction and a recurring expense?",
                                 answer: "A transaction happened once. A recurring expense is a bill that repeats weekly, biweekly, monthly or yearly — MoneyMate posts it for you on each due date so you don't have to remember.")
                    }

                    HelpCard(title: "Budgets") {
                        HelpItem(question: "How do budgets work?",
                                 answer: "A budget is a set of per-category spending limits over a period you choose. As you add transactions, MoneyMate totals them against each limit and shows how much of the period is gone versus how much of the money is gone.")
                        HelpDivider()
                        HelpItem(question: "Why am I getting budget alerts?",
                                 answer: "An alert appears when a category is close to or over its limit for the current period. You can turn them off under Settings, Notifications, Budget alerts.")
                        HelpDivider()
                        HelpItem(question: "When does my budget month start?",
                                 answer: "The first of the month by default. If you're paid mid-month, change it under Settings, Preferences, Budget month starts on.")
                    }

                    HelpCard(title: "Groups") {
                        HelpItem(question: "How do I add someone to a group?",
                                 answer: "Open the group and tap Add member, then enter their username — the @name on their profile. They need a MoneyMate account first.")
                        HelpDivider()
                        HelpItem(question: "Why can't I edit a group expense from Transactions?",
                                 answer: "Your share of a group expense is owned by the group, not by you, so it's read-only on the Transactions screen. Open the group itself to change the original expense, and everyone's share updates with it.")
                        HelpDivider()
                        HelpItem(question: "What does settling up do?",
                                 answer: "It records a payment between two people and clears that amount from the balances. MoneyMate suggests the smallest set of payments that settles the whole group.")
                    }

                    HelpCard(title: "Savings goals") {
                        HelpItem(question: "How do savings goals work?",
                                 answer: "Set a target amount and a target date, then log contributions as you put money aside. MoneyMate tracks how much is left, how many days remain, and roughly what you'd need to save each week to land on time.")
                    }

                    HelpCard(title: "Your data") {
                        HelpItem(question: "How do I get my data out?",
                                 answer: "Settings, Data, Export data. You can export your transactions, budgets, savings goals or recurring expenses as CSV and open them in any spreadsheet app.")
                        HelpDivider()
                        HelpItem(question: "Can I bring in transactions from a spreadsheet or my bank?",
                                 answer: "Yes. Settings, Data, Import transactions (CSV). The file needs Date, Title and Amount columns; Category and Type are optional. You'll see a preview first, and rows already in your transactions are skipped.")
                        HelpDivider()
                        HelpItem(question: "Can I make my own categories?",
                                 answer: "Yes. Settings, Data, Manage categories. Your categories show up when adding transactions, recurring bills and budgets. Deleting one moves its entries to Other.")
                        HelpDivider()
                        HelpItem(question: "Is my data private?",
                                 answer: "Your transactions are visible only to you. Inside a group, members can see the expenses belonging to that group and the balances between members — nothing else from your account.")
                    }

                    VStack(alignment: .leading, spacing: 12) {
                        Text("Still stuck?")
                            .font(.system(size: 18, weight: .bold))
                            .foregroundStyle(Theme.navy)
                        Text("Report a bug or request a feature on our issue tracker and the team will pick it up.")
                            .font(.system(size: 14))
                            .foregroundStyle(Theme.secondaryText)
                            .fixedSize(horizontal: false, vertical: true)
                        Link(destination: Self.issuesURL) {
                            HStack(spacing: 8) {
                                Image(systemName: "exclamationmark.bubble.fill")
                                Text("Open the issue tracker")
                            }
                            .font(.system(size: 15, weight: .semibold))
                            .foregroundStyle(.white)
                            .frame(maxWidth: .infinity)
                            .padding(.vertical, 14)
                            .background(Theme.purple, in: RoundedRectangle(cornerRadius: 14, style: .continuous))
                        }
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .cardStyle()

                    Text(versionString)
                        .font(.system(size: 12))
                        .foregroundStyle(Theme.secondaryText)
                        .frame(maxWidth: .infinity)
                }
                .padding(24)
                .frame(maxWidth: 820)
                .frame(maxWidth: .infinity, alignment: .leading)
            }
            .scrollIndicators(.hidden)
            .background(Theme.background)
            .navigationTitle("Help & Support")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .confirmationAction) {
                    Button("Done") { dismiss() }
                }
            }
        }
    }
}

// MARK: - Building blocks

private struct HelpCard<Content: View>: View {
    let title: String
    @ViewBuilder let content: Content

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text(title)
                .font(.system(size: 18, weight: .bold))
                .foregroundStyle(Theme.navy)
                .padding(.bottom, 4)
            content
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .cardStyle()
    }
}

private struct HelpItem: View {
    let question: String
    let answer: String
    @State private var isExpanded = false

    var body: some View {
        Button {
            withAnimation(.easeInOut(duration: 0.18)) { isExpanded.toggle() }
        } label: {
            VStack(alignment: .leading, spacing: 8) {
                HStack(alignment: .firstTextBaseline, spacing: 12) {
                    Text(question)
                        .font(.system(size: 15, weight: .semibold))
                        .foregroundStyle(Theme.navy)
                        .multilineTextAlignment(.leading)
                        .fixedSize(horizontal: false, vertical: true)
                    Spacer(minLength: 8)
                    Image(systemName: "chevron.down")
                        .font(.system(size: 12, weight: .semibold))
                        .foregroundStyle(Theme.secondaryText.opacity(0.6))
                        .rotationEffect(.degrees(isExpanded ? 0 : -90))
                }
                if isExpanded {
                    Text(answer)
                        .font(.system(size: 14))
                        .foregroundStyle(Theme.secondaryText)
                        .multilineTextAlignment(.leading)
                        .fixedSize(horizontal: false, vertical: true)
                }
            }
            .padding(.vertical, 8)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
    }
}

private struct HelpDivider: View {
    var body: some View {
        Divider().overlay(Theme.border)
    }
}

#Preview {
    HelpSupportSheet()
}
