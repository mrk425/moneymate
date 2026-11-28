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

    /// One member logs a shared expense, the other sees what they owe and settles it.
    @MainActor
    func testGroupExpenseAndSettleUpBetweenTwoMembers() throws {
        let app = XCUIApplication()
        app.launchArguments = ["-UITestsDisablePasswordAutoFill"]
        app.launch()
        signOutIfNeeded(app)

        let suffix = String(Int(Date().timeIntervalSince1970))
        let password = "correct horse battery"
        let ownerEmail = "owner\(suffix)@example.com"
        let friendEmail = "friend\(suffix)@example.com"
        let groupName = "Trip \(suffix)"

        // The friend needs an account before they can be added to a group.
        register(app, name: "Friend \(suffix)", email: friendEmail, password: password)
        try waitForSignedIn(app)
        openSettings(app)
        signOut(app)

        register(app, name: "Owner \(suffix)", email: ownerEmail, password: password)
        try waitForSignedIn(app)

        // Create the group and add the friend by email.
        openGroups(app)
        tapButton("New Group", in: app)
        type(groupName, into: app.textFields["Group name"])
        app.buttons["Create"].tap()
        let groupRow = app.staticTexts[groupName]
        XCTAssertTrue(groupRow.waitForExistence(timeout: 15))
        groupRow.tap()

        tapButton("Add Member", in: app)
        type(friendEmail, into: app.textFields["Email or username"])
        app.buttons["Add"].tap()
        XCTAssertTrue(app.staticTexts["2 members"].waitForExistence(timeout: 15))

        // A $30 expense split equally: the friend owes half.
        tapButton("Add Expense", in: app)
        type("Dinner", into: app.textFields["Title"])
        type("30", into: app.textFields["Amount"])
        app.buttons["Save"].tap()
        XCTAssertTrue(app.staticTexts["Dinner"].waitForExistence(timeout: 15))
        XCTAssertTrue(app.staticTexts["You get back $15.00"].waitForExistence(timeout: 5))
        XCTAssertTrue(app.staticTexts["Owes $15.00"].exists)

        // Switch to the friend, who sees the debt and records paying it.
        app.navigationBars.buttons.firstMatch.tap()
        openSettings(app)
        signOut(app)
        logIn(app, email: friendEmail, password: password)
        try waitForSignedIn(app)

        openGroups(app)
        XCTAssertTrue(app.staticTexts["You owe $15.00"].waitForExistence(timeout: 15))
        groupRow.tap()
        tapButton("Settle Up", in: app)
        XCTAssertEqual(app.textFields["Amount"].value as? String, "15.00")
        app.buttons["Record"].tap()
        let settled = app.staticTexts.matching(NSPredicate(format: "label == %@", "Settled up"))
        XCTAssertTrue(settled.firstMatch.waitForExistence(timeout: 15))
        XCTAssertEqual(settled.count, 2)
    }

    /// Story #19: while the owner has the group open, the other member logs expenses from
    /// "another device" (this test talking to the backend directly). The owner's balances must
    /// update within 2 seconds without pulling to refresh.
    @MainActor
    func testGroupBalancesUpdateWhenAnotherMemberAddsAnExpense() async throws {
        let suffix = String(Int(Date().timeIntervalSince1970))
        let password = "correct horse battery"
        let ownerEmail = "syncowner\(suffix)@example.com"
        let groupName = "Live \(suffix)"

        let owner = try await apiRegister(name: "Owner \(suffix)", email: ownerEmail, password: password)
        let friend = try await apiRegister(name: "Friend \(suffix)", email: "syncfriend\(suffix)@example.com",
                                           password: password)
        let group = try await api("POST", "/groups", ["name": groupName], token: owner.token)
        let groupId = try XCTUnwrap(group["id"] as? Int)
        _ = try await api("POST", "/groups/\(groupId)/members",
                          ["email": "syncfriend\(suffix)@example.com"], token: owner.token)

        let app = XCUIApplication()
        app.launchArguments = ["-UITestsDisablePasswordAutoFill"]
        app.launch()
        signOutIfNeeded(app)
        logIn(app, email: ownerEmail, password: password)
        try waitForSignedIn(app)
        openGroups(app)
        openGroup(app, named: groupName, memberCount: 2)

        // The friend pays $30 for both of them: the owner now owes $15.
        try await friendPays(cents: 3000, title: "Groceries", sharedWith: owner.id, friend: friend, groupId: groupId,
                             ownerShare: 1500)
        XCTAssertTrue(app.staticTexts["Groceries"].waitForExistence(timeout: 2), "Expense did not appear within 2s")
        XCTAssertTrue(app.staticTexts["You owe $15.00"].waitForExistence(timeout: 2), "Balance did not update within 2s")

        // A second change keeps arriving too: $10 entirely for the owner, so $25 owed.
        try await friendPays(cents: 1000, title: "Taxi", sharedWith: owner.id, friend: friend, groupId: groupId,
                             ownerShare: 1000)
        XCTAssertTrue(app.staticTexts["You owe $25.00"].waitForExistence(timeout: 2), "Balance did not update within 2s")
    }

    /// Story #20: Alice pays $20 for Bob, Bob pays $20 for Carol. Settling pair by pair would take
    /// two payments; the plan needs one, Carol pays Alice. Carol settles it from the suggestion.
    @MainActor
    func testSuggestedPaymentSettlesTheGroupInOnePayment() async throws {
        let suffix = String(Int(Date().timeIntervalSince1970))
        let password = "correct horse battery"
        let carolEmail = "carol\(suffix)@example.com"
        let groupName = "Plan \(suffix)"

        let alice = try await apiRegister(name: "Alice \(suffix)", email: "alice\(suffix)@example.com",
                                          password: password)
        let bob = try await apiRegister(name: "Bob \(suffix)", email: "bob\(suffix)@example.com", password: password)
        let carol = try await apiRegister(name: "Carol \(suffix)", email: carolEmail, password: password)
        let group = try await api("POST", "/groups", ["name": groupName], token: alice.token)
        let groupId = try XCTUnwrap(group["id"] as? Int)
        for email in ["bob\(suffix)@example.com", carolEmail] {
            _ = try await api("POST", "/groups/\(groupId)/members", ["email": email], token: alice.token)
        }
        _ = try await api("POST", "/groups/\(groupId)/expenses",
                          ["title": "Tickets", "amount_cents": 2000, "paid_by_user_id": alice.id,
                           "splits": [["user_id": bob.id, "share_amount_cents": 2000]]], token: alice.token)
        _ = try await api("POST", "/groups/\(groupId)/expenses",
                          ["title": "Snacks", "amount_cents": 2000, "paid_by_user_id": bob.id,
                           "splits": [["user_id": carol.id, "share_amount_cents": 2000]]], token: bob.token)

        let app = XCUIApplication()
        app.launchArguments = ["-UITestsDisablePasswordAutoFill"]
        app.launch()
        signOutIfNeeded(app)
        logIn(app, email: carolEmail, password: password)
        try waitForSignedIn(app)
        openGroups(app)
        openGroup(app, named: groupName, memberCount: 3)

        // One payment instead of two, and Bob (already even) isn't asked to pay anyone.
        let suggestion = app.staticTexts["You pay Alice \(suffix)"]
        XCTAssertTrue(suggestion.waitForExistence(timeout: 10))
        scrollUntilHittable(app.buttons["suggested.settle.\(alice.id)"], in: app)
        XCTAssertTrue(app.staticTexts["1 payment settles everyone up."].exists)
        XCTAssertFalse(app.staticTexts.matching(NSPredicate(format: "label BEGINSWITH %@", "Bob \(suffix) pays"))
            .firstMatch.exists)

        // Settle opens the form already filled in from the plan.
        let settle = app.buttons["suggested.settle.\(alice.id)"]
        XCTAssertTrue(settle.exists)
        settle.tap()
        let amount = app.textFields["Amount"]
        XCTAssertTrue(amount.waitForExistence(timeout: 5))
        XCTAssertEqual(amount.value as? String, "20.00")
        app.buttons["Record"].tap()

        let settledUp = app.staticTexts["Everyone is settled up."]
        XCTAssertTrue(settledUp.waitForExistence(timeout: 15))
        XCTAssertEqual(app.staticTexts.matching(NSPredicate(format: "label == %@", "Settled up")).count, 3)
    }

    /// Any member renames the group (and sees the others' renames), and can leave once even.
    /// Alice (in the app) owns the group, so leaving also hands ownership to Bob.
    @MainActor
    func testRenameGroupThenLeaveOnceSettled() async throws {
        let suffix = String(Int(Date().timeIntervalSince1970))
        let password = "correct horse battery"
        let aliceEmail = "renamer\(suffix)@example.com"
        let groupName = "Old \(suffix)"
        let newName = "Ski Trip \(suffix)"
        let bobsName = "Cabin \(suffix)"

        let alice = try await apiRegister(name: "Alice \(suffix)", email: aliceEmail, password: password)
        let bob = try await apiRegister(name: "Bob \(suffix)", email: "leavebob\(suffix)@example.com",
                                        password: password)
        let group = try await api("POST", "/groups", ["name": groupName], token: alice.token)
        let groupId = try XCTUnwrap(group["id"] as? Int)
        _ = try await api("POST", "/groups/\(groupId)/members", ["email": "leavebob\(suffix)@example.com"],
                          token: alice.token)
        // Bob pays $10 for Alice, so she owes him $10 and can't leave yet.
        _ = try await api("POST", "/groups/\(groupId)/expenses",
                          ["title": "Gas", "amount_cents": 1000, "paid_by_user_id": bob.id,
                           "splits": [["user_id": alice.id, "share_amount_cents": 1000]]], token: bob.token)

        let app = XCUIApplication()
        app.launchArguments = ["-UITestsDisablePasswordAutoFill"]
        app.launch()
        signOutIfNeeded(app)
        logIn(app, email: aliceEmail, password: password)
        try waitForSignedIn(app)
        openGroups(app)
        openGroup(app, named: groupName, memberCount: 2)

        // Rename from the options menu; the form starts with the current name.
        openGroupMenuItem("Rename Group", in: app)
        let nameField = app.textFields["Group name"]
        XCTAssertTrue(nameField.waitForExistence(timeout: 5))
        XCTAssertEqual(nameField.value as? String, groupName)
        nameField.coordinate(withNormalizedOffset: CGVector(dx: 0.95, dy: 0.5)).tap()  // cursor at the end
        nameField.typeText(String(repeating: XCUIKeyboardKey.delete.rawValue, count: groupName.count) + newName)
        app.buttons["Save"].tap()
        XCTAssertTrue(app.staticTexts[newName].waitForExistence(timeout: 10))

        // Bob renames it from his phone; Alice's open screen picks it up.
        _ = try await api("PATCH", "/groups/\(groupId)", ["name": bobsName], token: bob.token)
        XCTAssertTrue(app.staticTexts[bobsName].waitForExistence(timeout: 3), "Rename by another member not shown")

        // Owing money blocks leaving, with the reason.
        openGroupMenuItem("Leave Group", in: app)
        let blocked = app.alerts["You can't leave yet"]
        XCTAssertTrue(blocked.waitForExistence(timeout: 5))
        XCTAssertTrue(blocked.staticTexts.matching(NSPredicate(format: "label BEGINSWITH %@", "You owe $10.00"))
            .firstMatch.exists)
        blocked.buttons["OK"].tap()

        // Once she's paid Bob back, she can leave and the group drops off her list.
        _ = try await api("POST", "/groups/\(groupId)/settlements",
                          ["from_user_id": alice.id, "to_user_id": bob.id, "amount_cents": 1000], token: alice.token)
        XCTAssertTrue(app.staticTexts["Everyone is settled up."].waitForExistence(timeout: 5))
        openGroupMenuItem("Leave Group", in: app)
        let confirm = app.buttons.matching(NSPredicate(format: "label == %@", "Leave Group")).firstMatch
        XCTAssertTrue(confirm.waitForExistence(timeout: 5))
        confirm.tap()

        XCTAssertTrue(app.staticTexts["Split expenses and settle up"].waitForExistence(timeout: 10))
        let gone = XCTNSPredicateExpectation(predicate: NSPredicate(format: "exists == false"),
                                             object: app.staticTexts[bobsName])
        XCTAssertEqual(XCTWaiter().wait(for: [gone], timeout: 10), .completed, "Group still listed after leaving")

        // Bob is now the owner and the only member.
        let detail = try await api("GET", "/groups/\(groupId)", nil, token: bob.token)
        XCTAssertEqual(detail["created_by_user_id"] as? Int, bob.id)
        XCTAssertEqual((detail["members"] as? [Any])?.count, 1)
    }

    // MARK: - Backend helpers (the "other member" in the live-update test)

    struct APIAccount {
        let id: Int
        let token: String
    }

    @MainActor
    func friendPays(cents: Int, title: String, sharedWith ownerId: Int, friend: APIAccount, groupId: Int,
                            ownerShare: Int) async throws {
        var splits = [["user_id": ownerId, "share_amount_cents": ownerShare]]
        if cents > ownerShare {
            splits.append(["user_id": friend.id, "share_amount_cents": cents - ownerShare])
        }
        _ = try await api("POST", "/groups/\(groupId)/expenses",
                          ["title": title, "amount_cents": cents, "paid_by_user_id": friend.id, "splits": splits],
                          token: friend.token)
    }

    @MainActor
    func apiRegister(name: String, email: String, password: String) async throws -> APIAccount {
        let body = try await api("POST", "/auth/register", ["name": name, "email": email, "password": password])
        let user = try XCTUnwrap(body["user"] as? [String: Any])
        return APIAccount(id: try XCTUnwrap(user["id"] as? Int), token: try XCTUnwrap(body["token"] as? String))
    }

    @MainActor
    func api(_ method: String, _ path: String, _ body: [String: Any]?, token: String? = nil) async throws
        -> [String: Any] {
        var request = URLRequest(url: URL(string: "http://127.0.0.1:8080/api/v1" + path)!)
        request.httpMethod = method
        if let token { request.setValue("Bearer \(token)", forHTTPHeaderField: "Authorization") }
        if let body {
            request.setValue("application/json", forHTTPHeaderField: "Content-Type")
            request.httpBody = try JSONSerialization.data(withJSONObject: body)
        }
        let data: Data
        let response: URLResponse
        do {
            (data, response) = try await URLSession.shared.data(for: request)
        } catch let error as URLError where error.code == .cannotConnectToHost {
            throw XCTSkip("MoneyMate backend is not running on 127.0.0.1:8080")
        }
        let status = (response as? HTTPURLResponse)?.statusCode ?? 0
        XCTAssertTrue((200..<300).contains(status),
                      "\(method) \(path) returned \(status): \(String(decoding: data, as: UTF8.self))")
        return (try? JSONSerialization.jsonObject(with: data)) as? [String: Any] ?? [:]
    }

    // MARK: - UI helpers

    @MainActor
    func register(_ app: XCUIApplication, name: String, email: String, password: String) {
        app.buttons["auth.mode.signUp"].tap()
        type(name, into: app.textFields["Your name"])
        type(email, into: app.textFields["you@queensu.ca"])
        type(password, into: app.secureTextFields["Password"])
        type(password, into: app.secureTextFields["Re-enter password"])
        submit(app)
    }

    @MainActor
    func logIn(_ app: XCUIApplication, email: String, password: String) {
        type(email, into: app.textFields["you@queensu.ca"])
        type(password, into: app.secureTextFields["Password"])
        submit(app)
    }

    @MainActor
    func tapButton(_ label: String, in app: XCUIApplication) {
        let predicate = NSPredicate(format: "label CONTAINS %@", label)
        let button = app.buttons.matching(predicate).firstMatch
        XCTAssertTrue(button.waitForExistence(timeout: 15), "No \(label) button")
        dismissSavePasswordPrompt()
        button.tap()
    }

    @MainActor
    func openGroups(_ app: XCUIApplication) {
        let header = app.staticTexts["Split expenses and settle up"]
        for _ in 0..<5 where !header.exists {
            if dismissSavePasswordPrompt() { continue }
            if app.tabBars.firstMatch.exists {
                app.tabBars.buttons["Groups"].tap()
            } else {
                app.buttons.matching(NSPredicate(format: "label CONTAINS %@", "Groups")).firstMatch.tap()
            }
            _ = header.waitForExistence(timeout: 2)
        }
        XCTAssertTrue(header.waitForExistence(timeout: 5))
    }

    /// Picks an item from the group screen's "…" menu.
    @MainActor
    func openGroupMenuItem(_ item: String, in app: XCUIApplication) {
        let menu = app.buttons["group.options"]
        XCTAssertTrue(menu.waitForExistence(timeout: 5))
        let button = app.buttons[item]
        for _ in 0..<3 where !button.exists {
            menu.tap()
            _ = button.waitForExistence(timeout: 3)
        }
        XCTAssertTrue(button.exists, "No \(item) in the group menu")
        button.tap()
    }

    /// From the Groups list, opens a group and waits for its screen.
    @MainActor
    func openGroup(_ app: XCUIApplication, named groupName: String, memberCount: Int) {
        let groupRow = app.staticTexts[groupName]
        XCTAssertTrue(groupRow.waitForExistence(timeout: 15))
        // A tap that lands while the list is still appearing can be dropped, so retry it.
        let members = app.staticTexts["\(memberCount) members"]
        for _ in 0..<3 where !members.exists {
            if groupRow.exists { groupRow.tap() }
            _ = members.waitForExistence(timeout: 5)
        }
        XCTAssertTrue(members.exists, "Group screen did not open")
    }

    @MainActor
    func type(_ text: String, into field: XCUIElement) {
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
    func submit(_ app: XCUIApplication) {
        let button = app.buttons["auth.submit"]
        if app.keyboards.firstMatch.exists && !button.isHittable {
            app.typeText("\n")
        } else {
            button.tap()
        }
    }

    /// Signed in = the login screen is gone and the app's navigation (tab bar or sidebar) is showing.
    @MainActor
    func waitForSignedIn(_ app: XCUIApplication) throws {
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
    func sidebarSettingsButton(_ app: XCUIApplication) -> XCUIElement {
        app.buttons.matching(NSPredicate(format: "label CONTAINS %@", "Settings")).firstMatch
    }

    @MainActor
    func openSettings(_ app: XCUIApplication) {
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
    func signOut(_ app: XCUIApplication) {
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
    func scrollUntilHittable(_ element: XCUIElement, in app: XCUIApplication) {
        for _ in 0..<6 where !element.isHittable {
            if !dismissSavePasswordPrompt() { app.swipeUp() }
        }
    }

    /// After a sign-in iOS may offer to save the password. That sheet belongs to the system,
    /// shows up a few seconds late, and blocks taps and typing until it is dismissed.
    /// The launch argument above normally prevents it; this is the safety net.
    @MainActor
    @discardableResult
    func dismissSavePasswordPrompt(timeout: TimeInterval = 0) -> Bool {
        // Usually over SpringBoard, but it can also be hosted inside the app's own window.
        let candidates = [XCUIApplication(bundleIdentifier: "com.apple.springboard").buttons["Not Now"],
                          XCUIApplication().buttons["Not Now"]]
        if timeout > 0 {
            let deadline = Date().addingTimeInterval(timeout)
            while Date() < deadline, !candidates.contains(where: \.exists) {
                RunLoop.current.run(until: Date().addingTimeInterval(0.25))
            }
        }
        guard let notNow = candidates.first(where: \.exists) else { return false }
        notNow.tap()
        return true
    }

    /// The Keychain survives reinstalls on the simulator, so a previous run may still be signed in.
    @MainActor
    func signOutIfNeeded(_ app: XCUIApplication) {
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
