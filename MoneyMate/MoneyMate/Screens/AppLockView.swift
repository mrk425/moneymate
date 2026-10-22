//
//  AppLockView.swift
//  MoneyMate
//
//  Covers the app while it is locked. Shown when the "Lock with Face ID"
//  preference (saved in the backend profile) is on and the app is opened
//  with a saved session or comes back from the background.
//

import LocalAuthentication
import SwiftUI

enum DeviceAuthentication {
    /// Face ID / Touch ID, falling back to the device passcode.
    static let policy = LAPolicy.deviceOwnerAuthentication

    /// Why the device can't authenticate, or nil if it can.
    static var unavailableReason: String? {
        var error: NSError?
        guard LAContext().canEvaluatePolicy(policy, error: &error) else {
            return error?.localizedDescription ?? "Face ID and a device passcode aren't set up on this device."
        }
        return nil
    }

    static func authenticate() async -> Result<Void, Error> {
        do {
            _ = try await LAContext().evaluatePolicy(policy, localizedReason: "Unlock MoneyMate")
            return .success(())
        } catch {
            return .failure(error)
        }
    }
}

struct AppLockView: View {
    @Environment(SessionStore.self) private var session
    let onUnlock: () -> Void

    @State private var errorMessage: String?
    @State private var isAuthenticating = false

    var body: some View {
        VStack(spacing: 16) {
            MoneyMateLogo()
                .padding(.bottom, 12)
            CategoryIcon(systemName: "faceid", color: Theme.purple, size: 72)
            Text("MoneyMate is locked")
                .font(.system(size: 28, weight: .bold))
                .foregroundStyle(Theme.navy)
            Text("Unlock with Face ID or your passcode to continue.")
                .multilineTextAlignment(.center)
                .foregroundStyle(Theme.secondaryText)
            if let errorMessage {
                Label(errorMessage, systemImage: "exclamationmark.circle.fill")
                    .font(.system(size: 14))
                    .foregroundStyle(Theme.red)
                    .multilineTextAlignment(.center)
                    .frame(maxWidth: 420)
            }
            Button("Unlock") {
                Task { await unlock() }
            }
            .buttonStyle(PrimaryButtonStyle())
            .disabled(isAuthenticating)
            Button("Sign Out", role: .destructive) {
                session.signOut()
            }
            .foregroundStyle(Theme.red)
        }
        .padding(28)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(Theme.background.ignoresSafeArea())
        .task { await unlock() }
    }

    private func unlock() async {
        guard !isAuthenticating else { return }
        if let reason = DeviceAuthentication.unavailableReason {
            errorMessage = "\(reason) Sign out, then sign back in to turn the lock off in Settings."
            return
        }
        isAuthenticating = true
        defer { isAuthenticating = false }
        switch await DeviceAuthentication.authenticate() {
        case .success:
            onUnlock()
        case .failure(let error as LAError) where error.code == .userCancel || error.code == .systemCancel:
            errorMessage = nil
        case .failure(let error):
            errorMessage = error.localizedDescription
        }
    }
}

#Preview {
    AppLockView(onUnlock: {})
        .environment(SessionStore(previewUser: .preview))
}
