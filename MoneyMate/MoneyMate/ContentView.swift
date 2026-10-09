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
                AppShell()
            case .unavailable(let message):
                ServerUnavailableView(message: message)
            }
        }
        .preferredColorScheme(.light)
        .task {
            if session.state == .restoring { await session.restore() }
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
