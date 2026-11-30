//
//  NotificationsView.swift
//  MoneyMate
//
//  Stories #9 and #13: the budget alerts (80% and 100% of a limit) and savings goal alerts the
//  backend creates, from GET /api/v1/notifications, plus the weekly summary and bill reminders it
//  writes on a schedule when those settings are on. The bell sits on the Dashboard with the
//  number of unread alerts; tapping an alert marks it read.
//

import SwiftUI

/// What an alert looks like, from its backend `type`.
enum NotificationStyle {
    case budgetWarning, budgetOver, goalProgress, goalReached, weeklySummary, billReminder, other

    init(type: String) {
        switch type {
        case "budget_80_percent": self = .budgetWarning
        case "budget_100_percent": self = .budgetOver
        case "goal_80_percent": self = .goalProgress
        case "goal_100_percent": self = .goalReached
        case "weekly_summary": self = .weeklySummary
        case "bill_reminder": self = .billReminder
        default: self = .other
        }
    }

    var icon: String {
        switch self {
        case .budgetWarning: "exclamationmark.triangle.fill"
        case .budgetOver: "exclamationmark.octagon.fill"
        case .goalProgress: "target"
        case .goalReached: "checkmark.seal.fill"
        case .weeklySummary: "chart.bar.fill"
        case .billReminder: "calendar.badge.clock"
        case .other: "bell.fill"
        }
    }

    var color: Color {
        switch self {
        case .budgetWarning: Theme.orange
        case .budgetOver: Theme.red
        case .goalProgress: Theme.purple
        case .goalReached: Theme.green
        case .weeklySummary: Theme.teal
        case .billReminder: Theme.pink
        case .other: Theme.blue
        }
    }

    var title: String {
        switch self {
        case .budgetWarning: "Budget at 80%"
        case .budgetOver: "Budget reached"
        case .goalProgress: "Goal at 80%"
        case .goalReached: "Goal reached"
        case .weeklySummary: "Weekly summary"
        case .billReminder: "Bill due soon"
        case .other: "Notification"
        }
    }
}

/// Bell with an unread count. Reloads whenever it appears, e.g. on returning to the Dashboard.
struct NotificationBell: View {
    @Environment(SessionStore.self) private var session

    @State private var notifications: [APINotification] = []
    @State private var isShowingList = false

    private var unreadCount: Int { notifications.filter { !$0.isRead }.count }

    var body: some View {
        Button {
            isShowingList = true
        } label: {
            Image(systemName: unreadCount > 0 ? "bell.badge.fill" : "bell")
                .font(.system(size: 20, weight: .semibold))
                .foregroundStyle(unreadCount > 0 ? Theme.purple : Theme.navy)
                .frame(width: 44, height: 44)
                .background(Theme.card, in: Circle())
                .overlay(Circle().stroke(Theme.border, lineWidth: 1))
                .overlay(alignment: .topTrailing) {
                    if unreadCount > 0 {
                        Text(unreadCount > 99 ? "99+" : "\(unreadCount)")
                            .font(.system(size: 11, weight: .bold))
                            .foregroundStyle(.white)
                            .padding(.horizontal, 5)
                            .frame(minWidth: 18, minHeight: 18)
                            .background(Theme.red, in: Capsule())
                            .offset(x: 4, y: -4)
                    }
                }
        }
        .buttonStyle(.plain)
        .accessibilityIdentifier("notifications.bell")
        .accessibilityLabel(unreadCount == 0 ? "Notifications" : "Notifications, \(unreadCount) unread")
        .task { await load() }
        .sheet(isPresented: $isShowingList, onDismiss: { Task { await load() } }) {
            NotificationsSheet(initial: notifications)
        }
    }

    private func load() async {
        if let loaded = try? await session.notifications() { notifications = loaded }
    }
}

struct NotificationsSheet: View {
    @Environment(SessionStore.self) private var session
    @Environment(\.dismiss) private var dismiss

    @State private var notifications: [APINotification]
    @State private var errorMessage: String?
    @State private var isWorking = false

    init(initial: [APINotification] = []) {
        _notifications = State(initialValue: initial)
    }

    private var hasUnread: Bool { notifications.contains { !$0.isRead } }

    var body: some View {
        NavigationStack {
            List {
                if let errorMessage {
                    Text(errorMessage).foregroundStyle(Theme.red)
                }
                if notifications.isEmpty {
                    Text("No alerts yet. You'll hear from MoneyMate when a budget reaches 80% or 100%, or when you're close to a savings goal.")
                        .font(.system(size: 14))
                        .foregroundStyle(Theme.secondaryText)
                }
                ForEach(notifications) { notification in
                    Button {
                        Task { await markRead([notification]) }
                    } label: {
                        NotificationRow(notification: notification)
                    }
                    .buttonStyle(.plain)
                    .accessibilityIdentifier("notification.\(notification.id)")
                }
            }
            .listStyle(.plain)
            .navigationTitle("Notifications")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button("Mark All Read") {
                        Task { await markRead(notifications.filter { !$0.isRead }) }
                    }
                    .disabled(!hasUnread || isWorking)
                }
                ToolbarItem(placement: .confirmationAction) {
                    Button("Done") { dismiss() }
                }
            }
            .refreshable { await load() }
            .task { await load() }
        }
    }

    private func load() async {
        do {
            notifications = try await session.notifications()
            errorMessage = nil
        } catch where !error.isCancellation {
            errorMessage = error.localizedDescription
        } catch {}
    }

    private func markRead(_ items: [APINotification]) async {
        let unread = items.filter { !$0.isRead }
        guard !unread.isEmpty else { return }
        isWorking = true
        defer { isWorking = false }
        do {
            for item in unread { try await session.markNotificationRead(id: item.id) }
            await load()
        } catch {
            errorMessage = error.localizedDescription
        }
    }
}

private struct NotificationRow: View {
    let notification: APINotification

    var body: some View {
        let style = NotificationStyle(type: notification.type)
        HStack(alignment: .top, spacing: 12) {
            CategoryIcon(systemName: style.icon, color: style.color, size: 38)
            VStack(alignment: .leading, spacing: 3) {
                HStack {
                    Text(style.title)
                        .font(.system(size: 15, weight: notification.isRead ? .medium : .bold))
                        .foregroundStyle(Theme.navy)
                    Spacer(minLength: 8)
                    if let date = notification.createdAt.backendDate {
                        Text(date, format: .relative(presentation: .named))
                            .font(.system(size: 12))
                            .foregroundStyle(Theme.secondaryText)
                    }
                }
                Text(notification.message)
                    .font(.system(size: 14))
                    .foregroundStyle(notification.isRead ? Theme.secondaryText : Theme.navy)
                    .fixedSize(horizontal: false, vertical: true)
            }
            if !notification.isRead {
                Circle()
                    .fill(Theme.purple)
                    .frame(width: 9, height: 9)
                    .padding(.top, 6)
            }
        }
        .padding(.vertical, 6)
        .contentShape(Rectangle())
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("\(style.title). \(notification.message)\(notification.isRead ? "" : ". Unread")")
    }
}

#Preview {
    NotificationsSheet(initial: [
        APINotification(id: 1, type: "budget_80_percent",
                        message: "You've used 80% of your dining budget in \"Monthly\".",
                        isRead: false, createdAt: "2026-11-27T12:00:00Z"),
        APINotification(id: 2, type: "goal_100_percent", message: "You reached your savings goal \"Laptop\"!",
                        isRead: true, createdAt: "2026-11-20T12:00:00Z"),
    ])
    .environment(SessionStore(previewUser: .preview))
}
