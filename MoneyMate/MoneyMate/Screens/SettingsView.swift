//
//  SettingsView.swift
//  MoneyMate
//
//  Settings screen: profile, preferences, notifications, data, and account.
//  Profile and preference values are loaded from and saved to the backend
//  (GET/PUT /api/v1/profile) through SessionStore.
//

import SwiftUI

struct SettingsView: View {
    @Environment(SessionStore.self) private var session

    /// Local copy of the user's preferences that the controls edit.
    /// Changes are saved to the backend shortly after the user stops adjusting them.
    @State private var preferences = UserPreferences()
    @State private var saveTask: Task<Void, Never>?
    @State private var saveError: String?
    @State private var isEditingProfile = false
    @State private var isImportingData = false
    @State private var isManagingCategories = false
    @State private var isExportingData = false
    @State private var isShowingHelp = false
    @State private var isConfirmingLock = false

    private let defaultCurrencies = ["USD", "CAD", "EUR", "GBP", "INR"]

    /// Keeps a currency saved by another client selectable even if it isn't in the default list.
    private var currencies: [String] {
        defaultCurrencies.contains(preferences.currency) ? defaultCurrencies : defaultCurrencies + [preferences.currency]
    }

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 24) {
                PageHeader(
                    title: "Settings",
                    subtitle: "Manage your account, preferences and data"
                )

                ProfileCard(name: session.user?.name, username: session.user?.username, email: session.user?.email) {
                    isEditingProfile = true
                }

                if let saveError {
                    Label(saveError, systemImage: "exclamationmark.circle.fill")
                        .font(.system(size: 14))
                        .foregroundStyle(Theme.red)
                }

                SettingsCard(title: "Preferences") {
                    SettingsRow(icon: "dollarsign.circle.fill", color: Theme.green, title: "Currency",
                                subtitle: "How amounts are shown; nothing is converted") {
                        Picker("Currency", selection: $preferences.currency) {
                            ForEach(currencies, id: \.self) { Text($0) }
                        }
                        .labelsHidden()
                        .tint(Theme.purple)
                    }
                    SettingsDivider()
                    SettingsRow(icon: "calendar", color: Theme.blue, title: "Budget month starts on",
                                subtitle: "Monthly budgets reset on this day") {
                        Picker("Budget month starts on", selection: $preferences.monthStartDay) {
                            ForEach(UserPreferences.monthStartDays, id: \.self) { day in
                                Text("Day \(day)").tag(day)
                            }
                        }
                        .labelsHidden()
                        .tint(Theme.purple)
                    }
                    SettingsDivider()
                    SettingsRow(icon: "faceid", color: Theme.purple, title: "Lock with Face ID") {
                        Toggle("Lock with Face ID", isOn: faceIDLock).labelsHidden()
                            .disabled(isConfirmingLock)
                    }
                }

                SettingsCard(title: "Notifications") {
                    SettingsRow(icon: "exclamationmark.triangle.fill", color: Theme.orange, title: "Budget alerts",
                                subtitle: "When a category is close to its limit") {
                        Toggle("Budget alerts", isOn: $preferences.budgetAlerts).labelsHidden()
                    }
                    SettingsDivider()
                    SettingsRow(icon: "target", color: Theme.purple, title: "Goal alerts",
                                subtitle: "When you reach 80% and 100% of a savings goal") {
                        Toggle("Goal alerts", isOn: $preferences.goalAlerts).labelsHidden()
                    }
                    SettingsDivider()
                    SettingsRow(icon: "chart.bar.fill", color: Theme.teal, title: "Weekly summary",
                                subtitle: "Last week's spending, in your alerts every Monday") {
                        Toggle("Weekly summary", isOn: $preferences.weeklySummary).labelsHidden()
                    }
                    SettingsDivider()
                    SettingsRow(icon: "bell.fill", color: Theme.pink, title: "Bill reminders",
                                subtitle: "3 days before a recurring bill is due") {
                        Toggle("Bill reminders", isOn: $preferences.billReminders).labelsHidden()
                    }
                }
                .tint(Theme.purple)

                SettingsCard(title: "Data") {
                    SettingsButtonRow(icon: "square.and.arrow.down.fill", color: Theme.blue, title: "Import transactions (CSV)") {
                        isImportingData = true
                    }
                    SettingsDivider()
                    SettingsButtonRow(icon: "square.and.arrow.up.fill", color: Theme.green, title: "Export data") {
                        isExportingData = true
                    }
                    SettingsDivider()
                    SettingsButtonRow(icon: "tag.fill", color: Theme.yellow, title: "Manage categories") {
                        isManagingCategories = true
                    }
                }

                SettingsCard(title: "Account") {
                    SettingsButtonRow(icon: "questionmark.circle.fill", color: Theme.secondaryText, title: "Help & support") {
                        isShowingHelp = true
                    }
                    SettingsDivider()
                    SettingsButtonRow(icon: "rectangle.portrait.and.arrow.right", color: Theme.red,
                                      title: "Sign out", isDestructive: true) {
                        saveTask?.cancel()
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
        .onAppear {
            if let saved = session.user?.preferences { preferences = saved }
        }
        .onChange(of: preferences) { _, newValue in
            scheduleSave(newValue)
        }
        .sheet(isPresented: $isEditingProfile) {
            EditProfileSheet(currentName: session.user?.name ?? "", currentUsername: session.user?.username ?? "")
        }
        .sheet(isPresented: $isImportingData) {
            ImportTransactionsSheet()
        }
        .sheet(isPresented: $isManagingCategories) {
            ManageCategoriesSheet()
        }
        .sheet(isPresented: $isExportingData) {
            ExportDataSheet()
        }
        .sheet(isPresented: $isShowingHelp) {
            HelpSupportSheet()
        }
    }

    /// Turning the lock on first checks that this device can unlock it (Face ID, Touch ID or a
    /// passcode) and that it's really the user, so nobody locks themselves out. Turning it off
    /// needs no check: the app is already unlocked.
    private var faceIDLock: Binding<Bool> {
        Binding {
            preferences.faceIDLock
        } set: { isOn in
            guard isOn else {
                preferences.faceIDLock = false
                return
            }
            if let reason = DeviceAuthentication.unavailableReason {
                saveError = "Can't turn on the lock: \(reason)"
                return
            }
            isConfirmingLock = true
            Task {
                defer { isConfirmingLock = false }
                if case .success = await DeviceAuthentication.authenticate() {
                    preferences.faceIDLock = true
                }
            }
        }
    }

    /// Debounces rapid changes, then sends the full preferences object
    /// (the backend replaces `preferences` as a whole on PUT).
    private func scheduleSave(_ newValue: UserPreferences) {
        saveTask?.cancel()
        guard newValue != session.user?.preferences else { return }
        saveTask = Task {
            try? await Task.sleep(for: .milliseconds(400))
            guard !Task.isCancelled else { return }
            do {
                try await session.updateProfile(preferences: newValue)
                saveError = nil
            } catch is CancellationError {
                // Superseded by a newer change, which will be saved instead.
            } catch let error as URLError where error.code == .cancelled {
                // Same as above.
            } catch {
                guard !Task.isCancelled else { return }
                saveError = "Couldn't save your preferences. \(error.localizedDescription)"
                // Put the controls back to what the server has.
                if let saved = session.user?.preferences { preferences = saved }
            }
        }
    }
}

// MARK: - Building blocks

private struct EditProfileSheet: View {
    @Environment(SessionStore.self) private var session
    @Environment(\.dismiss) private var dismiss

    let currentName: String
    let currentUsername: String
    @State private var name = ""
    @State private var username = ""
    @State private var errorMessage: String?
    @State private var isSaving = false

    var body: some View {
        NavigationStack {
            Form {
                Section {
                    TextField("Name", text: $name)
                        .textContentType(.name)
                } header: {
                    Text("Name")
                }
                Section {
                    TextField("Username", text: $username)
                        .textContentType(.username)
                        .textInputAutocapitalization(.never)
                        .autocorrectionDisabled()
                } header: {
                    Text("Username")
                } footer: {
                    if let errorMessage {
                        Text(errorMessage).foregroundStyle(Theme.red)
                    } else {
                        Text("Friends can add you to a group with this.")
                    }
                }
            }
            .navigationTitle("Edit Profile")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button("Cancel") { dismiss() }
                }
                ToolbarItem(placement: .confirmationAction) {
                    if isSaving {
                        ProgressView()
                    } else {
                        Button("Save") { Task { await save() } }
                    }
                }
            }
        }
        .onAppear {
            name = currentName
            username = currentUsername
        }
        .interactiveDismissDisabled(isSaving)
    }

    private func save() async {
        let trimmed = name.trimmingCharacters(in: .whitespacesAndNewlines)
        // Same limit as Validation.cc validateName (measured in UTF-8 bytes).
        guard !trimmed.isEmpty, trimmed.utf8.count <= 100 else {
            errorMessage = "Name must be 1 to 100 characters."
            return
        }
        let trimmedUsername = username.trimmingCharacters(in: .whitespacesAndNewlines)
        isSaving = true
        defer { isSaving = false }
        do {
            // An untouched generated username must not be sent: the backend refuses `user_<id>` as input.
            try await session.updateProfile(name: trimmed,
                                            username: trimmedUsername == currentUsername ? nil : trimmedUsername)
            dismiss()
        } catch {
            errorMessage = error.localizedDescription
        }
    }
}

private struct ProfileCard: View {
    let name: String?
    let username: String?
    let email: String?
    let onEdit: () -> Void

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
                if let username {
                    Text("@\(username)")
                        .font(.system(size: 14, weight: .medium))
                        .foregroundStyle(Theme.purple)
                }
                Text(email ?? "Sign in to sync your data")
                    .font(.system(size: 14))
                    .foregroundStyle(Theme.secondaryText)
            }

            Spacer()

            Button("Edit Profile", action: onEdit)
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
    SettingsView()
        .background(Theme.background)
        .environment(SessionStore(previewUser: .preview))
}
