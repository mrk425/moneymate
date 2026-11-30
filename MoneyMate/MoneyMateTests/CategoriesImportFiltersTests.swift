//
//  CategoriesImportFiltersTests.swift
//  MoneyMateTests
//
//  Manage categories, Import transactions (CSV) and the Transactions filter button.
//

import Foundation
import Testing
import XCTest
@testable import MoneyMate

@MainActor
struct CategoriesImportFiltersTests {
    private func category(_ id: Int64, _ name: String, icon: String = "cup.and.saucer.fill",
                          color: String = "teal") -> APICategory {
        APICategory(id: id, key: "custom_\(id)", name: name, icon: icon, color: color,
                    createdAt: "2026-11-30T00:00:00Z")
    }

    // These change the shared catalog without suspending, so no other test sees it changed.
    private func withCatalog(_ items: [APICategory], _ body: () throws -> Void) rethrows {
        CategoryCatalog.shared.replace(with: items)
        defer { CategoryCatalog.shared.replace(with: []) }
        try body()
    }

    // MARK: Manage categories

    @Test func customCategoriesShowTheirOwnNameIconAndColour() {
        withCatalog([category(7, "Pets", icon: "pawprint.fill", color: "orange"), category(3, "Coffee")]) {
            let pets = TransactionCategory(serverName: "custom_7")
            #expect(pets.isCustom && pets.title == "Pets" && pets.icon == "pawprint.fill")
            #expect(pets.color == Theme.orange)
            // Sorted by name, between the built-in ones and Other.
            #expect(TransactionCategory.spending.map(\.rawValue) ==
                    ["housing", "groceries", "dining", "transportation", "entertainment",
                     "shopping", "utilities", "travel", "custom_3", "custom_7", "other"])
            #expect(TransactionCategory.allCases.count == 12)
        }
    }

    @Test func unknownCategoriesFallBackSafely() {
        // A custom key not loaded yet keeps its key, but reads as Other until it is.
        let pending = TransactionCategory(serverName: "custom_99")
        #expect(pending.rawValue == "custom_99" && pending.title == "Other" && pending.icon == "ellipsis")
        #expect(TransactionCategory(serverName: "something-new") == .other)
        #expect(TransactionCategory(serverName: "dining").title == "Dining")
        #expect(TransactionCategory.dining.color == Theme.yellow)
    }

    @Test func categoryNamesAreCheckedBeforeSaving() {
        withCatalog([category(1, "Coffee"), category(2, "Pets")]) {
            #expect(CategoryForm.problem(name: "") == "Enter a name.")
            #expect(CategoryForm.problem(name: String(repeating: "a", count: 31)) == "Use 30 characters or fewer.")
            #expect(CategoryForm.problem(name: "coffee") != nil)
            #expect(CategoryForm.problem(name: "Dining") != nil)
            #expect(CategoryForm.problem(name: "Coffee", except: 1) == nil)  // renaming itself
            #expect(CategoryForm.problem(name: "Pets", except: 1) != nil)
            #expect(CategoryForm.problem(name: "Café") == nil)
        }
    }

    @Test func budgetsKeepCustomCategoryAmounts() throws {
        try withCatalog([category(3, "Coffee")]) {
            let pets = TransactionCategory(rawValue: "custom_9")  // not loaded yet
            let result = try BudgetForm.categories(from: [.other: "5", .dining: "10",
                                                          TransactionCategory(rawValue: "custom_3"): "20", pets: "7"]).get()
            #expect(result.map(\.category) == ["dining", "custom_3", "custom_9", "other"])
            #expect(result.map(\.plannedAmountCents) == [1000, 2000, 700, 500])
        }
    }

    @Test func searchFindsCustomCategoriesByName() {
        withCatalog([category(3, "Coffee")]) {
            let latte = APIPersonalExpense(id: 1, title: "Latte", category: "custom_3", amountCents: 500,
                                           date: "2026-11-10", createdAt: "2026-11-10T00:00:00Z")
            let lunch = APIPersonalExpense(id: 2, title: "Lunch", category: "dining", amountCents: 900,
                                           date: "2026-11-10", createdAt: "2026-11-10T00:00:00Z")
            #expect(PersonalExpenseLedger.visible([latte, lunch], filter: .all, search: "coff").map(\.id) == [1])
            #expect(PersonalExpenseLedger.visible([latte, lunch], filter: .all, search: "dining").map(\.id) == [2])
        }
    }

    @Test func paletteMatchesTheBackend() {
        #expect(CategoryPalette.icons.count == 20 && CategoryPalette.icons.first == "tag.fill")
        #expect(CategoryPalette.colors == ["red", "orange", "yellow", "green", "teal", "blue", "purple", "pink", "gray"])
        #expect(CategoryPalette.color(named: "unknown") == Theme.purple)
    }

    @Test func decodesACategory() throws {
        let json = #"{"id":4,"key":"custom_4","name":"Gym","icon":"dumbbell.fill","color":"blue","created_at":"2026-11-30T00:00:00Z"}"#
        let decoded = try JSONDecoder().decode(APICategory.self, from: Data(json.utf8))
        #expect(decoded == category(4, "Gym", icon: "dumbbell.fill", color: "blue"))
    }

    // MARK: Import

    @Test func decodesAnImportPreview() throws {
        let json = """
        {"dry_run":true,"total_rows":2,"ready_count":1,"imported_count":0,"duplicate_count":0,"error_count":1,
         "rows":[{"line":2,"status":"ready","message":"","title":"Lunch","category":"dining","date":"2026-11-03",
                  "type":"expense","amount_cents":1250},
                 {"line":3,"status":"error","message":"Amount must be a number above zero, like 12.50"}]}
        """
        let result = try JSONDecoder().decode(APIImportResult.self, from: Data(json.utf8))
        #expect(result.dryRun && result.readyCount == 1 && result.errorCount == 1)
        #expect(result.rows[0].amountCents == 1250 && !result.rows[0].isSkipped)
        #expect(result.rows[1].isSkipped && result.rows[1].title == nil)
        #expect(ImportPreview.ordered(result.rows).map(\.line) == [3, 2])
    }

    @Test func readsUTF8AndExcelFiles() throws {
        #expect(try ImportFile.text(from: Data("Date,Title\n2026-11-01,Café".utf8)).hasSuffix("Café"))
        // Excel's plain "CSV" is Windows-1252: 0xE9 is é.
        let windows = Data([0x43, 0x61, 0x66, 0xE9])
        #expect(try ImportFile.text(from: windows) == "Café")
        #expect(throws: ImportFile.Problem.self) { try ImportFile.text(from: Data(count: ImportFile.maxBytes + 1)) }
    }

    // MARK: Filters

    @Test func filtersBecomeQueryItems() {
        var filters = TransactionFilters()
        #expect(!filters.isActive && filters.queryItems.isEmpty)
        filters.category = .dining
        filters.source = .groupShare
        filters.from = "2026-11-01"
        filters.to = "2026-11-30"
        #expect(filters.activeCount == 3)
        #expect(filters.queryItems.map { "\($0.name)=\($0.value ?? "")" } ==
                ["category=dining", "source=group_share", "from=2026-11-01", "to=2026-11-30"])
    }

    @Test func dateRangesCoverWholeMonths() throws {
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = TimeZone(identifier: "America/Toronto")!
        let now = try #require(calendar.date(from: DateComponents(year: 2026, month: 3, day: 15, hour: 23)))
        func days(_ range: TransactionDateRange) -> String? {
            range.days(now: now, calendar: calendar).map { "\($0.from)..\($0.to)" }
        }
        #expect(days(.thisMonth) == "2026-03-01..2026-03-31")
        #expect(days(.lastMonth) == "2026-02-01..2026-02-28")
        #expect(days(.last3Months) == "2026-01-01..2026-03-31")
        #expect(days(.thisYear) == "2026-01-01..2026-12-31")
        #expect(days(.anyTime) == nil && days(.custom) == nil)
        #expect(TransactionDateRange.matching(from: "2026-02-01", to: "2026-02-28", now: now, calendar: calendar) == .lastMonth)
        #expect(TransactionDateRange.matching(from: "2026-02-03", to: "2026-02-28", now: now, calendar: calendar) == .custom)
        #expect(TransactionDateRange.matching(from: nil, to: nil, now: now, calendar: calendar) == .anyTime)
    }

    @Test func januaryLastMonthIsDecember() throws {
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = TimeZone(identifier: "UTC")!
        let now = try #require(calendar.date(from: DateComponents(year: 2027, month: 1, day: 2)))
        let range = try #require(TransactionDateRange.lastMonth.days(now: now, calendar: calendar))
        #expect(range.from == "2026-12-01" && range.to == "2026-12-31")
    }
}

/// The three features through the app's own client against the running backend.
final class LiveCategoriesImportFiltersTests: XCTestCase {
    private let api = APIClient()

    private func requireBackend() async throws {
        do {
            _ = try await api.login(email: "nobody@example.com", password: "not a real password")
        } catch APIError.unreachable {
            throw XCTSkip("MoneyMate backend is not running on 127.0.0.1:8080")
        } catch {}
    }

    private func newUser(_ name: String) async throws -> AuthSession {
        let suffix = UUID().uuidString.prefix(8).lowercased()
        return try await api.register(name: name, email: "\(name.lowercased())\(suffix)@example.com",
                                      password: "correct horse battery", username: "\(name.lowercased())_\(suffix)")
    }

    @MainActor
    func testCategoriesImportAndFiltersEndToEnd() async throws {
        try await requireBackend()
        let session = try await newUser("Categories")
        let token = session.token

        // Manage categories.
        let coffee = try await api.createCategory(token: token, CategoryRequest(name: "Coffee", icon: "cup.and.saucer.fill",
                                                                                color: "teal"))
        XCTAssertEqual(coffee.key, "custom_\(coffee.id)")
        do {
            _ = try await api.createCategory(token: token, CategoryRequest(name: "coffee", icon: "tag.fill", color: "red"))
            XCTFail("a duplicate name should be refused")
        } catch let APIError.server(status, code, _) {
            XCTAssertEqual(status, 409)
            XCTAssertEqual(code, "category_exists")
        }
        let renamed = try await api.updateCategory(token: token, id: coffee.id,
                                                   CategoryRequest(name: "Cafés", icon: "cup.and.saucer.fill", color: "teal"))
        XCTAssertEqual(renamed.key, coffee.key)
        let listed = try await api.categories(token: token)
        XCTAssertEqual(listed.map(\.name), ["Cafés"])

        _ = try await api.createPersonalExpense(token: token, expense: PersonalExpenseRequest(
            title: "Latte", category: coffee.key, amountCents: 550, date: "2026-11-10"))

        // Import: the preview saves nothing; the import saves the ready rows.
        let csv = """
        Date,Title,Category,Type,Amount
        2026-11-20,Groceries run,Groceries,Expense,45.10
        2026-11-21,Pay day,,Income,"1,500.00"
        2026-11-22,Flat white,cafés,Expense,$4.75
        2026-11-23,Broken,Dining,Expense,lots
        2026-11-10,Latte,Cafés,Expense,5.50
        """
        let preview = try await api.importTransactions(token: token, csv: csv, dryRun: true)
        XCTAssertEqual([preview.readyCount, preview.duplicateCount, preview.errorCount], [3, 1, 1])
        XCTAssertEqual(preview.rows[2].category, coffee.key)
        var all = try await api.personalExpenses(token: token)
        XCTAssertEqual(all.count, 1)
        let saved = try await api.importTransactions(token: token, csv: csv, dryRun: false)
        XCTAssertEqual(saved.importedCount, 3)
        all = try await api.personalExpenses(token: token)
        XCTAssertEqual(all.count, 4)

        // Filters, applied by the backend.
        func titles(_ filters: TransactionFilters) async throws -> [String] {
            try await api.personalExpenses(token: token, filters: filters).map(\.title).sorted()
        }
        let byCategory = try await titles(TransactionFilters(category: TransactionCategory(rawValue: coffee.key)))
        XCTAssertEqual(byCategory, ["Flat white", "Latte"])
        let byDates = try await titles(TransactionFilters(from: "2026-11-21", to: "2026-11-22"))
        XCTAssertEqual(byDates, ["Flat white", "Pay day"])
        let bySource = try await titles(TransactionFilters(source: .groupShare))
        XCTAssertEqual(bySource, [])

        // Deleting the category moves its entries to Other.
        try await api.deleteCategory(token: token, id: coffee.id)
        let others = try await titles(TransactionFilters(category: .other))
        XCTAssertEqual(others, ["Flat white", "Latte"])
        let remaining = try await api.categories(token: token)
        XCTAssertTrue(remaining.isEmpty)

        // Another user can't see or use someone else's categories.
        let other = try await newUser("Stranger")
        let theirs = try await api.categories(token: other.token)
        XCTAssertTrue(theirs.isEmpty)
    }
}
