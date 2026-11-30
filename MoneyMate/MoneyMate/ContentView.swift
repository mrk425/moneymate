//
//  ContentView.swift
//  MoneyMate
//
//  Created by Tejeshwaran Gunasekaran on 9/28/26.
//
//  Shows the login screen or the app, depending on the backend session.
//

import SwiftUI

struct ContentView: View {
    @Environment(SessionStore.self) private var session
    @Environment(\.scenePhase) private var scenePhase

    var body: some View {
        Group {
            switch session.state {
            case .restoring:
                ProgressView("Signing in…")
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                    .background(Theme.background.ignoresSafeArea())
            case .signedOut:
                AuthView()
            case .signedIn:
                // The app stays underneath so it keeps its place, but is hidden while locked.
                AppShell()
                    .accessibilityHidden(session.isLocked)
                    // Custom category names, icons and colours, used by every screen.
                    .task(id: session.user?.id) { try? await session.refreshCategories() }
                    .overlay {
                        if session.isLocked {
                            AppLockView { session.unlock() }
                        }
                    }
            case .unavailable(let message):
                ServerUnavailableView(message: message)
            }
        }
        .preferredColorScheme(.light)
        .task {
            if session.state == .restoring { await session.restore() }
        }
        .onChange(of: scenePhase) { _, phase in
            // Lock on leaving, so the app switcher and the next return show the lock screen.
            if phase == .background { session.lockIfEnabled() }
        }
    }
}

/// Shown when a saved session exists but the backend can't be reached to verify it.
private struct ServerUnavailableView: View {
    @Environment(SessionStore.self) private var session
    let message: String

    var body: some View {
        VStack(spacing: 16) {
            CategoryIcon(systemName: "wifi.exclamationmark", color: Theme.orange, size: 72)
            Text("Can't connect")
                .font(.system(size: 28, weight: .bold))
                .foregroundStyle(Theme.navy)
            Text(message)
                .multilineTextAlignment(.center)
                .foregroundStyle(Theme.secondaryText)
                .frame(maxWidth: 420)
            Button("Try Again") {
                Task { await session.restore() }
            }
            .buttonStyle(PrimaryButtonStyle())
            Button("Sign Out", role: .destructive) {
                session.signOut()
            }
            .foregroundStyle(Theme.red)
        }
        .padding(28)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(Theme.background.ignoresSafeArea())
    }
}

#Preview("Signed in") {
    ContentView()
        .environment(SessionStore(previewUser: .preview))
}

#Preview("Signed out") {
    ContentView()
        .environment(SessionStore(previewUser: nil))
}
