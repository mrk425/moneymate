//
//  SettingsView.swift
//  MoneyMate
//
//  Settings screen: profile, preferences, notifications, data, and account.
//  Toggle/picker values are local view state for now and are not saved.
//

import SwiftUI

struct SettingsView: View {
    var userName: String? = nil
    var userEmail: String? = nil

    @Environment(SessionStore.self) private var session

    @State private var currency = "USD"
    @State private var monthStartDay = 1
    @State private var budgetAlerts = true
    @State private var weeklySummary = false
    @State private var billReminders = true
    @State private var faceIDLock = false

    private let currencies = ["USD", "CAD", "EUR", "GBP", "INR"]

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 24) {
                PageHeader(
                    title: "Settings",
                    subtitle: "Manage your account, preferences and data"
                )

                ProfileCard(name: userName, email: userEmail)

                SettingsCard(title: "Preferences") {
                    SettingsRow(icon: "dollarsign.circle.fill", color: Theme.green, title: "Currency") {
                        Picker("Currency", selection: $currency) {
                            ForEach(currencies, id: \.self) { Text($0) }
                        }
                        .labelsHidden()
                        .tint(Theme.purple)
                    }
                    SettingsDivider()
                    SettingsRow(icon: "calendar", color: Theme.blue, title: "Budget month starts on") {
                        Picker("Budget month starts on", selection: $monthStartDay) {
                            ForEach(1...28, id: \.self) { day in
                                Text("Day \(day)").tag(day)
                            }
                        }
                        .labelsHidden()
                        .tint(Theme.purple)
                    }
                    SettingsDivider()
                    SettingsRow(icon: "faceid", color: Theme.purple, title: "Lock with Face ID") {
                        Toggle("Lock with Face ID", isOn: $faceIDLock).labelsHidden()
                    }
                }

                SettingsCard(title: "Notifications") {
                    SettingsRow(icon: "exclamationmark.triangle.fill", color: Theme.orange, title: "Budget alerts",
                                subtitle: "When a category is close to its limit") {
                        Toggle("Budget alerts", isOn: $budgetAlerts).labelsHidden()
                    }
                    SettingsDivider()
                    SettingsRow(icon: "chart.bar.fill", color: Theme.teal, title: "Weekly summary",
                                subtitle: "A recap of your spending every Monday") {
                        Toggle("Weekly summary", isOn: $weeklySummary).labelsHidden()
                    }
                    SettingsDivider()
                    SettingsRow(icon: "bell.fill", color: Theme.pink, title: "Bill reminders",
                                subtitle: "Before recurring payments are due") {
                        Toggle("Bill reminders", isOn: $billReminders).labelsHidden()
                    }
                }
                .tint(Theme.purple)

                SettingsCard(title: "Data") {
                    SettingsButtonRow(icon: "square.and.arrow.down.fill", color: Theme.blue, title: "Import transactions (CSV)") {
                        // TODO: Import CSV.
                    }
                    SettingsDivider()
                    SettingsButtonRow(icon: "square.and.arrow.up.fill", color: Theme.green, title: "Export data") {
                        // TODO: Export data.
                    }
                    SettingsDivider()
                    SettingsButtonRow(icon: "tag.fill", color: Theme.yellow, title: "Manage categories") {
                        // TODO: Category management.
                    }
                }

                SettingsCard(title: "Account") {
                    SettingsButtonRow(icon: "questionmark.circle.fill", color: Theme.secondaryText, title: "Help & support") {
                        // TODO: Help.
                    }
                    SettingsDivider()
                    SettingsButtonRow(icon: "rectangle.portrait.and.arrow.right", color: Theme.red,
                                      title: "Sign out", isDestructive: true) {
                        session.signOut()
                    }
                }

                Text("MoneyMate v1.0")
                    .font(.system(size: 12))
                    .foregroundStyle(Theme.secondaryText)
                    .frame(maxWidth: .infinity)
            }
            .padding(28)
            .frame(maxWidth: 820)
            .frame(maxWidth: .infinity, alignment: .leading)
        }
        .scrollIndicators(.hidden)
    }
}

// MARK: - Building blocks

private struct ProfileCard: View {
    let name: String?
    let email: String?

    var body: some View {
        HStack(spacing: 16) {
            Circle()
                .fill(Theme.purpleSoft)
                .frame(width: 64, height: 64)
                .overlay {
                    Image(systemName: "person.fill")
                        .font(.system(size: 26))
                        .foregroundStyle(Theme.purple)
                }

            VStack(alignment: .leading, spacing: 4) {
                Text(name ?? "Not signed in")
                    .font(.system(size: 20, weight: .bold))
                    .foregroundStyle(Theme.navy)
                Text(email ?? "Sign in to sync your data")
                    .font(.system(size: 14))
                    .foregroundStyle(Theme.secondaryText)
            }

            Spacer()

            Button("Edit Profile") {
                // TODO: Edit profile.
            }
            .font(.system(size: 14, weight: .semibold))
            .foregroundStyle(Theme.purple)
            .padding(.horizontal, 16)
            .padding(.vertical, 10)
            .background(Theme.purpleSoft, in: RoundedRectangle(cornerRadius: 12, style: .continuous))
            .buttonStyle(.plain)
            .fixedSize()
        }
        .cardStyle()
    }
}

private struct SettingsCard<Content: View>: View {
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

private struct SettingsRow<Accessory: View>: View {
    let icon: String
    let color: Color
    let title: String
    var subtitle: String? = nil
    @ViewBuilder let accessory: Accessory

    var body: some View {
        HStack(spacing: 14) {
            CategoryIcon(systemName: icon, color: color, size: 38)
            VStack(alignment: .leading, spacing: 2) {
                Text(title)
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundStyle(Theme.navy)
                if let subtitle {
                    Text(subtitle)
                        .font(.system(size: 13))
                        .foregroundStyle(Theme.secondaryText)
                }
            }
            Spacer(minLength: 8)
            accessory
        }
        .padding(.vertical, 6)
    }
}

private struct SettingsButtonRow: View {
    let icon: String
    let color: Color
    let title: String
    var isDestructive = false
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            HStack(spacing: 14) {
                CategoryIcon(systemName: icon, color: color, size: 38)
                Text(title)
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundStyle(isDestructive ? Theme.red : Theme.navy)
                Spacer()
                if !isDestructive {
                    Image(systemName: "chevron.right")
                        .font(.system(size: 13, weight: .semibold))
                        .foregroundStyle(Theme.secondaryText.opacity(0.6))
                }
            }
            .padding(.vertical, 6)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
    }
}

private struct SettingsDivider: View {
    var body: some View {
        Divider().overlay(Theme.border).padding(.leading, 52)
    }
}

#Preview {
    SettingsView(userName: User.preview.name, userEmail: User.preview.email)
        .background(Theme.background)
        .environment(SessionStore(state: .signedIn(.preview)))
}
