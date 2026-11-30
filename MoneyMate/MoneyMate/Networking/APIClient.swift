//
//  APIClient.swift
//  MoneyMate
//
//  Thin async/await client for the MoneyMate C++ backend.
//  Endpoints (see backend/include/moneymate/*Controller.h):
//    POST /api/v1/auth/register   {name, email, password}  -> 201 AuthSession
//    POST /api/v1/auth/login      {email, password}        -> 200 AuthSession
//    GET  /api/v1/profile         Bearer token             -> 200 APIUser
//    PUT  /api/v1/profile         {name?, username?, preferences?} -> 200 APIUser
//    GET  /api/v1/dashboard       ?month=YYYY-MM (optional) -> 200 APIDashboard
//  Groups, shared expenses, balances, settlements and receipts live under
//  /api/v1/groups; see backend/docs/shared-expenses-api.md.
//

import Foundation

enum APIConfiguration {
    /// Matches the backend defaults (MONEYMATE_BIND_HOST=127.0.0.1, MONEYMATE_PORT=8080),
    /// which the iOS Simulator can reach directly.
    static let defaultBaseURL = "http://127.0.0.1:8080"

    /// Set MONEYMATE_API_URL in the scheme's environment variables to use another
    /// server, e.g. your Mac's LAN address when running on a physical device.
    static var baseURL: String {
        let override = ProcessInfo.processInfo.environment["MONEYMATE_API_URL"] ?? ""
        let value = override.isEmpty ? defaultBaseURL : override
        return value.hasSuffix("/") ? String(value.dropLast()) : value
    }
}

enum APIError: LocalizedError, Equatable {
    /// The server answered with its standard error envelope (or a bare HTTP error).
    case server(status: Int, code: String, message: String)
    /// The server could not be reached.
    case unreachable(baseURL: String)
    /// The server answered with something that isn't the expected JSON.
    case invalidResponse
    case invalidURL
    case notSignedIn

    var isUnauthorized: Bool {
        if case .server(status: 401, _, _) = self { return true }
        return false
    }

    var errorDescription: String? {
        switch self {
        case .server(_, _, let message):
            message
        case .unreachable(let baseURL):
            "Can't reach the MoneyMate server at \(baseURL). Make sure the backend is running."
        case .invalidResponse:
            "The server sent an unexpected response."
        case .invalidURL:
            "The server address is invalid."
        case .notSignedIn:
            "You're not signed in."
        }
    }
}

struct APIClient {
    var baseURL = APIConfiguration.baseURL
    var session = URLSession.shared

    func register(name: String, email: String, password: String, username: String? = nil) async throws -> AuthSession {
        try await send("POST", "/api/v1/auth/register",
                       body: RegisterRequest(name: name, email: email, password: password, username: username))
    }

    func login(email: String, password: String) async throws -> AuthSession {
        try await send("POST", "/api/v1/auth/login", body: LoginRequest(email: email, password: password))
    }

    func profile(token: String) async throws -> APIUser {
        try await send("GET", "/api/v1/profile", token: token)
    }

    func updateProfile(token: String, name: String? = nil, username: String? = nil,
                       preferences: UserPreferences? = nil) async throws -> APIUser {
        try await send("PUT", "/api/v1/profile",
                       body: ProfileUpdateRequest(name: name, username: username, preferences: preferences), token: token)
    }

    // MARK: - Dashboard

    func dashboard(token: String, month: String? = nil) async throws -> APIDashboard {
        let query = month.map { "?month=\($0)" } ?? ""
        return try await send("GET", "/api/v1/dashboard\(query)", token: token)
    }

    // MARK: - Groups

    func groups(token: String) async throws -> [APIGroup] {
        try await allPages("/api/v1/groups", token: token)
    }

    func createGroup(token: String, name: String) async throws -> APIGroup {
        try await send("POST", "/api/v1/groups", body: GroupCreateRequest(name: name), token: token)
    }

    func group(token: String, id: Int64) async throws -> APIGroupDetail {
        try await send("GET", "/api/v1/groups/\(id)", token: token)
    }

    /// Any member may rename; the body has the same rules as creating a group.
    func renameGroup(token: String, id: Int64, name: String) async throws -> APIGroup {
        try await send("PATCH", "/api/v1/groups/\(id)", body: GroupCreateRequest(name: name), token: token)
    }

    /// Fails with 409 `balance_not_settled` or `last_member_cannot_leave`.
    func leaveGroup(token: String, id: Int64) async throws -> APILeaveGroupResult {
        try await send("DELETE", "/api/v1/groups/\(id)/members/me", token: token)
    }

    func addMember(token: String, groupId: Int64, lookup: MemberLookupRequest) async throws -> APIGroupMember {
        try await send("POST", "/api/v1/groups/\(groupId)/members", body: lookup, token: token)
    }

    func expenses(token: String, groupId: Int64) async throws -> [APIExpense] {
        try await allPages("/api/v1/groups/\(groupId)/expenses", token: token)
    }

    func createExpense(token: String, groupId: Int64, expense: ExpenseCreateRequest) async throws -> APIExpense {
        try await send("POST", "/api/v1/groups/\(groupId)/expenses", body: expense, token: token)
    }

    /// Replaces an expense's title, description, amount and splits. Only its payer may do this.
    func updateExpense(token: String, groupId: Int64, expenseId: Int64,
                       expense: ExpenseCreateRequest) async throws -> APIExpense {
        try await send("PUT", "/api/v1/groups/\(groupId)/expenses/\(expenseId)", body: expense, token: token)
    }

    func personalExpenses(token: String, filters: TransactionFilters = TransactionFilters()) async throws -> [APIPersonalExpense] {
        try await allPages("/api/v1/personal-expenses", query: filters.queryItems, token: token)
    }

    /// Checks (`dryRun`) or imports a CSV file of transactions.
    func importTransactions(token: String, csv: String, dryRun: Bool) async throws -> APIImportResult {
        try await send("POST", "/api/v1/personal-expenses/import",
                       body: TransactionImportRequest(csv: csv, dryRun: dryRun), token: token)
    }

    // MARK: - Categories

    func categories(token: String) async throws -> [APICategory] {
        let page: APIPage<APICategory> = try await send("GET", "/api/v1/categories", token: token)
        return page.items
    }

    func createCategory(token: String, _ category: CategoryRequest) async throws -> APICategory {
        try await send("POST", "/api/v1/categories", body: category, token: token)
    }

    func updateCategory(token: String, id: Int64, _ category: CategoryRequest) async throws -> APICategory {
        try await send("PUT", "/api/v1/categories/\(id)", body: category, token: token)
    }

    func deleteCategory(token: String, id: Int64) async throws {
        try await sendEmpty("DELETE", "/api/v1/categories/\(id)", token: token)
    }

    func createPersonalExpense(token: String, expense: PersonalExpenseRequest) async throws -> APIPersonalExpense {
        try await send("POST", "/api/v1/personal-expenses", body: expense, token: token)
    }

    func updatePersonalExpense(token: String, id: Int64, expense: PersonalExpenseRequest) async throws -> APIPersonalExpense {
        try await send("PUT", "/api/v1/personal-expenses/\(id)", body: expense, token: token)
    }

    /// The server answers 204 with an empty body, so there is nothing to decode.
    func deletePersonalExpense(token: String, id: Int64) async throws {
        let request = try makeRequest("DELETE", "/api/v1/personal-expenses/\(id)", token: token)
        let (data, status) = try await perform(request)
        try Self.requireSuccess(status: status, data: data)
    }

    func monthEndReport(token: String, month: String) async throws -> APIMonthEndReport {
        try await send("GET", "/api/v1/reports/month-end?month=\(month)", token: token)
    }

    // MARK: - Recurring expenses

    /// Not paginated: a student has a handful of recurring bills.
    func recurringExpenses(token: String) async throws -> [APIRecurringExpense] {
        let page: APIPage<APIRecurringExpense> = try await send("GET", "/api/v1/recurring-expenses", token: token)
        return page.items
    }

    func createRecurringExpense(token: String, expense: RecurringExpenseRequest) async throws -> APIRecurringExpense {
        try await send("POST", "/api/v1/recurring-expenses", body: expense, token: token)
    }

    func updateRecurringExpense(token: String, id: Int64,
                                expense: RecurringExpenseRequest) async throws -> APIRecurringExpense {
        try await send("PUT", "/api/v1/recurring-expenses/\(id)", body: expense, token: token)
    }

    func deleteRecurringExpense(token: String, id: Int64) async throws {
        let request = try makeRequest("DELETE", "/api/v1/recurring-expenses/\(id)", token: token)
        let (data, status) = try await perform(request)
        try Self.requireSuccess(status: status, data: data)
    }

    // MARK: - Budgets

    func budgets(token: String) async throws -> [APIBudget] {
        try await allPages("/api/v1/budgets", token: token)
    }

    func createBudget(token: String, budget: BudgetRequest) async throws -> APIBudget {
        try await send("POST", "/api/v1/budgets", body: budget, token: token)
    }

    func updateBudget(token: String, id: Int64, budget: BudgetRequest) async throws -> APIBudget {
        try await send("PUT", "/api/v1/budgets/\(id)", body: budget, token: token)
    }

    /// 409 `budget_in_use` while expenses are linked to it.
    func deleteBudget(token: String, id: Int64) async throws {
        try await sendEmpty("DELETE", "/api/v1/budgets/\(id)", token: token)
    }

    /// Planned vs actual for a monthly budget in "YYYY-MM".
    func monthlyBudgetReport(token: String, budgetId: Int64, month: String) async throws -> APIBudgetReport {
        let parts = month.split(separator: "-")
        guard parts.count == 2 else { throw APIError.invalidURL }
        return try await send("GET", "/api/v1/reports/\(parts[0])/\(parts[1])?budget_id=\(budgetId)", token: token)
    }

    /// Planned vs actual for a weekly budget; `weekStart` must be a Monday.
    func weeklyBudgetReport(token: String, budgetId: Int64, weekStart: String) async throws -> APIBudgetReport {
        try await send("GET", "/api/v1/reports/weekly?budget_id=\(budgetId)&week_start=\(weekStart)", token: token)
    }

    // MARK: - Spending by category

    /// Both dates are inclusive "YYYY-MM-DD".
    func spendingByCategory(token: String, from: String, to: String) async throws -> APICategorySpending {
        try await send("GET", "/api/v1/spending/by-category?from=\(from)&to=\(to)", token: token)
    }

    // MARK: - Savings goals

    /// Not paginated; soonest target date first.
    func savingsGoals(token: String) async throws -> [APISavingsGoal] {
        let page: APIPage<APISavingsGoal> = try await send("GET", "/api/v1/savings-goals", token: token)
        return page.items
    }

    func createSavingsGoal(token: String, goal: SavingsGoalRequest) async throws -> APISavingsGoal {
        try await send("POST", "/api/v1/savings-goals", body: goal, token: token)
    }

    func updateSavingsGoal(token: String, id: Int64, goal: SavingsGoalRequest) async throws -> APISavingsGoal {
        try await send("PUT", "/api/v1/savings-goals/\(id)", body: goal, token: token)
    }

    func deleteSavingsGoal(token: String, id: Int64) async throws {
        try await sendEmpty("DELETE", "/api/v1/savings-goals/\(id)", token: token)
    }

    // MARK: - Goal contributions

    /// Newest date first. Not paginated.
    func contributions(token: String, goalId: Int64) async throws -> [APIGoalContribution] {
        let page: APIPage<APIGoalContribution> = try await send(
            "GET", "/api/v1/savings-goals/\(goalId)/contributions", token: token)
        return page.items
    }

    func addContribution(token: String, goalId: Int64,
                         contribution: GoalContributionRequest) async throws -> APIContributionResult {
        try await send("POST", "/api/v1/savings-goals/\(goalId)/contributions", body: contribution, token: token)
    }

    func deleteContribution(token: String, goalId: Int64, contributionId: Int64) async throws {
        try await sendEmpty("DELETE", "/api/v1/savings-goals/\(goalId)/contributions/\(contributionId)", token: token)
    }

    // MARK: - Notifications

    func notifications(token: String) async throws -> [APINotification] {
        try await allPages("/api/v1/notifications", token: token)
    }

    func markNotificationRead(token: String, id: Int64) async throws -> APINotification {
        try await send("PUT", "/api/v1/notifications/\(id)/read", token: token)
    }

    func balances(token: String, groupId: Int64) async throws -> APIBalances {
        try await send("GET", "/api/v1/groups/\(groupId)/balances", token: token)
    }

    func suggestedSettlements(token: String, groupId: Int64) async throws -> APISuggestedSettlements {
        try await send("GET", "/api/v1/groups/\(groupId)/balances/suggested-settlements", token: token)
    }

    func createSettlement(token: String, groupId: Int64, settlement: SettlementCreateRequest) async throws -> APISettlement {
        try await send("POST", "/api/v1/groups/\(groupId)/settlements", body: settlement, token: token)
    }

    func uploadReceipt(token: String, groupId: Int64, expenseId: Int64, file: ReceiptFile) async throws -> APIReceipt {
        try await upload(file, to: "/api/v1/groups/\(groupId)/expenses/\(expenseId)/receipt", token: token)
    }

    /// Reads a receipt photo with OCR and suggests its items. Nothing is saved. The first scan
    /// after the server starts loads the OCR models, which can take half a minute or more.
    func scanReceipt(token: String, image: ReceiptFile) async throws -> APIReceiptScan {
        try await upload(image, to: "/api/v1/receipts/scan", field: "image", timeout: 200, token: token)
    }

    func receipt(token: String, groupId: Int64, expenseId: Int64) async throws -> ReceiptFile {
        try await download("/api/v1/groups/\(groupId)/expenses/\(expenseId)/receipt",
                           filename: "receipt-\(expenseId)", token: token)
    }

    // MARK: - Settlement history and proof (story #21)

    func settlements(token: String, groupId: Int64) async throws -> [APISettlementHistoryItem] {
        let history: APISettlementHistory = try await send("GET", "/api/v1/groups/\(groupId)/settlements", token: token)
        return history.items
    }

    /// Only the person who paid may attach proof (422 sender_mismatch otherwise).
    func uploadSettlementProof(token: String, groupId: Int64, settlementId: Int64,
                               file: ReceiptFile) async throws -> APISettlementProof {
        try await upload(file, to: "/api/v1/groups/\(groupId)/settlements/\(settlementId)/proof", token: token)
    }

    func settlementProof(token: String, groupId: Int64, settlementId: Int64) async throws -> ReceiptFile {
        try await download("/api/v1/groups/\(groupId)/settlements/\(settlementId)/proof",
                           filename: "settlement-\(settlementId)-proof", token: token)
    }

    /// Sends one file as the single `file` part the receipt and proof routes expect.
    private func upload<Response: Decodable>(_ file: ReceiptFile, to path: String, field: String = "file",
                                             timeout: TimeInterval? = nil, token: String) async throws -> Response {
        var request = try makeRequest("POST", path, token: token)
        if let timeout { request.timeoutInterval = timeout }
        let boundary = "MoneyMate-\(UUID().uuidString)"
        request.setValue("multipart/form-data; boundary=\(boundary)", forHTTPHeaderField: "Content-Type")
        request.httpBody = Self.multipartBody(file, boundary: boundary, field: field)
        let (data, status) = try await perform(request)
        return try Self.decode(Response.self, status: status, data: data)
    }

    /// A stored JPEG, PNG or PDF, named `filename` plus the extension its type calls for.
    private func download(_ path: String, filename: String, token: String) async throws -> ReceiptFile {
        let request = try makeRequest("GET", path, token: token)
        let (data, response) = try await performRaw(request)
        try Self.requireSuccess(status: response.statusCode, data: data)
        let contentType = response.value(forHTTPHeaderField: "Content-Type") ?? "application/octet-stream"
        let fileExtension = contentType.hasPrefix("application/pdf") ? "pdf"
            : contentType.hasPrefix("image/png") ? "png" : "jpg"
        return ReceiptFile(filename: "\(filename).\(fileExtension)", contentType: contentType, data: data)
    }

    // MARK: - Transport

    private func send<Response: Decodable>(_ method: String,
                                           _ path: String,
                                           body: (any Encodable)? = nil,
                                           token: String? = nil) async throws -> Response {
        var request = try makeRequest(method, path, token: token)
        if let body {
            request.setValue("application/json", forHTTPHeaderField: "Content-Type")
            request.httpBody = try JSONEncoder().encode(body)
        }
        let (data, status) = try await perform(request)
        return try Self.decode(Response.self, status: status, data: data)
    }

    /// For routes that answer 204 with an empty body.
    private func sendEmpty(_ method: String, _ path: String, token: String) async throws {
        let request = try makeRequest(method, path, token: token)
        let (data, status) = try await perform(request)
        try Self.requireSuccess(status: status, data: data)
    }

    /// List routes cap `page_size` at 100, so keep asking until a short page comes back.
    private func allPages<Item: Decodable>(_ path: String, query: [URLQueryItem] = [],
                                           token: String) async throws -> [Item] {
        let pageSize = 100
        var items: [Item] = []
        var page = 1
        while true {
            var components = URLComponents()
            components.queryItems = query + [URLQueryItem(name: "page", value: "\(page)"),
                                             URLQueryItem(name: "page_size", value: "\(pageSize)")]
            let result: APIPage<Item> = try await send("GET", path + (components.string ?? ""), token: token)
            items += result.items
            if result.items.count < pageSize { return items }
            page += 1
        }
    }

    private func makeRequest(_ method: String, _ path: String, token: String?) throws -> URLRequest {
        guard let url = URL(string: baseURL + path) else { throw APIError.invalidURL }
        var request = URLRequest(url: url)
        request.httpMethod = method
        // Generous on purpose: the backend's bcrypt hashing is slow in a Debug build on a busy Mac.
        request.timeoutInterval = 30
        request.setValue("application/json", forHTTPHeaderField: "Accept")
        if let token {
            request.setValue("Bearer \(token)", forHTTPHeaderField: "Authorization")
        }
        return request
    }

    private func perform(_ request: URLRequest) async throws -> (Data, Int) {
        let (data, response) = try await performRaw(request)
        return (data, response.statusCode)
    }

    private func performRaw(_ request: URLRequest) async throws -> (Data, HTTPURLResponse) {
        let data: Data
        let response: URLResponse
        do {
            (data, response) = try await session.data(for: request)
        } catch let error as URLError where error.code != .cancelled {
            throw APIError.unreachable(baseURL: baseURL)
        }
        guard let http = response as? HTTPURLResponse else { throw APIError.invalidResponse }
        return (data, http)
    }

    /// The single file part an upload route expects: `file` for receipts and proofs, `image`
    /// for receipt scans.
    static func multipartBody(_ file: ReceiptFile, boundary: String, field: String = "file") -> Data {
        var body = Data()
        body.append(Data("--\(boundary)\r\n".utf8))
        body.append(Data("Content-Disposition: form-data; name=\"\(field)\"; filename=\"\(file.filename)\"\r\n".utf8))
        body.append(Data("Content-Type: \(file.contentType)\r\n\r\n".utf8))
        body.append(file.data)
        body.append(Data("\r\n--\(boundary)--\r\n".utf8))
        return body
    }

    /// Maps a raw HTTP status + body to either the decoded value or an `APIError`.
    static func decode<Response: Decodable>(_ type: Response.Type, status: Int, data: Data) throws -> Response {
        try requireSuccess(status: status, data: data)
        do {
            return try JSONDecoder().decode(Response.self, from: data)
        } catch {
            throw APIError.invalidResponse
        }
    }

    private static func requireSuccess(status: Int, data: Data) throws {
        guard !(200..<300).contains(status) else { return }
        if let envelope = try? JSONDecoder().decode(APIErrorEnvelope.self, from: data) {
            throw APIError.server(status: status, code: envelope.error.code, message: envelope.error.message)
        }
        throw APIError.server(status: status, code: "http_\(status)",
                              message: HTTPURLResponse.localizedString(forStatusCode: status).capitalized)
    }
}

extension Error {
    /// True when a request stopped because its view went away, which isn't worth showing.
    var isCancellation: Bool {
        self is CancellationError || (self as? URLError)?.code == .cancelled
    }
}
