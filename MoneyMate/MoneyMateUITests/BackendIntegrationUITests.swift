//
//  BackendIntegrationUITests.swift
//  MoneyMateUITests
//
//  End-to-end check of the app against a running C++ backend
//  (see backend/scripts/run_local.sh). Works with both the iPhone tab bar
//  and the iPad sidebar layout. Skips itself when the backend isn't reachable.
//

import XCTest

final class BackendIntegrationUITests: XCTestCase {

    override func setUpWithError() throws {
        continueAfterFailure = false
    }

    @MainActor
    func testRegisterSaveSettingSignOutAndSignBackIn() throws {
        let app = XCUIApplication()
        // The system "Use Strong Password?" sheet would swallow the typed password.
        app.launchArguments = ["-UITestsDisablePasswordAutoFill"]
        app.launch()
        signOutIfNeeded(app)

        let suffix = String(Int(Date().timeIntervalSince1970))
        let name = "UITest \(suffix)"
        let email = "uitest\(suffix)@example.com"
        let password = "correct horse battery"

        // Register.
        app.buttons["auth.mode.signUp"].tap()
        type(name, into: app.textFields["Your name"])
        type(email, into: app.textFields["you@queensu.ca"])
        type(password, into: app.secureTextFields["Password"])
        type(password, into: app.secureTextFields["Re-enter password"])
        submit(app)
        try waitForSignedIn(app)

        // The dashboard greets the user with the first name the backend returned.
        let greeting = NSPredicate(format: "label CONTAINS %@", ", UITest")
        XCTAssertTrue(app.staticTexts.matching(greeting).firstMatch.waitForExistence(timeout: 5))

        // The profile shown in Settings comes from the backend.
        openSettings(app)
        XCTAssertTrue(app.staticTexts[name].waitForExistence(timeout: 5))
        XCTAssertTrue(app.staticTexts[email].exists)

        // Change a preference; it is saved to the backend after a short debounce.
        let weeklySummary = app.switches["Weekly summary"]
        XCTAssertTrue(weeklySummary.waitForExistence(timeout: 5))
        XCTAssertEqual(weeklySummary.value as? String, "0")
        scrollUntilHittable(weeklySummary, in: app)
        dismissSavePasswordPrompt()
        weeklySummary.coordinate(withNormalizedOffset: CGVector(dx: 0.8, dy: 0.5)).tap()
        XCTAssertEqual(weeklySummary.value as? String, "1")
        sleep(2)

        // Sign out, then log back in: the preference must come back from the server.
        signOut(app)
        type(email, into: app.textFields["you@queensu.ca"])
        type(password, into: app.secureTextFields["Password"])
        submit(app)
        try waitForSignedIn(app)

        openSettings(app)
        XCTAssertTrue(app.staticTexts[name].waitForExistence(timeout: 5))
        XCTAssertTrue(app.switches["Weekly summary"].waitForExistence(timeout: 5))
        XCTAssertEqual(app.switches["Weekly summary"].value as? String, "1")

        // Wrong password shows the backend's error message.
        signOut(app)
        type(email, into: app.textFields["you@queensu.ca"])
        type("wrong password here", into: app.secureTextFields["Password"])
        submit(app)
        let invalidCredentials = NSPredicate(format: "label CONTAINS %@", "Invalid email or password")
        XCTAssertTrue(app.descendants(matching: .any).matching(invalidCredentials).firstMatch.waitForExistence(timeout: 30))
    }

    // MARK: - Helpers

    @MainActor
    private func type(_ text: String, into field: XCUIElement) {
        XCTAssertTrue(field.waitForExistence(timeout: 5))
        // A tap that lands while the keyboard is switching layouts may not take focus, so retry.
        let focused = NSPredicate(format: "hasKeyboardFocus == true")
        for _ in 0..<3 {
            dismissSavePasswordPrompt()
            field.tap()
            let expectation = XCTNSPredicateExpectation(predicate: focused, object: field)
            if XCTWaiter().wait(for: [expectation], timeout: 2) == .completed { break }
        }
        field.typeText(text)
    }

    /// The keyboard can cover the main button, so dismiss it with Return first.
    /// Return also submits the form; the app ignores the second submit while one is running.
    @MainActor
    private func submit(_ app: XCUIApplication) {
        let button = app.buttons["auth.submit"]
        if app.keyboards.firstMatch.exists && !button.isHittable {
            app.typeText("\n")
        } else {
            button.tap()
        }
    }

    /// Signed in = the login screen is gone and the app's navigation (tab bar or sidebar) is showing.
    @MainActor
    private func waitForSignedIn(_ app: XCUIApplication) throws {
        let unreachable = app.descendants(matching: .any)
            .matching(NSPredicate(format: "label CONTAINS %@", "Can't reach")).firstMatch
        let deadline = Date().addingTimeInterval(40)
        while Date() < deadline {
            let navigationShowing = app.tabBars.firstMatch.exists || sidebarSettingsButton(app).exists
            if navigationShowing && !app.buttons["auth.submit"].exists {
                dismissSavePasswordPrompt(timeout: 3)
                return
            }
            if unreachable.exists { throw XCTSkip("MoneyMate backend is not running on 127.0.0.1:8080") }
            RunLoop.current.run(until: Date().addingTimeInterval(0.25))
        }
        XCTFail("Did not reach the signed-in app")
    }

    /// Sidebar row (iPad); its accessibility label also includes the SF Symbol's name.
    @MainActor
    private func sidebarSettingsButton(_ app: XCUIApplication) -> XCUIElement {
        app.buttons.matching(NSPredicate(format: "label CONTAINS %@", "Settings")).firstMatch
    }

    @MainActor
    private func openSettings(_ app: XCUIApplication) {
        let weeklySummary = app.switches["Weekly summary"]
        // Retried because a tap can be dropped while the tab bar is still animating in,
        // or swallowed by the system's "Save Password?" sheet.
        for _ in 0..<5 where !weeklySummary.exists {
            if dismissSavePasswordPrompt() { continue }
            if app.tabBars.firstMatch.exists {
                // iPhone: 7 sections don't fit, so Settings lives in the list under "More".
                let settingsTab = app.tabBars.buttons["Settings"]
                let settingsRow = app.staticTexts["Settings"].firstMatch
                if settingsTab.exists {
                    settingsTab.tap()
                } else if settingsRow.exists {
                    settingsRow.tap()
                } else {
                    app.tabBars.buttons["More"].tap()
                }
            } else {
                sidebarSettingsButton(app).tap()
            }
            _ = weeklySummary.waitForExistence(timeout: 2)
        }
        XCTAssertTrue(weeklySummary.waitForExistence(timeout: 5))
    }

    @MainActor
    private func signOut(_ app: XCUIApplication) {
        let signOutButton = app.buttons["Sign out"]
        XCTAssertTrue(signOutButton.waitForExistence(timeout: 5))
        for _ in 0..<3 {
            scrollUntilHittable(signOutButton, in: app)
            signOutButton.tap()
            if app.buttons["auth.submit"].waitForExistence(timeout: 3) { return }
        }
        XCTFail("Did not return to the login screen")
    }

    @MainActor
    private func scrollUntilHittable(_ element: XCUIElement, in app: XCUIApplication) {
        for _ in 0..<6 where !element.isHittable {
            if !dismissSavePasswordPrompt() { app.swipeUp() }
        }
    }

    /// After a sign-in iOS may offer to save the password. That sheet belongs to the system,
    /// shows up a few seconds late, and blocks taps and typing until it is dismissed.
    /// The launch argument above normally prevents it; this is the safety net.
    @MainActor
    @discardableResult
    private func dismissSavePasswordPrompt(timeout: TimeInterval = 0) -> Bool {
        let notNow = XCUIApplication(bundleIdentifier: "com.apple.springboard").buttons["Not Now"]
        guard timeout > 0 ? notNow.waitForExistence(timeout: timeout) : notNow.exists else { return false }
        notNow.tap()
        return true
    }

    /// The Keychain survives reinstalls on the simulator, so a previous run may still be signed in.
    @MainActor
    private func signOutIfNeeded(_ app: XCUIApplication) {
        if app.buttons["auth.submit"].waitForExistence(timeout: 5) { return }
        if app.buttons["Sign Out"].exists {
            app.buttons["Sign Out"].tap()   // "Can't connect" screen
        } else {
            openSettings(app)
            signOut(app)
        }
        XCTAssertTrue(app.buttons["auth.submit"].waitForExistence(timeout: 5))
    }
}
