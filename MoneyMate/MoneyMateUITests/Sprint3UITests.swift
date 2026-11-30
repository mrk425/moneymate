//
//  Sprint3UITests.swift
//  MoneyMateUITests
//
//  Drives the Sprint 3 screens against a running backend: budgets (#8), recurring (#10),
//  savings goals (#12), the month-end report (#23) and spending by category (#26).
//  Receipts (#17) need the system photo/file pickers, so LiveSprint3Tests covers them instead.
//  Accounts and seed data are created over HTTP to keep each test short.
//

import XCTest

extension BackendIntegrationUITests {

    @MainActor
    func testWeeklyBudgetShowsThisWeeksSpendingThenDeletes() async throws {
        let (email, password) = try await freshAccount("Budget")
        let account = try await apiLogIn(email: email, password: password)
        // A dining bill due today posts at once and counts toward a dining limit without a link.
        _ = try await api("POST", "/recurring-expenses",
                          ["title": "Meal plan", "category": "dining", "amount_cents": 1500,
                           "frequency": "monthly", "start_date": utcToday()], token: account.token)

        let app = launchSignedIn(email: email, password: password)
        openSection("Budgets", until: app.staticTexts["Set weekly or monthly limits and see how much is left"], in: app)
        tapButton("Add Budget", in: app)

        type("Week plan", into: app.textFields["Name (e.g. Fall term)"])
        app.buttons["Weekly"].tap()
        type("60", into: app.textFields["budget.amount.dining"])
        let other = app.textFields["budget.amount.other"]
        scrollUntilHittable(other, in: app)
        type("20", into: other)
        app.navigationBars.buttons["Save"].tap()

        XCTAssertTrue(element(containing: "$65.00 left", in: app).waitForExistence(timeout: 15),
                      "The weekly card should show $15 of $80 spent")
        XCTAssertTrue(element(containing: "This week ·", in: app).exists)
        XCTAssertTrue(element(containing: "$15.00 / $60.00", in: app).exists, "Dining row")

        app.buttons["budget.edit.Week plan"].tap()
        let delete = app.buttons["Delete Budget"]
        scrollUntilHittable(delete, in: app)
        delete.tap()
        confirm("Delete", in: app)
        XCTAssertTrue(element(containing: "No budgets yet", in: app).waitForExistence(timeout: 15))
    }

    @MainActor
    func testRegisterRecurringBillAndSeeItPostedToTransactions() async throws {
        let (email, password) = try await freshAccount("Bills")
        let app = launchSignedIn(email: email, password: password)
        openSection("Recurring", until: app.staticTexts["Rent, bills and subscriptions you pay on a schedule"], in: app)
        tapButton("Add", in: app)

        type("Streaming", into: app.textFields["Title (e.g. Rent)"])
        type("16.99", into: app.textFields["Amount"])
        app.navigationBars.buttons["Save"].tap()

        XCTAssertTrue(element(containing: "Streaming", in: app).waitForExistence(timeout: 15))
        XCTAssertTrue(element(containing: "Monthly · Next due", in: app).exists)

        // Due today, so the backend has already added it as a transaction.
        // Rows are buttons, so the title is part of the row's label rather than its own text.
        openSection("Transactions", until: app.staticTexts["Track and manage all your income and expenses"], in: app)
        XCTAssertTrue(element(containing: "Streaming", in: app).waitForExistence(timeout: 15))
    }

    @MainActor
    func testCreateSavingsGoalThenDeleteIt() async throws {
        let (email, password) = try await freshAccount("Goals")
        let app = launchSignedIn(email: email, password: password)
        openSection("Goals", until: app.staticTexts["Save toward a laptop, a trip or an emergency fund"], in: app)
        XCTAssertTrue(element(containing: "No savings goals yet", in: app).waitForExistence(timeout: 15))
        tapButton("Add Goal", in: app)

        type("Laptop", into: app.textFields["What are you saving for?"])
        type("1500", into: app.textFields["Target amount"])
        app.navigationBars.buttons["Save"].tap()

        let card = element(containing: "of $1,500.00", in: app)
        XCTAssertTrue(card.waitForExistence(timeout: 15))
        XCTAssertTrue(element(containing: "a week to reach it on time", in: app).exists)
        XCTAssertTrue(element(containing: "days left", in: app).exists)

        card.tap()
        XCTAssertTrue(app.staticTexts["Still to save"].waitForExistence(timeout: 5))
        let delete = app.buttons["Delete Goal"]
        scrollUntilHittable(delete, in: app)
        delete.tap()
        confirm("Delete", in: app)
        XCTAssertTrue(element(containing: "No savings goals yet", in: app).waitForExistence(timeout: 15))
    }

    @MainActor
    func testReportsShowTheMonthAndSpendingForAnyRange() async throws {
        let (email, password) = try await freshAccount("Reports")
        let account = try await apiLogIn(email: email, password: password)
        let today = localToday()
        for (title, category, cents, date, type) in [("Pay", "income", 100000, today, "income"),
                                                     ("Groceries", "groceries", 3000, today, "expense"),
                                                     ("Earlier", "dining", 1000, "\(today.prefix(4))-01-15", "expense")] {
            _ = try await api("POST", "/personal-expenses",
                              ["title": title, "category": category, "amount_cents": cents, "date": date, "type": type],
                              token: account.token)
        }

        let app = launchSignedIn(email: email, password: password)
        openSection("Reports", until: app.staticTexts["Look back on your month"], in: app)
        // Month-end report (#23).
        XCTAssertTrue(element(containing: "$1,000.00", in: app).waitForExistence(timeout: 15), "Income")
        XCTAssertTrue(element(containing: "$970.00", in: app).exists, "Net")

        // Spending by category (#26), this month then this year.
        let total = app.staticTexts["spending.total"]
        scrollUntilHittable(total, in: app)
        XCTAssertTrue(total.waitForExistence(timeout: 15))
        XCTAssertEqual(total.label, "$30.00")

        // In January the earlier entry falls in this month too, so the totals wouldn't differ.
        guard !today.dropFirst(5).hasPrefix("01") else { return }
        let range = app.buttons["spending.range"]
        scrollUntilHittable(range, in: app)
        range.tap()
        app.buttons["This year"].tap()
        XCTAssertTrue(waitForLabel(total, "$40.00"), "This year includes the January entry")
    }

    /// Custom split autofill: with $30 typed for one of four people, the other three get
    /// (100 - 30) / 3 each without typing anything, and that is what the backend records.
    @MainActor
    func testCustomSplitFillsInTheRestEqually() async throws {
        let suffix = "\(Int(Date().timeIntervalSince1970))"
        let password = "correct horse battery"
        let ownerEmail = "splitter\(suffix)@example.com"
        let groupName = "Split \(suffix)"
        let owner = try await apiRegister(name: "Splitter \(suffix)", email: ownerEmail, password: password)
        let group = try await api("POST", "/groups", ["name": groupName], token: owner.token)
        let groupId = try XCTUnwrap(group["id"] as? Int)
        var friends: [APIAccount] = []
        for name in ["Bea", "Cam", "Dev"] {
            let email = "\(name.lowercased())\(suffix)@example.com"
            friends.append(try await apiRegister(name: "\(name) \(suffix)", email: email, password: password))
            _ = try await api("POST", "/groups/\(groupId)/members", ["email": email], token: owner.token)
        }

        let app = launchSignedIn(email: ownerEmail, password: password)
        openGroups(app)
        openGroup(app, named: groupName, memberCount: 4)
        tapButton("Add Expense", in: app)
        type("Groceries", into: app.textFields["Title"])
        type("100", into: app.textFields["Amount"])
        app.buttons["Custom"].tap()

        let mine = app.textFields["split.amount.\(owner.id)"]
        XCTAssertTrue(mine.waitForExistence(timeout: 5))
        XCTAssertEqual(mine.placeholderValue, "25.00", "Nothing typed yet: an equal quarter each")
        type("30", into: mine)
        let others = friends.map { app.textFields["split.amount.\($0.id)"] }
        XCTAssertEqual(others.map(\.placeholderValue), ["23.34", "23.33", "23.33"])
        app.buttons["Save"].tap()
        XCTAssertTrue(element(containing: "Groceries", in: app).waitForExistence(timeout: 15))

        let expenses = try await api("GET", "/groups/\(groupId)/expenses", nil, token: owner.token)
        let expense = try XCTUnwrap((expenses["items"] as? [[String: Any]])?.first)
        let splits = try XCTUnwrap(expense["splits"] as? [[String: Any]])
        let shares = Dictionary(uniqueKeysWithValues: splits.compactMap { split -> (Int, Int)? in
            guard let id = split["user_id"] as? Int, let cents = split["share_amount_cents"] as? Int else { return nil }
            return (id, cents)
        })
        XCTAssertEqual(shares, [owner.id: 3000, friends[0].id: 2334, friends[1].id: 2333, friends[2].id: 2333])
    }

    /// Selecting another payer preserves the creator's identity and custom split, and gives
    /// editing access to the saved payer rather than the person who entered the expense.
    @MainActor
    func testRecordExpensePaidByAnotherMember() async throws {
        let suffix = UUID().uuidString.prefix(8).lowercased()
        let password = "correct horse battery"
        let ownerEmail = "recorder\(suffix)@example.com"
        let friendEmail = "paidfriend\(suffix)@example.com"
        let friendName = "Friend \(suffix)"
        let groupName = "Payer \(suffix)"
        let owner = try await apiRegister(name: "Recorder \(suffix)", email: ownerEmail, password: password)
        let friend = try await apiRegister(name: friendName, email: friendEmail, password: password)
        let group = try await api("POST", "/groups", ["name": groupName], token: owner.token)
        let groupId = try XCTUnwrap(group["id"] as? Int)
        _ = try await api("POST", "/groups/\(groupId)/members", ["email": friendEmail], token: owner.token)

        let app = launchSignedIn(email: ownerEmail, password: password)
        openGroups(app)
        openGroup(app, named: groupName, memberCount: 2)
        tapButton("Add Expense", in: app)
        let payer = app.buttons["expense.payer"]
        XCTAssertTrue(payer.waitForExistence(timeout: 5))
        XCTAssertTrue(payer.label.contains("You"))
        type("Friend paid lunch", into: app.textFields["Title"])
        type("30", into: app.textFields["Amount"])
        app.buttons["Custom"].tap()
        let mine = app.textFields["split.amount.\(owner.id)"]
        let theirs = app.textFields["split.amount.\(friend.id)"]
        type("10", into: mine)
        XCTAssertEqual(theirs.placeholderValue, "20.00")

        scrollUntilHittable(payer, in: app)
        payer.tap()
        let choice = app.buttons["expense.payer.\(friend.id)"]
        XCTAssertTrue(choice.waitForExistence(timeout: 5))
        choice.tap()
        XCTAssertTrue(payer.label.contains(friendName))
        XCTAssertEqual(mine.label, "You")
        XCTAssertEqual(mine.value as? String, "10")
        XCTAssertEqual(theirs.placeholderValue, "20.00")
        app.buttons["Save"].tap()
        XCTAssertTrue(element(containing: "Friend paid lunch", in: app).waitForExistence(timeout: 15))
        XCTAssertTrue(element(containing: "\(friendName) paid", in: app).exists)

        let listed = try await api("GET", "/groups/\(groupId)/expenses", nil, token: owner.token)
        let saved = try XCTUnwrap((listed["items"] as? [[String: Any]])?.first)
        XCTAssertEqual(saved["paid_by_user_id"] as? Int, friend.id)
        let splits = try XCTUnwrap(saved["splits"] as? [[String: Any]])
        XCTAssertEqual(splits.compactMap { $0["share_amount_cents"] as? Int }.sorted(), [1000, 2000])
        element(containing: "Friend paid lunch", in: app).tap()
        XCTAssertTrue(app.buttons["Done"].waitForExistence(timeout: 5))
        XCTAssertFalse(app.buttons["Edit"].exists)
        app.buttons["Done"].tap()
        tapButton("Add Expense", in: app)
        XCTAssertTrue(payer.waitForExistence(timeout: 5))
        XCTAssertTrue(payer.label.contains("You"), "Each new expense defaults to the signed-in user")
        app.buttons["Cancel"].tap()

        // The selected payer sees Edit, with the payer displayed read-only in that form.
        let payerApp = launchSignedIn(email: friendEmail, password: password)
        openGroups(payerApp)
        openGroup(payerApp, named: groupName, memberCount: 2)
        element(containing: "Friend paid lunch", in: payerApp).tap()
        tapButton("Edit", in: payerApp)
        XCTAssertTrue(payerApp.navigationBars["Edit Expense"].waitForExistence(timeout: 5))
        XCTAssertFalse(payerApp.buttons["expense.payer"].exists)
        XCTAssertTrue(payerApp.descendants(matching: .any)["expense.payer.readonly"].exists)
        payerApp.buttons["Cancel"].tap()
    }

    /// Story #9: a budget crossing 80% shows on the Dashboard bell; opening it and tapping the
    /// alert marks it read.
    @MainActor
    func testBudgetAlertShowsOnTheBellAndMarksRead() async throws {
        let (email, password) = try await freshAccount("Alerts")
        let account = try await apiLogIn(email: email, password: password)
        let budget = try await api("POST", "/budgets",
                                   ["name": "Food", "frequency": "monthly",
                                    "categories": [["category": "dining", "planned_amount_cents": 1000],
                                                   ["category": "other", "planned_amount_cents": 100000]]],
                                   token: account.token)
        let budgetId = try XCTUnwrap(budget["id"] as? Int)
        _ = try await api("POST", "/personal-expenses",
                          ["title": "Lunch", "category": "dining", "amount_cents": 900, "date": utcToday(),
                           "budget_id": budgetId], token: account.token)

        let app = launchSignedIn(email: email, password: password)
        let bell = app.buttons["notifications.bell"]
        XCTAssertTrue(bell.waitForExistence(timeout: 15))
        XCTAssertTrue(waitForLabel(bell, "Notifications, 1 unread"), "Unread count on the bell")
        // A tap can be swallowed by the system's late "Save Password?" sheet, so retry it.
        let list = app.navigationBars["Notifications"]
        for _ in 0..<4 where !list.exists {
            dismissSavePasswordPrompt(timeout: 1)
            if bell.isHittable { bell.tap() }
            _ = list.waitForExistence(timeout: 3)
        }
        XCTAssertTrue(list.exists, "The notifications list did not open")

        let alert = app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH %@", "notification.")).firstMatch
        XCTAssertTrue(alert.waitForExistence(timeout: 10))
        XCTAssertTrue(alert.label.hasPrefix("Budget at 80%"), alert.label)
        XCTAssertTrue(alert.label.hasSuffix("Unread"), alert.label)
        alert.tap()
        let read = XCTNSPredicateExpectation(predicate: NSPredicate(format: "NOT (label ENDSWITH %@)", "Unread"),
                                             object: alert)
        XCTAssertEqual(XCTWaiter().wait(for: [read], timeout: 10), .completed, "Tapping marks it read")
        app.navigationBars.buttons["Done"].tap()
        XCTAssertTrue(waitForLabel(bell, "Notifications"), "No unread alerts left")
    }

    /// Story #13: money added from the goal sheet updates its progress and shows in its history.
    @MainActor
    func testAddMoneyToASavingsGoal() async throws {
        let (email, password) = try await freshAccount("Saver")
        let account = try await apiLogIn(email: email, password: password)
        _ = try await api("POST", "/savings-goals",
                          ["name": "Bike", "target_amount_cents": 10000, "target_date": "2030-06-01"],
                          token: account.token)

        let app = launchSignedIn(email: email, password: password)
        openSection("Goals", until: app.staticTexts["Save toward a laptop, a trip or an emergency fund"], in: app)
        let card = element(containing: "of $100.00", in: app)
        XCTAssertTrue(card.waitForExistence(timeout: 15))
        card.tap()

        // Form rows below the fold aren't created until scrolled to.
        let amount = app.textFields["goal.contribution.amount"]
        XCTAssertTrue(app.staticTexts["Still to save"].waitForExistence(timeout: 10))
        scrollUntilHittable(amount, in: app)
        type("80", into: amount)
        let add = app.buttons["Add Money"]
        scrollUntilHittable(add, in: app)
        add.tap()

        // Progress at the top of the sheet updates straight from the server's answer.
        let remaining = element(containing: "Still to save, $20.00", in: app)
        XCTAssertTrue(remaining.waitForExistence(timeout: 15))
        let history = element(containing: "+$80.00", in: app)
        scrollUntilHittable(history, in: app)
        XCTAssertTrue(history.exists, "Contribution history")
        app.navigationBars.buttons["Cancel"].tap()
        XCTAssertTrue(element(containing: "80%", in: app).waitForExistence(timeout: 15), "Card shows the new progress")
    }

    /// Story #21: a settlement shows in the group's Payment History, and its proof can be opened.
    @MainActor
    func testPaymentHistoryShowsTheSettlementAndItsProof() async throws {
        let suffix = "\(Int(Date().timeIntervalSince1970))"
        let password = "correct horse battery"
        let ownerEmail = "historian\(suffix)@example.com"
        let groupName = "History \(suffix)"
        let owner = try await apiRegister(name: "Historian \(suffix)", email: ownerEmail, password: password)
        let friendEmail = "payer\(suffix)@example.com"
        let friend = try await apiRegister(name: "Payer \(suffix)", email: friendEmail, password: password)
        let group = try await api("POST", "/groups", ["name": groupName], token: owner.token)
        let groupId = try XCTUnwrap(group["id"] as? Int)
        _ = try await api("POST", "/groups/\(groupId)/members", ["email": friendEmail], token: owner.token)
        _ = try await api("POST", "/groups/\(groupId)/expenses",
                          ["title": "Rent", "amount_cents": 2000, "paid_by_user_id": owner.id,
                           "splits": [["user_id": owner.id, "share_amount_cents": 1000],
                                      ["user_id": friend.id, "share_amount_cents": 1000]]], token: owner.token)
        let settlement = try await api("POST", "/groups/\(groupId)/settlements",
                                       ["from_user_id": friend.id, "to_user_id": owner.id, "amount_cents": 1000],
                                       token: friend.token)
        let settlementId = try XCTUnwrap(settlement["id"] as? Int)
        try await uploadPNG(to: "/groups/\(groupId)/settlements/\(settlementId)/proof", token: friend.token)

        let app = launchSignedIn(email: ownerEmail, password: password)
        openGroups(app)
        openGroup(app, named: groupName, memberCount: 2)
        let row = element(containing: "Payer \(suffix) paid you", in: app)
        scrollUntilHittable(row, in: app)
        XCTAssertTrue(row.waitForExistence(timeout: 15))
        XCTAssertTrue(element(containing: "Proof attached", in: app).exists)
        row.tap()

        XCTAssertTrue(app.buttons["View Proof"].waitForExistence(timeout: 10))
        XCTAssertFalse(app.buttons["Add Photo"].exists, "Only the payer can attach proof")
        XCTAssertTrue(element(containing: "$10.00", in: app).exists)
        app.buttons["View Proof"].tap()
        // Quick Look opens the downloaded image.
        XCTAssertTrue(app.otherElements["QLPreviewControllerView"].waitForExistence(timeout: 10)
                      || app.navigationBars.buttons["Done"].waitForExistence(timeout: 5))
    }

    // MARK: - Manage categories and the Transactions filter button

    @MainActor
    func testAddACategoryAndSeeItOnATransaction() async throws {
        let (email, password) = try await freshAccount("Category")
        let account = try await apiLogIn(email: email, password: password)
        let app = launchSignedIn(email: email, password: password)
        openSettings(app)
        let manage = app.buttons["Manage categories"]
        scrollUntilHittable(manage, in: app)
        manage.tap()

        tapButton("Add category", in: app)
        type("Coffee", into: app.textFields["Name (e.g. Coffee)"])
        app.buttons["Teal"].tap()
        app.navigationBars.buttons["Save"].tap()
        XCTAssertTrue(app.buttons.matching(NSPredicate(format: "label CONTAINS %@", "Coffee")).firstMatch
            .waitForExistence(timeout: 15), "The new category should be listed")

        // An entry in the new category shows its name in Transactions.
        let categories = try await api("GET", "/categories", nil, token: account.token)
        let items = try XCTUnwrap(categories["items"] as? [[String: Any]])
        let key = try XCTUnwrap(items.first?["key"] as? String)
        _ = try await api("POST", "/personal-expenses",
                          ["title": "Flat white", "category": key, "amount_cents": 475, "date": localToday()],
                          token: account.token)
        app.navigationBars.buttons["Done"].tap()
        openSection("Transactions", until: app.staticTexts["Track and manage all your income and expenses"], in: app)
        app.swipeDown()  // pull to refresh, in case the list loaded before the entry was added
        let row = element(containing: "Flat white", in: app)
        XCTAssertTrue(row.waitForExistence(timeout: 15))
        XCTAssertTrue(row.label.contains("Coffee"), "Row should name the custom category: \(row.label)")
    }

    @MainActor
    func testFilterTransactionsByCategoryThenClear() async throws {
        let (email, password) = try await freshAccount("Filter")
        let account = try await apiLogIn(email: email, password: password)
        for (title, category, cents) in [("Lunch out", "dining", 1250), ("Monthly rent", "housing", 90000)] {
            _ = try await api("POST", "/personal-expenses",
                              ["title": title, "category": category, "amount_cents": cents, "date": localToday()],
                              token: account.token)
        }
        let app = launchSignedIn(email: email, password: password)
        openSection("Transactions", until: app.staticTexts["Track and manage all your income and expenses"], in: app)
        XCTAssertTrue(element(containing: "Monthly rent", in: app).waitForExistence(timeout: 15))

        app.buttons["Filters"].tap()
        let picker = app.buttons.matching(NSPredicate(format: "label CONTAINS %@", "Any category")).firstMatch
        XCTAssertTrue(picker.waitForExistence(timeout: 5))
        picker.tap()
        let dining = app.buttons["Dining"]
        XCTAssertTrue(dining.waitForExistence(timeout: 5))
        dining.tap()
        app.navigationBars.buttons["Apply"].tap()

        XCTAssertTrue(element(containing: "Lunch out", in: app).waitForExistence(timeout: 15))
        let rent = element(containing: "Monthly rent", in: app)
        XCTAssertTrue(waitForAbsence(rent), "Rent isn't dining, so it should be filtered out")
        XCTAssertEqual(app.buttons["Filters"].value as? String, "1 on")

        app.buttons["Clear filters"].tap()
        XCTAssertTrue(rent.waitForExistence(timeout: 15), "Clearing the filters brings every entry back")
    }

    // MARK: - Helpers

    @MainActor
    private func freshAccount(_ name: String) async throws -> (String, String) {
        let suffix = "\(Int(Date().timeIntervalSince1970))\(Int.random(in: 100...999))"
        let email = "\(name.lowercased())\(suffix)@example.com"
        let password = "correct horse battery"
        _ = try await apiRegister(name: "\(name) Tester", email: email, password: password)
        return (email, password)
    }

    @MainActor
    private func apiLogIn(email: String, password: String) async throws -> APIAccount {
        let body = try await api("POST", "/auth/login", ["email": email, "password": password])
        let user = try XCTUnwrap(body["user"] as? [String: Any])
        return APIAccount(id: try XCTUnwrap(user["id"] as? Int), token: try XCTUnwrap(body["token"] as? String))
    }

    @MainActor
    private func launchSignedIn(email: String, password: String) -> XCUIApplication {
        let app = XCUIApplication()
        app.launchArguments = ["-UITestsDisablePasswordAutoFill"]
        app.launch()
        signOutIfNeeded(app)
        logIn(app, email: email, password: password)
        do { try waitForSignedIn(app) } catch { XCTFail("\(error)") }
        return app
    }

    /// Opens a section from the tab bar (or its More list) on iPhone, or the sidebar on iPad.
    @MainActor
    private func openSection(_ title: String, until marker: XCUIElement, in app: XCUIApplication) {
        for _ in 0..<6 where !marker.exists {
            if dismissSavePasswordPrompt() { continue }
            if app.tabBars.firstMatch.exists {
                let tab = app.tabBars.buttons[title]
                let moreRow = app.cells.staticTexts[title]
                // Something on top (the late "Save Password?" sheet) makes rows unhittable.
                if tab.exists {
                    if tab.isHittable { tab.tap() } else { dismissSavePasswordPrompt(timeout: 2) }
                } else if moreRow.exists {
                    if moreRow.isHittable { moreRow.tap() } else { dismissSavePasswordPrompt(timeout: 2) }
                } else {
                    app.tabBars.buttons["More"].tap()
                }
            } else {
                app.buttons.matching(NSPredicate(format: "label CONTAINS %@", title)).firstMatch.tap()
            }
            _ = marker.waitForExistence(timeout: 2)
        }
        XCTAssertTrue(marker.waitForExistence(timeout: 5), "\(title) did not open")
    }

    /// Uploads a tiny PNG as the single `file` part the receipt and proof routes expect.
    @MainActor
    private func uploadPNG(to path: String, token: String) async throws {
        let boundary = UUID().uuidString
        var body = Data("--\(boundary)\r\nContent-Disposition: form-data; name=\"file\"; filename=\"proof.png\"\r\n".utf8)
        body += Data("Content-Type: image/png\r\n\r\n".utf8)
        body += Data([0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A]) + Data(repeating: 9, count: 256)
        body += Data("\r\n--\(boundary)--\r\n".utf8)
        var request = URLRequest(url: URL(string: "http://127.0.0.1:8080/api/v1" + path)!)
        request.httpMethod = "POST"
        request.setValue("Bearer \(token)", forHTTPHeaderField: "Authorization")
        request.setValue("multipart/form-data; boundary=\(boundary)", forHTTPHeaderField: "Content-Type")
        request.httpBody = body
        let (data, response) = try await URLSession.shared.data(for: request)
        XCTAssertEqual((response as? HTTPURLResponse)?.statusCode, 201, String(decoding: data, as: UTF8.self))
    }

    @MainActor
    private func element(containing text: String, in app: XCUIApplication) -> XCUIElement {
        app.descendants(matching: .any).matching(NSPredicate(format: "label CONTAINS %@", text)).firstMatch
    }

    @MainActor
    private func confirm(_ label: String, in app: XCUIApplication) {
        // The confirmation dialog's button; the sheet's own "Delete …" button has a longer label.
        let button = app.buttons.matching(NSPredicate(format: "label == %@", label)).firstMatch
        XCTAssertTrue(button.waitForExistence(timeout: 5))
        button.tap()
    }

    @MainActor
    private func waitForLabel(_ element: XCUIElement, _ label: String) -> Bool {
        let expectation = XCTNSPredicateExpectation(predicate: NSPredicate(format: "label == %@", label), object: element)
        return XCTWaiter().wait(for: [expectation], timeout: 15) == .completed
    }

    @MainActor
    private func waitForAbsence(_ element: XCUIElement) -> Bool {
        let expectation = XCTNSPredicateExpectation(predicate: NSPredicate(format: "exists == false"), object: element)
        return XCTWaiter().wait(for: [expectation], timeout: 15) == .completed
    }

    /// The backend's "today" is UTC; recurring bills post when due on that day.
    private func utcToday() -> String { day(in: TimeZone(identifier: "UTC")!) }

    /// The app builds its month and date ranges in the device's time zone.
    private func localToday() -> String { day(in: .current) }

    private func day(in zone: TimeZone) -> String {
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US_POSIX")
        formatter.timeZone = zone
        formatter.dateFormat = "yyyy-MM-dd"
        return formatter.string(from: .now)
    }
}
