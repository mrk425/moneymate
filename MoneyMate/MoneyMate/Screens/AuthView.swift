//
//  AuthView.swift
//  MoneyMate
//
//  Created by Yazan Shehada on 08/10/2026.
//
//  Log In / Sign Up screen shown before entering the app.
//  The main button signs in or registers against the C++ backend through
//  SessionStore; ContentView shows the app once the session is signed in.
//  Client-side checks mirror backend/src/Validation.cc so most mistakes are
//  caught before a request; anything else shows the server's own message.
//  Google/Microsoft buttons are placeholders; swap in the official
//  brand assets if real sign-in is added.
//

import SwiftUI

struct AuthView: View {
    enum Mode: String, CaseIterable, Identifiable {
        case logIn = "Log In"
        case signUp = "Sign Up"
        var id: Self { self }
    }

    @Environment(SessionStore.self) private var session

    @State private var mode: Mode = .logIn
    @State private var name = ""
    @State private var username = ""
    @State private var email = ""
    @State private var password = ""
    @State private var confirmPassword = ""
    @State private var rememberMe = false
    @State private var errorMessage: String?
    @State private var isSubmitting = false

    var body: some View {
        ScrollView {
            VStack(spacing: 28) {
                branding
                AuthModePicker(mode: $mode)
                form
                socialButtons
                footer
            }
            .padding(.horizontal, 24)
            .padding(.top, 150)
            .padding(.bottom, 40)
            .frame(maxWidth: 440)
            .frame(maxWidth: .infinity)
        }
        .scrollIndicators(.hidden)
        .background(AuthBackground())
        .onChange(of: mode) { errorMessage = nil }
    }

    private var branding: some View {
        VStack(spacing: 12) {
            MoneyMateLogo(size: 72, showsWordmark: false)
            Text("MoneyMate")
                .font(.system(size: 44, weight: .bold))
                .foregroundStyle(Theme.navy)
            Text("Your money. Together, simpler.")
                .font(.system(size: 18))
                .foregroundStyle(Theme.secondaryText)
        }
        .multilineTextAlignment(.center)
    }

    private var form: some View {
        VStack(spacing: 18) {
            if mode == .signUp {
                AuthField(label: "Full Name", icon: "person", placeholder: "Your name", text: $name)
                    .textContentType(.name)

                AuthField(label: "Username (optional)", icon: "at", placeholder: "your_username", text: $username)
                    .textContentType(.username)
                    .textInputAutocapitalization(.never)
                    .autocorrectionDisabled()
            }

            AuthField(label: "Email", icon: "envelope", placeholder: "you@queensu.ca", text: $email)
                .textContentType(.emailAddress)
                .keyboardType(.emailAddress)
                .textInputAutocapitalization(.never)
                .autocorrectionDisabled()

            AuthField(label: "Password", icon: "lock", placeholder: "Password", text: $password, isSecure: true)
                .textContentType(passwordContentType)

            if mode == .signUp {
                AuthField(label: "Confirm Password", icon: "lock", placeholder: "Re-enter password",
                          text: $confirmPassword, isSecure: true)
                    .textContentType(passwordContentType)
            }

            if mode == .logIn {
                HStack {
                    Button {
                        rememberMe.toggle()
                    } label: {
                        HStack(spacing: 10) {
                            Image(systemName: rememberMe ? "checkmark.square.fill" : "square")
                                .font(.system(size: 20))
                                .foregroundStyle(rememberMe ? Theme.purple : Theme.secondaryText)
                            Text("Remember me")
                                .font(.system(size: 15))
                                .foregroundStyle(Theme.navy)
                        }
                    }
                    .buttonStyle(.plain)

                    Spacer()

                    Button("Forgot password?") {
                        // TODO: Password reset flow.
                    }
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundStyle(Theme.purple)
                    .buttonStyle(.plain)
                }
            }

            if let errorMessage {
                Label(errorMessage, systemImage: "exclamationmark.circle.fill")
                    .font(.system(size: 14))
                    .foregroundStyle(Theme.red)
                    .frame(maxWidth: .infinity, alignment: .leading)
            }

            Button {
                Task { await submit() }
            } label: {
                HStack(spacing: 10) {
                    Text(mode == .logIn ? "Log In" : "Create Account")
                        .font(.system(size: 17, weight: .semibold))
                    if isSubmitting {
                        ProgressView().tint(.white)
                    } else {
                        Image(systemName: "arrow.right")
                    }
                }
                .frame(maxWidth: .infinity)
                .padding(.vertical, 6)
            }
            .buttonStyle(PrimaryButtonStyle())
            .padding(.top, 6)
            .disabled(isSubmitting)
            .accessibilityIdentifier("auth.submit")
        }
        .onSubmit { Task { await submit() } }
    }

    /// `.newPassword` makes iOS offer a strong password on sign-up. UI tests turn this off
    /// with a launch argument, because that system helper swallows typed text. `.oneTimeCode`
    /// is what opts a secure field out; with no content type iOS still guesses from the form.
    private var passwordContentType: UITextContentType? {
        if ProcessInfo.processInfo.arguments.contains("-UITestsDisablePasswordAutoFill") { return .oneTimeCode }
        return mode == .logIn ? .password : .newPassword
    }

    private func submit() async {
        guard !isSubmitting else { return }
        let trimmedName = name.trimmingCharacters(in: .whitespacesAndNewlines)
        let trimmedEmail = email.trimmingCharacters(in: .whitespacesAndNewlines)

        if let problem = validate(name: trimmedName, email: trimmedEmail) {
            errorMessage = problem
            return
        }

        errorMessage = nil
        isSubmitting = true
        defer { isSubmitting = false }
        do {
            switch mode {
            case .logIn:
                try await session.signIn(email: trimmedEmail, password: password, remember: rememberMe)
            case .signUp:
                let trimmedUsername = username.trimmingCharacters(in: .whitespacesAndNewlines)
                try await session.register(name: trimmedName, email: trimmedEmail, password: password,
                                           username: trimmedUsername.isEmpty ? nil : trimmedUsername)
            }
        } catch {
            errorMessage = error.localizedDescription
        }
    }

    /// Same limits as Validation.cc (byte lengths, because the server measures UTF-8 bytes).
    private func validate(name: String, email: String) -> String? {
        if mode == .signUp, name.isEmpty || name.utf8.count > 100 {
            return "Name must be 1 to 100 characters."
        }
        if email.isEmpty || !email.contains("@") {
            return "Enter a valid email address."
        }
        if password.isEmpty {
            return "Enter your password."
        }
        if mode == .signUp {
            if password.utf8.count < 12 || password.utf8.count > 72 {
                return "Password must be 12 to 72 characters."
            }
            if password != confirmPassword {
                return "Passwords don't match."
            }
        }
        return nil
    }

    private var socialButtons: some View {
        VStack(spacing: 14) {
            HStack(spacing: 12) {
                Rectangle().fill(Theme.border).frame(height: 1)
                Text("or continue with")
                    .font(.system(size: 14))
                    .foregroundStyle(Theme.secondaryText)
                    .fixedSize()
                Rectangle().fill(Theme.border).frame(height: 1)
            }

            SocialButton(title: "Continue with Google", icon: "g.circle.fill")
            SocialButton(title: "Continue with Microsoft", icon: "square.grid.2x2.fill")
        }
    }

    private var footer: some View {
        HStack(spacing: 4) {
            Text(mode == .logIn ? "Need an account?" : "Already have an account?")
                .foregroundStyle(Theme.secondaryText)
            Button(mode == .logIn ? "Sign Up" : "Log In") {
                withAnimation(.snappy) {
                    mode = mode == .logIn ? .signUp : .logIn
                }
            }
            .fontWeight(.semibold)
            .foregroundStyle(Theme.purple)
            .buttonStyle(.plain)
        }
        .font(.system(size: 14))
    }
}

// MARK: - Log In / Sign Up tabs

private struct AuthModePicker: View {
    @Binding var mode: AuthView.Mode
    @Namespace private var underline

    var body: some View {
        HStack(spacing: 0) {
            ForEach(AuthView.Mode.allCases) { option in
                Button {
                    withAnimation(.snappy) { mode = option }
                } label: {
                    VStack(spacing: 10) {
                        Text(option.rawValue)
                            .font(.system(size: 17, weight: .semibold))
                            .foregroundStyle(mode == option ? Theme.purple : Theme.secondaryText)
                        ZStack {
                            Rectangle()
                                .fill(Theme.border)
                                .frame(height: 2)
                            if mode == option {
                                Capsule()
                                    .fill(Theme.purple)
                                    .frame(height: 3)
                                    .matchedGeometryEffect(id: "underline", in: underline)
                            }
                        }
                    }
                    .contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .frame(maxWidth: .infinity)
                .accessibilityAddTraits(mode == option ? .isSelected : [])
                .accessibilityIdentifier("auth.mode.\(option)")
            }
        }
    }
}

// MARK: - Fields and buttons

private struct AuthField: View {
    let label: String
    let icon: String
    let placeholder: String
    @Binding var text: String
    var isSecure = false

    @State private var isRevealed = false

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text(label)
                .font(.system(size: 15, weight: .semibold))
                .foregroundStyle(Theme.navy)

            HStack(spacing: 12) {
                Image(systemName: icon)
                    .foregroundStyle(Theme.secondaryText)
                    .frame(width: 22)

                Group {
                    if isSecure && !isRevealed {
                        SecureField(placeholder, text: $text)
                    } else {
                        TextField(placeholder, text: $text)
                    }
                }
                .textFieldStyle(.plain)
                .foregroundStyle(Theme.navy)

                if isSecure {
                    Button {
                        isRevealed.toggle()
                    } label: {
                        Image(systemName: isRevealed ? "eye.slash" : "eye")
                            .foregroundStyle(Theme.secondaryText)
                    }
                    .buttonStyle(.plain)
                    .accessibilityLabel(isRevealed ? "Hide password" : "Show password")
                }
            }
            .padding(.horizontal, 16)
            .frame(height: 52)
            .background(Theme.background, in: RoundedRectangle(cornerRadius: 14, style: .continuous))
            .overlay(
                RoundedRectangle(cornerRadius: 14, style: .continuous)
                    .stroke(Theme.border, lineWidth: 1)
            )
        }
    }
}

private struct SocialButton: View {
    let title: String
    let icon: String

    var body: some View {
        Button {
            // TODO: Real Google / Microsoft sign-in.
        } label: {
            HStack(spacing: 12) {
                Image(systemName: icon)
                    .font(.system(size: 18, weight: .semibold))
                Text(title)
                    .font(.system(size: 16, weight: .medium))
            }
            .foregroundStyle(Theme.navy)
            .frame(maxWidth: .infinity)
            .frame(height: 52)
            .background(Theme.card, in: RoundedRectangle(cornerRadius: 14, style: .continuous))
            .overlay(
                RoundedRectangle(cornerRadius: 14, style: .continuous)
                    .stroke(Theme.border, lineWidth: 1)
            )
        }
        .buttonStyle(.plain)
    }
}

// MARK: - Background

/// Colourful blobs around the edges, approximating the mockup.
private struct AuthBackground: View {
    var body: some View {
        GeometryReader { proxy in
            let width = proxy.size.width
            let height = proxy.size.height
            let size = min(width, 640)

            ZStack {
                Theme.card

                Circle()
                    .fill(Theme.yellow)
                    .frame(width: size * 0.9, height: size * 0.9)
                    .position(x: width * 0.05, y: size * 0.05)
                Circle()
                    .fill(Theme.orange)
                    .frame(width: size, height: size)
                    .position(x: width * 0.5, y: -size * 0.2)
                Circle()
                    .fill(Theme.purple)
                    .frame(width: size * 0.9, height: size * 0.9)
                    .position(x: width * 0.95, y: 0)

                // White arch that carves the wave under the coloured shapes.
                Ellipse()
                    .fill(Theme.card)
                    .frame(width: width * 1.1, height: size * 0.75)
                    .position(x: width * 0.5, y: size * 0.55)

                Circle()
                    .fill(Theme.teal)
                    .frame(width: size * 0.36, height: size * 0.36)
                    .position(x: 0, y: height * 0.3)
                Circle()
                    .fill(Theme.teal)
                    .frame(width: size * 0.6, height: size * 0.6)
                    .position(x: 0, y: height)
                Circle()
                    .fill(Theme.orange.opacity(0.12))
                    .frame(width: size * 0.5, height: size * 0.5)
                    .position(x: width, y: height)
            }
        }
        .ignoresSafeArea()
    }
}

#Preview {
    AuthView()
        .environment(SessionStore(previewUser: nil))
}
