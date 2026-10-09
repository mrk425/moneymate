//
//  ContentView.swift
//  MoneyMate
//
//  Created by Tejeshwaran Gunasekaran on 9/28/26.
//

import SwiftUI

struct ContentView: View {
    @Environment(SessionStore.self) private var session

    var body: some View {
        Group {
            switch session.state {
            case .restoring:
                ProgressView()
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                    .background(Theme.background)
            case .signedOut:
                AuthView()
            case .signedIn:
                AppShell()
            case .offline(let message):
                OfflineView(message: message)
            }
        }
        .animation(.default, value: session.state)
        .preferredColorScheme(.light)
        .task { await session.restore() }
    }
}

private struct OfflineView: View {
    @Environment(SessionStore.self) private var session
    let message: String

    var body: some View {
        VStack(spacing: 20) {
            Image(systemName: "wifi.exclamationmark")
                .font(.system(size: 44))
                .foregroundStyle(Theme.purple)

            Text(message)
                .font(.system(size: 17))
                .foregroundStyle(Theme.navy)
                .multilineTextAlignment(.center)

            Button("Retry") {
                Task { await session.restore() }
            }
            .buttonStyle(PrimaryButtonStyle())

            Button("Sign out") {
                session.signOut()
            }
            .font(.system(size: 15, weight: .semibold))
            .foregroundStyle(Theme.secondaryText)
            .buttonStyle(.plain)
        }
        .padding(32)
        .frame(maxWidth: 440)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(Theme.background)
    }
}

#Preview {
    ContentView()
        .environment(SessionStore(state: .signedOut))
}

#Preview("Offline") {
    OfflineView(message: APIError.network.userMessage)
        .environment(SessionStore())
}
