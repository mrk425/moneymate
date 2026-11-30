//
//  SessionStore.swift
//  MoneyMate
//
//  Owns the signed-in user and bearer token, and is the only place the UI
//  talks to the backend through. Injected into the view tree from MoneyMateApp.
//

import Foundation
import Observation

@Observable
final class SessionStore {
    enum State: Equatable {
        /// A saved token exists and is being checked against GET /api/v1/profile.
        case restoring
        case signedOut
        case signedIn(APIUser)
        /// A saved token exists but the server couldn't be reached to check it.
        case unavailable(String)
    }

    private(set) var state: State {
        didSet { syncDisplayCurrency() }
    }
    /// "Lock with Face ID": true while the lock screen covers the app. Set on launch with a saved
    /// session and when the app goes to the background; signing in with a password never locks.
    private(set) var isLocked = false
    private var token: String?
    private let api: APIClient
    private let usesKeychain: Bool

    var user: APIUser? {
        if case .signedIn(let user) = state { return user }
        return nil
    }

    init(api: APIClient = APIClient()) {
        self.api = api
        usesKeychain = true
        let savedToken = TokenStore.load()
        token = savedToken
        state = savedToken == nil ? .signedOut : .restoring
    }

    /// Store for SwiftUI previews. Never touches the Keychain or the network on its own.
    init(previewUser: APIUser?) {
        api = APIClient()
        usesKeychain = false
        token = previewUser == nil ? nil : "preview"
        state = previewUser.map(State.signedIn) ?? .signedOut
        syncDisplayCurrency()
    }

    /// Validates a saved token on launch. A 401 means it expired or the account is gone.
    func restore() async {
        guard let token else {
            state = .signedOut
            return
        }
        state = .restoring
        do {
            let user = try await api.profile(token: token)
            guard self.token == token else { return }
            // Set together with the state so the app never shows before the lock screen.
            isLocked = user.preferences.faceIDLock
            state = .signedIn(user)
        } catch let error as APIError where error.isUnauthorized {
            if self.token == token { signOut() }
        } catch {
            guard self.token == token else { return }
            state = .unavailable(error.localizedDescription)
        }
    }

    /// `remember` keeps the token in the Keychain so the next launch is already signed in.
    func signIn(email: String, password: String, remember: Bool) async throws {
        begin(try await api.login(email: email, password: password), remember: remember)
    }

    func register(name: String, email: String, password: String, username: String? = nil) async throws {
        begin(try await api.register(name: name, email: email, password: password, username: username), remember: true)
    }

    /// Sends only the fields that are non-nil; the backend keeps the others as they are.
    func updateProfile(name: String? = nil, username: String? = nil, preferences: UserPreferences? = nil) async throws {
        guard let token else { throw APIError.notSignedIn }
        do {
            let updated = try await api.updateProfile(token: token, name: name, username: username, preferences: preferences)
            // Ignore a late response that arrives after the user signed out.
            guard self.token == token else { return }
            state = .signedIn(updated)
        } catch let error as APIError where error.isUnauthorized {
            if self.token == token { signOut() }
            throw error
        }
    }

    // MARK: - Dashboard

    func dashboard(month: String? = nil) async throws -> APIDashboard {
        try await authorized { api, token in try await api.dashboard(token: token, month: month) }
    }

    // MARK: - Groups

    /// Every group the user belongs to with their own net balance in it.
    func groupSummaries() async throws -> [GroupSummary] {
        let userId = user?.id
        let groups = try await authorized { api, token in try await api.groups(token: token) }
        var summaries: [GroupSummary] = []
        for group in groups {
            let balances = try await self.balances(groupId: group.id)
            let net = balances.first { $0.userId == userId }?.netCents ?? 0
            summaries.append(GroupSummary(group: group, netCents: net))
        }
        return summaries
    }

    func createGroup(name: String) async throws -> APIGroup {
        try await authorized { api, token in try await api.createGroup(token: token, name: name) }
    }

    func renameGroup(id: Int64, name: String) async throws {
        _ = try await authorized { api, token in try await api.renameGroup(token: token, id: id, name: name) }
    }

    func leaveGroup(id: Int64) async throws {
        _ = try await authorized { api, token in try await api.leaveGroup(token: token, id: id) }
    }

    func group(id: Int64) async throws -> APIGroupDetail {
        try await authorized { api, token in try await api.group(token: token, id: id) }
    }

    func addMember(groupId: Int64, lookup: MemberLookupRequest) async throws {
        _ = try await authorized { api, token in
            try await api.addMember(token: token, groupId: groupId, lookup: lookup)
        }
    }

    func expenses(groupId: Int64) async throws -> [APIExpense] {
        try await authorized { api, token in try await api.expenses(token: token, groupId: groupId) }
    }

    @discardableResult
    func createExpense(groupId: Int64, expense: ExpenseCreateRequest) async throws -> APIExpense {
        try await authorized { api, token in
            try await api.createExpense(token: token, groupId: groupId, expense: expense)
        }
    }

    func scanReceipt(image: ReceiptFile) async throws -> APIReceiptScan {
        try await authorized { api, token in try await api.scanReceipt(token: token, image: image) }
    }

    func personalExpenses(filters: TransactionFilters = TransactionFilters()) async throws -> [APIPersonalExpense] {
        try await authorized { api, token in try await api.personalExpenses(token: token, filters: filters) }
    }

    func importTransactions(csv: String, dryRun: Bool) async throws -> APIImportResult {
        try await authorized { api, token in try await api.importTransactions(token: token, csv: csv, dryRun: dryRun) }
    }

    // MARK: - Categories

    /// Loads the user's own categories into `CategoryCatalog`, which every screen reads.
    func refreshCategories() async throws {
        let userId = user?.id
        let items = try await authorized { api, token in try await api.categories(token: token) }
        guard user?.id == userId else { return }
        CategoryCatalog.shared.replace(with: items)
    }

    func createCategory(_ category: CategoryRequest) async throws {
        _ = try await authorized { api, token in try await api.createCategory(token: token, category) }
        try await refreshCategories()
    }

    func updateCategory(id: Int64, _ category: CategoryRequest) async throws {
        _ = try await authorized { api, token in try await api.updateCategory(token: token, id: id, category) }
        try await refreshCategories()
    }

    /// The backend moves the category's entries, bills and budget lines to Other.
    func deleteCategory(id: Int64) async throws {
        try await authorized { api, token in try await api.deleteCategory(token: token, id: id) }
        try await refreshCategories()
    }

    func createPersonalExpense(_ expense: PersonalExpenseRequest) async throws {
        _ = try await authorized { api, token in try await api.createPersonalExpense(token: token, expense: expense) }
    }

    func updatePersonalExpense(id: Int64, _ expense: PersonalExpenseRequest) async throws {
        _ = try await authorized { api, token in
            try await api.updatePersonalExpense(token: token, id: id, expense: expense)
        }
    }

    func deletePersonalExpense(id: Int64) async throws {
        try await authorized { api, token in try await api.deletePersonalExpense(token: token, id: id) }
    }

    func monthEndReport(month: String) async throws -> APIMonthEndReport {
        try await authorized { api, token in try await api.monthEndReport(token: token, month: month) }
    }

    // MARK: - Recurring expenses

    func recurringExpenses() async throws -> [APIRecurringExpense] {
        try await authorized { api, token in try await api.recurringExpenses(token: token) }
    }

    func createRecurringExpense(_ expense: RecurringExpenseRequest) async throws {
        _ = try await authorized { api, token in try await api.createRecurringExpense(token: token, expense: expense) }
    }

    func updateRecurringExpense(id: Int64, _ expense: RecurringExpenseRequest) async throws {
        _ = try await authorized { api, token in
            try await api.updateRecurringExpense(token: token, id: id, expense: expense)
        }
    }

    func deleteRecurringExpense(id: Int64) async throws {
        try await authorized { api, token in try await api.deleteRecurringExpense(token: token, id: id) }
    }

    // MARK: - Budgets

    func budgets() async throws -> [APIBudget] {
        try await authorized { api, token in try await api.budgets(token: token) }
    }

    func createBudget(_ budget: BudgetRequest) async throws {
        _ = try await authorized { api, token in try await api.createBudget(token: token, budget: budget) }
    }

    func updateBudget(id: Int64, _ budget: BudgetRequest) async throws {
        _ = try await authorized { api, token in try await api.updateBudget(token: token, id: id, budget: budget) }
    }

    func deleteBudget(id: Int64) async throws {
        try await authorized { api, token in try await api.deleteBudget(token: token, id: id) }
    }

    /// This week's report for a weekly budget, this month's for a monthly one.
    func currentReport(for budget: APIBudget, period: BudgetPeriod) async throws -> APIBudgetReport {
        try await authorized { api, token in
            switch budget.budgetFrequency {
            case .weekly:
                try await api.weeklyBudgetReport(token: token, budgetId: budget.id, weekStart: period.weekStart)
            case .monthly:
                try await api.monthlyBudgetReport(token: token, budgetId: budget.id, month: period.month)
            }
        }
    }

    // MARK: - Spending by category

    func spendingByCategory(from: String, to: String) async throws -> APICategorySpending {
        try await authorized { api, token in try await api.spendingByCategory(token: token, from: from, to: to) }
    }

    // MARK: - Savings goals

    func savingsGoals() async throws -> [APISavingsGoal] {
        try await authorized { api, token in try await api.savingsGoals(token: token) }
    }

    func createSavingsGoal(_ goal: SavingsGoalRequest) async throws {
        _ = try await authorized { api, token in try await api.createSavingsGoal(token: token, goal: goal) }
    }

    func updateSavingsGoal(id: Int64, _ goal: SavingsGoalRequest) async throws {
        _ = try await authorized { api, token in try await api.updateSavingsGoal(token: token, id: id, goal: goal) }
    }

    func deleteSavingsGoal(id: Int64) async throws {
        try await authorized { api, token in try await api.deleteSavingsGoal(token: token, id: id) }
    }

    func contributions(goalId: Int64) async throws -> [APIGoalContribution] {
        try await authorized { api, token in try await api.contributions(token: token, goalId: goalId) }
    }

    /// Returns the goal's new progress along with the contribution.
    func addContribution(goalId: Int64, _ contribution: GoalContributionRequest) async throws -> APIContributionResult {
        try await authorized { api, token in
            try await api.addContribution(token: token, goalId: goalId, contribution: contribution)
        }
    }

    func deleteContribution(goalId: Int64, contributionId: Int64) async throws {
        try await authorized { api, token in
            try await api.deleteContribution(token: token, goalId: goalId, contributionId: contributionId)
        }
    }

    // MARK: - Notifications

    func notifications() async throws -> [APINotification] {
        try await authorized { api, token in try await api.notifications(token: token) }
    }

    func markNotificationRead(id: Int64) async throws {
        _ = try await authorized { api, token in try await api.markNotificationRead(token: token, id: id) }
    }

    func updateExpense(groupId: Int64, expenseId: Int64, expense: ExpenseCreateRequest) async throws {
        _ = try await authorized { api, token in
            try await api.updateExpense(token: token, groupId: groupId, expenseId: expenseId, expense: expense)
        }
    }

    func balances(groupId: Int64) async throws -> [APIBalance] {
        try await authorized { api, token in try await api.balances(token: token, groupId: groupId).items }
    }

    func suggestedSettlements(groupId: Int64) async throws -> [APISuggestedSettlement] {
        try await authorized { api, token in try await api.suggestedSettlements(token: token, groupId: groupId).items }
    }

    @discardableResult
    func recordSettlement(groupId: Int64, settlement: SettlementCreateRequest) async throws -> APISettlement {
        try await authorized { api, token in
            try await api.createSettlement(token: token, groupId: groupId, settlement: settlement)
        }
    }

    func settlements(groupId: Int64) async throws -> [APISettlementHistoryItem] {
        try await authorized { api, token in try await api.settlements(token: token, groupId: groupId) }
    }

    func uploadSettlementProof(groupId: Int64, settlementId: Int64, file: ReceiptFile) async throws {
        _ = try await authorized { api, token in
            try await api.uploadSettlementProof(token: token, groupId: groupId, settlementId: settlementId, file: file)
        }
    }

    func settlementProof(groupId: Int64, settlementId: Int64) async throws -> ReceiptFile {
        try await authorized { api, token in
            try await api.settlementProof(token: token, groupId: groupId, settlementId: settlementId)
        }
    }

    func uploadReceipt(groupId: Int64, expenseId: Int64, file: ReceiptFile) async throws {
        _ = try await authorized { api, token in
            try await api.uploadReceipt(token: token, groupId: groupId, expenseId: expenseId, file: file)
        }
    }

    func receipt(groupId: Int64, expenseId: Int64) async throws -> ReceiptFile {
        try await authorized { api, token in
            try await api.receipt(token: token, groupId: groupId, expenseId: expenseId)
        }
    }

    /// Runs a call with the current token. A 401 means the session is over, so sign out.
    private func authorized<Response>(_ call: (APIClient, String) async throws -> Response) async throws -> Response {
        guard let token else { throw APIError.notSignedIn }
        do {
            return try await call(api, token)
        } catch let error as APIError where error.isUnauthorized {
            if self.token == token { signOut() }
            throw error
        }
    }

    /// Amounts are written in the signed-in user's currency, and in USD otherwise.
    private func syncDisplayCurrency() {
        let code = DisplayCurrency.validCode(user?.preferences.currency ?? DisplayCurrency.defaultCode)
        if DisplayCurrency.shared.code != code { DisplayCurrency.shared.code = code }
    }

    /// Covers the app if the signed-in user turned on "Lock with Face ID".
    func lockIfEnabled() {
        if user?.preferences.faceIDLock == true { isLocked = true }
    }

    /// Called by the lock screen after Face ID or the passcode succeeds.
    func unlock() {
        isLocked = false
    }

    func signOut() {
        isLocked = false
        CategoryCatalog.shared.replace(with: [])
        token = nil
        if usesKeychain { TokenStore.delete() }
        state = .signedOut
    }

    private func begin(_ session: AuthSession, remember: Bool) {
        isLocked = false
        CategoryCatalog.shared.replace(with: [])
        token = session.token
        if usesKeychain {
            if remember { TokenStore.save(session.token) } else { TokenStore.delete() }
        }
        state = .signedIn(session.user)
    }
}

extension APIUser {
    static let preview = APIUser(id: 1, name: "Taylor Example", email: "taylor@example.com", username: "taylor",
                                 preferences: UserPreferences(), createdAt: "2026-10-01T12:00:00Z")
}
