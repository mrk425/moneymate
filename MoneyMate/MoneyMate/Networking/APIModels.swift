//
//  APIModels.swift
//  MoneyMate
//
//  Wire types for the C++ backend (backend/src). Field names mirror the JSON
//  the server produces in UserRepository.cc (publicUser) and AuthService.cc (session).
//  CodingKeys are explicit on purpose: the backend uses snake_case and a
//  blanket key strategy would mangle names like `faceIDLock`.
//

import Foundation

/// The user object returned by register, login, and GET/PUT /api/v1/profile.
struct APIUser: Codable, Equatable, Identifiable {
    let id: Int64
    let name: String
    let email: String
    let username: String
    let preferences: UserPreferences
    let createdAt: String

    enum CodingKeys: String, CodingKey {
        case id, name, email, username, preferences
        case createdAt = "created_at"
    }
}

/// Response of POST /api/v1/auth/register and /api/v1/auth/login.
struct AuthSession: Decodable {
    let token: String
    let tokenType: String
    let expiresInSeconds: Int
    let user: APIUser

    enum CodingKeys: String, CodingKey {
        case token, user
        case tokenType = "token_type"
        case expiresInSeconds = "expires_in_seconds"
    }
}

/// App settings stored in the backend's free-form `preferences` JSON object.
/// New accounts start with `{}`, so every field falls back to a default,
/// and a missing or wrongly typed value never fails the whole decode.
struct UserPreferences: Codable, Equatable {
    static let monthStartDays = 1...28

    var currency = "USD"
    var monthStartDay = 1
    var budgetAlerts = true
    /// Savings goal alerts at 80% and 100% (story #13); missing means on.
    var goalAlerts = true
    var weeklySummary = false
    var billReminders = true
    var faceIDLock = false

    enum CodingKeys: String, CodingKey {
        case currency
        case monthStartDay = "month_start_day"
        case budgetAlerts = "budget_alerts"
        case goalAlerts = "goal_alerts"
        case weeklySummary = "weekly_summary"
        case billReminders = "bill_reminders"
        case faceIDLock = "face_id_lock"
    }

    init() {}

    init(from decoder: Decoder) throws {
        let container = try decoder.container(keyedBy: CodingKeys.self)
        let defaults = UserPreferences()
        currency = (try? container.decodeIfPresent(String.self, forKey: .currency)) ?? defaults.currency
        let day = (try? container.decodeIfPresent(Int.self, forKey: .monthStartDay)) ?? defaults.monthStartDay
        monthStartDay = Self.monthStartDays.contains(day) ? day : defaults.monthStartDay
        budgetAlerts = (try? container.decodeIfPresent(Bool.self, forKey: .budgetAlerts)) ?? defaults.budgetAlerts
        goalAlerts = (try? container.decodeIfPresent(Bool.self, forKey: .goalAlerts)) ?? defaults.goalAlerts
        weeklySummary = (try? container.decodeIfPresent(Bool.self, forKey: .weeklySummary)) ?? defaults.weeklySummary
        billReminders = (try? container.decodeIfPresent(Bool.self, forKey: .billReminders)) ?? defaults.billReminders
        faceIDLock = (try? container.decodeIfPresent(Bool.self, forKey: .faceIDLock)) ?? defaults.faceIDLock
    }
}

// MARK: - Request bodies
// The backend rejects unknown fields (Validation.cc requireOnlyFields), so these
// contain exactly the accepted keys. Optional properties are omitted when nil.

struct RegisterRequest: Encodable {
    let name: String
    let email: String
    let password: String
    /// Without one the backend assigns `user_<id>`.
    var username: String?
}

struct LoginRequest: Encodable {
    let email: String
    let password: String
}

struct ProfileUpdateRequest: Encodable {
    var name: String?
    /// Send only when changed: the backend rejects generated `user_<id>` names as input.
    var username: String?
    var preferences: UserPreferences?
}

struct GroupCreateRequest: Encodable {
    let name: String
}

/// The backend requires exactly one of the two.
struct MemberLookupRequest: Encodable {
    var email: String?
    var username: String?
}

struct ExpenseCreateRequest: Encodable {
    let title: String
    var description: String?
    let amountCents: Int64
    let paidByUserId: Int64
    let splits: [APIExpenseSplit]

    enum CodingKeys: String, CodingKey {
        case title, description, splits
        case amountCents = "amount_cents"
        case paidByUserId = "paid_by_user_id"
    }
}

struct SettlementCreateRequest: Encodable {
    let fromUserId: Int64
    let toUserId: Int64
    let amountCents: Int64

    enum CodingKeys: String, CodingKey {
        case fromUserId = "from_user_id"
        case toUserId = "to_user_id"
        case amountCents = "amount_cents"
    }
}

// MARK: - Groups and shared expenses
// Mirrors GroupService.cc, ExpenseService.cc, BalanceService.cc, SettlementService.cc and
// ReceiptController.cc. Money is always integer cents; see backend/docs/shared-expenses-api.md.

/// One page of a list route.
/// A user's own (non-group) expense from /api/v1/personal-expenses.
struct APIPersonalExpense: Decodable, Identifiable, Equatable {
    let id: Int64
    let title: String
    /// Lowercase name matching `TransactionCategory`, e.g. "dining".
    let category: String
    let amountCents: Int64
    /// Calendar day as "YYYY-MM-DD".
    let date: String
    let createdAt: String
    /// "expense" or "income".
    var type: String = EntryType.expense.rawValue
    /// Where the entry came from: "personal", "recurring", "group_share" or
    /// "group_settlement". Optional so a server that doesn't send it still decodes.
    var sourceType: String? = nil
    /// The budget this entry is explicitly counted in, if any.
    var budgetId: Int64? = nil

    var isIncome: Bool { type == EntryType.income.rawValue }

    /// The entry's origin. Anything unrecognised counts as a personal entry, so a
    /// newer backend can add a source without breaking the screen.
    var source: EntrySource { EntrySource(rawValue: sourceType ?? "") ?? .personal }

    /// False for the entries the server owns: a share of a group expense, or a
    /// historical settlement entry. Editing either is refused with
    /// `group_share_immutable` / `settlement_expense_immutable`.
    var isEditable: Bool { source.isEditable }

    enum CodingKeys: String, CodingKey {
        case id, title, category, date, type
        case amountCents = "amount_cents"
        case createdAt = "created_at"
        case sourceType = "source_type"
        case budgetId = "budget_id"
    }
}

// MARK: - Categories, import and filters
// Mirrors CategoryService.cc and TransactionImportService.cc; see backend/docs/categories-api.md
// and backend/docs/import-api.md.

/// One of the user's own spending categories from /api/v1/categories.
struct APICategory: Decodable, Identifiable, Equatable {
    let id: Int64
    /// What entries, recurring bills and budgets store, e.g. "custom_12".
    let key: String
    let name: String
    /// An SF Symbol from `CategoryPalette.icons`.
    let icon: String
    /// A name from `CategoryPalette.colors`.
    let color: String
    let createdAt: String

    enum CodingKeys: String, CodingKey {
        case id, key, name, icon, color
        case createdAt = "created_at"
    }
}

struct CategoryRequest: Encodable, Equatable {
    var name: String
    var icon: String
    var color: String
}

struct TransactionImportRequest: Encodable {
    let csv: String
    let dryRun: Bool

    enum CodingKeys: String, CodingKey {
        case csv
        case dryRun = "dry_run"
    }
}

/// The answer to POST /api/v1/personal-expenses/import, for a preview (`dryRun`) or a save.
struct APIImportResult: Decodable, Equatable {
    struct Row: Decodable, Equatable, Identifiable {
        /// Line in the file, counting the header as line 1.
        let line: Int
        /// "ready" (preview), "imported", "duplicate" or "error".
        let status: String
        /// Why a row was skipped, or a note such as an unknown category going to Other.
        let message: String
        var title: String? = nil
        var category: String? = nil
        var date: String? = nil
        var type: String? = nil
        var amountCents: Int64? = nil

        var id: Int { line }
        var isSkipped: Bool { status == "error" || status == "duplicate" }

        enum CodingKeys: String, CodingKey {
            case line, status, message, title, category, date, type
            case amountCents = "amount_cents"
        }
    }

    let dryRun: Bool
    let totalRows: Int
    let readyCount: Int
    let importedCount: Int
    let duplicateCount: Int
    let errorCount: Int
    let rows: [Row]

    enum CodingKeys: String, CodingKey {
        case rows
        case dryRun = "dry_run"
        case totalRows = "total_rows"
        case readyCount = "ready_count"
        case importedCount = "imported_count"
        case duplicateCount = "duplicate_count"
        case errorCount = "error_count"
    }
}

/// The Transactions filter sheet. Each field left nil is not filtered on; the backend applies
/// the rest (GET /api/v1/personal-expenses?category=&source=&from=&to=).
struct TransactionFilters: Equatable {
    var category: TransactionCategory? = nil
    var source: EntrySource? = nil
    /// "YYYY-MM-DD", inclusive.
    var from: String? = nil
    var to: String? = nil

    var isActive: Bool { activeCount > 0 }
    var activeCount: Int {
        [category != nil, source != nil, from != nil || to != nil].filter { $0 }.count
    }

    var queryItems: [URLQueryItem] {
        var items: [URLQueryItem] = []
        if let category { items.append(URLQueryItem(name: "category", value: category.rawValue)) }
        if let source { items.append(URLQueryItem(name: "source", value: source.rawValue)) }
        if let from { items.append(URLQueryItem(name: "from", value: from)) }
        if let to { items.append(URLQueryItem(name: "to", value: to)) }
        return items
    }
}

// MARK: - Budgets
// Mirrors BudgetService.cc; see backend/docs/budgets-api.md and reports-api.md.

/// "weekly" (Monday to Sunday, UTC) or "monthly".
enum BudgetFrequency: String, CaseIterable, Identifiable, Codable {
    case weekly, monthly

    var id: Self { self }
    var title: String { rawValue.capitalized }

    init(serverName: String) {
        self = BudgetFrequency(rawValue: serverName) ?? .monthly
    }
}

struct APIBudget: Decodable, Identifiable, Equatable {
    struct Category: Codable, Equatable {
        let category: String
        let plannedAmountCents: Int64

        enum CodingKeys: String, CodingKey {
            case category
            case plannedAmountCents = "planned_amount_cents"
        }
    }

    let id: Int64
    let name: String
    let frequency: String
    let categories: [Category]

    var budgetFrequency: BudgetFrequency { BudgetFrequency(serverName: frequency) }
    var plannedCents: Int64 { categories.reduce(0) { $0 + $1.plannedAmountCents } }
}

/// Body for creating or replacing a budget. Must contain `other`; categories can't repeat.
struct BudgetRequest: Encodable, Equatable {
    let name: String
    let frequency: String
    let categories: [APIBudget.Category]
}

// MARK: - Spending by category

/// GET /api/v1/spending/by-category?from=&to=. See backend/docs/spending-by-category-api.md.
struct APICategorySpending: Decodable, Equatable {
    struct Item: Decodable, Equatable {
        let category: String
        let amountCents: Int64
        /// Share of `totalCents`, one decimal place (e.g. 52.6).
        let percent: Double
        let entryCount: Int

        enum CodingKeys: String, CodingKey {
            case category, percent
            case amountCents = "amount_cents"
            case entryCount = "entry_count"
        }
    }

    let from: String
    let to: String
    let totalCents: Int64
    let entryCount: Int
    /// Largest first; only categories with spending in the range.
    let categories: [Item]

    enum CodingKeys: String, CodingKey {
        case from, to, categories
        case totalCents = "total_cents"
        case entryCount = "entry_count"
    }
}

// MARK: - Savings goals
// Mirrors SavingsGoalService.cc; see backend/docs/savings-goals-api.md.

struct APISavingsGoal: Decodable, Identifiable, Equatable {
    let id: Int64
    let name: String
    let targetAmountCents: Int64
    /// "YYYY-MM-DD".
    let targetDate: String
    let createdAt: String
    let savedCents: Int64
    let remainingCents: Int64
    /// Whole percent, rounded down; may exceed 100.
    let percentComplete: Int
    let isComplete: Bool
    let contributionCount: Int
    let daysLeft: Int
    let weeklyNeededCents: Int64

    enum CodingKeys: String, CodingKey {
        case id, name
        case targetAmountCents = "target_amount_cents"
        case targetDate = "target_date"
        case createdAt = "created_at"
        case savedCents = "saved_cents"
        case remainingCents = "remaining_cents"
        case percentComplete = "percent_complete"
        case isComplete = "is_complete"
        case contributionCount = "contribution_count"
        case daysLeft = "days_left"
        case weeklyNeededCents = "weekly_needed_cents"
    }
}

/// Body for creating or replacing a goal. A new goal's date must be today or later (UTC).
struct SavingsGoalRequest: Encodable, Equatable {
    let name: String
    let targetAmountCents: Int64
    let targetDate: String

    enum CodingKeys: String, CodingKey {
        case name
        case targetAmountCents = "target_amount_cents"
        case targetDate = "target_date"
    }
}

/// Money put toward a goal (story #13). See backend/docs/goal-contributions-api.md.
struct APIGoalContribution: Decodable, Identifiable, Equatable {
    let id: Int64
    let goalId: Int64
    let amountCents: Int64
    /// "YYYY-MM-DD", today or earlier (UTC).
    let date: String
    let note: String?
    let createdAt: String

    enum CodingKeys: String, CodingKey {
        case id, date, note
        case goalId = "goal_id"
        case amountCents = "amount_cents"
        case createdAt = "created_at"
    }
}

/// Body for adding a contribution; `note` is omitted when nil.
struct GoalContributionRequest: Encodable, Equatable {
    let amountCents: Int64
    let date: String
    var note: String? = nil

    enum CodingKeys: String, CodingKey {
        case date, note
        case amountCents = "amount_cents"
    }
}

/// POST /savings-goals/{id}/contributions answers with both, so progress updates at once.
struct APIContributionResult: Decodable {
    let contribution: APIGoalContribution
    let goal: APISavingsGoal
}

// MARK: - Notifications

/// A budget or goal alert from GET /api/v1/notifications (stories #9 and #13).
struct APINotification: Decodable, Identifiable, Equatable {
    static let budgetWarningType = "budget_80_percent"
    static let budgetReachedType = "budget_100_percent"

    let id: Int64
    /// e.g. "budget_80_percent", "budget_100_percent", "goal_80_percent", "goal_100_percent".
    let type: String
    let message: String
    let isRead: Bool
    let createdAt: String

    /// The budget alerts shown on the Budgets screen (story #9); goal alerts only go to the bell.
    var isBudgetAlert: Bool {
        type == Self.budgetWarningType || type == Self.budgetReachedType
    }

    enum CodingKeys: String, CodingKey {
        case id, type, message
        case isRead = "is_read"
        case createdAt = "created_at"
    }
}

/// Body for adding or editing a personal expense; an edit replaces every field.
struct PersonalExpenseRequest: Encodable, Equatable {
    let title: String
    let category: String
    let amountCents: Int64
    let date: String
    var type: String = EntryType.expense.rawValue
    /// Omitted when nil, which leaves the entry unbudgeted. Income can't be budgeted.
    var budgetId: Int64? = nil

    enum CodingKeys: String, CodingKey {
        case title, category, date, type
        case amountCents = "amount_cents"
        case budgetId = "budget_id"
    }
}

/// A bill paid on a schedule. Mirrors RecurringExpenseService.cc; see backend/docs/recurring-expenses-api.md.
struct APIRecurringExpense: Decodable, Identifiable, Equatable {
    let id: Int64
    let title: String
    let category: String
    let amountCents: Int64
    /// "weekly", "biweekly", "monthly" or "yearly".
    let frequency: String
    /// The first due date, "YYYY-MM-DD".
    let startDate: String
    /// Calculated by the server: the first due date on or after today.
    let nextDueDate: String
    let createdAt: String

    enum CodingKeys: String, CodingKey {
        case id, title, category, frequency
        case amountCents = "amount_cents"
        case startDate = "start_date"
        case nextDueDate = "next_due_date"
        case createdAt = "created_at"
    }
}

/// Body for registering or editing a recurring expense; an edit replaces every field.
struct RecurringExpenseRequest: Encodable, Equatable {
    let title: String
    let category: String
    let amountCents: Int64
    let frequency: String
    let startDate: String

    enum CodingKeys: String, CodingKey {
        case title, category, frequency
        case amountCents = "amount_cents"
        case startDate = "start_date"
    }
}

struct APIBudgetReport: Decodable, Equatable {
    struct Line: Decodable, Equatable {
        let category: String?
        let plannedAmountCents: Int64
        let actualAmountCents: Int64
        let differenceCents: Int64

        enum CodingKeys: String, CodingKey {
            case category
            case plannedAmountCents = "planned_amount_cents"
            case actualAmountCents = "actual_amount_cents"
            case differenceCents = "difference_cents"
        }
    }

    let period: String
    let budgetId: Int64
    let budgetName: String
    let categories: [Line]
    let totals: Line
    /// Set only by the weekly report route.
    var weekStart: String? = nil
    var weekEnd: String? = nil

    enum CodingKeys: String, CodingKey {
        case period, categories, totals
        case budgetId = "budget_id"
        case budgetName = "budget_name"
        case weekStart = "week_start"
        case weekEnd = "week_end"
    }
}

struct APIMonthEndReport: Decodable, Equatable {
    struct CategoryTotal: Decodable, Equatable {
        let category: String
        let amountCents: Int64

        enum CodingKeys: String, CodingKey {
            case category
            case amountCents = "amount_cents"
        }
    }

    struct GroupActivity: Decodable, Equatable, Identifiable {
        let groupId: Int64
        let name: String
        let expenseCount: Int64
        let groupSpentCents: Int64
        let yourShareCents: Int64
        let settlementsPaidCents: Int64
        let settlementsReceivedCents: Int64
        let netCents: Int64

        var id: Int64 { groupId }

        enum CodingKeys: String, CodingKey {
            case name
            case groupId = "group_id"
            case expenseCount = "expense_count"
            case groupSpentCents = "group_spent_cents"
            case yourShareCents = "your_share_cents"
            case settlementsPaidCents = "settlements_paid_cents"
            case settlementsReceivedCents = "settlements_received_cents"
            case netCents = "net_cents"
        }
    }

    let month: String
    let incomeCents: Int64
    let spentCents: Int64
    let netCents: Int64
    let previousMonthSpentCents: Int64
    let spendingByCategory: [CategoryTotal]
    let budgets: [APIBudgetReport]
    let groups: [GroupActivity]

    enum CodingKeys: String, CodingKey {
        case month, budgets, groups
        case incomeCents = "income_cents"
        case spentCents = "spent_cents"
        case netCents = "net_cents"
        case previousMonthSpentCents = "previous_month_spent_cents"
        case spendingByCategory = "spending_by_category"
    }
}

struct APIPage<Item: Decodable>: Decodable {
    let items: [Item]
}

struct APIGroup: Decodable, Identifiable, Hashable {
    let id: Int64
    let name: String
    let createdByUserId: Int64
    let createdAt: String

    enum CodingKeys: String, CodingKey {
        case id, name
        case createdByUserId = "created_by_user_id"
        case createdAt = "created_at"
    }
}

struct APIGroupMember: Decodable, Identifiable, Equatable {
    let id: Int64
    let username: String
    let name: String
    let email: String
}

/// GET /api/v1/groups/{id}: the group plus its members, creator first.
struct APIGroupDetail: Decodable, Equatable {
    let id: Int64
    let name: String
    let createdByUserId: Int64
    let members: [APIGroupMember]

    enum CodingKeys: String, CodingKey {
        case id, name, members
        case createdByUserId = "created_by_user_id"
    }
}

struct APIExpenseSplit: Codable, Equatable {
    let userId: Int64
    let shareAmountCents: Int64

    enum CodingKeys: String, CodingKey {
        case userId = "user_id"
        case shareAmountCents = "share_amount_cents"
    }
}

struct APIExpense: Decodable, Identifiable, Equatable {
    let id: Int64
    let groupId: Int64
    let title: String
    let description: String
    let amountCents: Int64
    let paidByUserId: Int64
    let createdAt: String
    let splits: [APIExpenseSplit]

    enum CodingKeys: String, CodingKey {
        case id, title, description, splits
        case groupId = "group_id"
        case amountCents = "amount_cents"
        case paidByUserId = "paid_by_user_id"
        case createdAt = "created_at"
    }
}

/// One member's position. `netCents > 0` should receive money, `< 0` owes money.
struct APIBalance: Decodable, Identifiable, Equatable {
    let userId: Int64
    let username: String
    let name: String
    let paidCents: Int64
    let shareCents: Int64
    let settlementsReceivedCents: Int64
    let settlementsSentCents: Int64
    let netCents: Int64

    var id: Int64 { userId }

    enum CodingKeys: String, CodingKey {
        case username, name
        case userId = "user_id"
        case paidCents = "paid_cents"
        case shareCents = "share_cents"
        case settlementsReceivedCents = "settlements_received_cents"
        case settlementsSentCents = "settlements_sent_cents"
        case netCents = "net_cents"
    }
}

struct APIBalances: Decodable {
    let groupId: Int64
    let items: [APIBalance]

    enum CodingKeys: String, CodingKey {
        case items
        case groupId = "group_id"
    }
}

/// DELETE /api/v1/groups/{id}/members/me. `newOwnerUserId` is set only when the owner left.
struct APILeaveGroupResult: Decodable, Equatable {
    let groupId: Int64
    let userId: Int64
    let newOwnerUserId: Int64?

    enum CodingKeys: String, CodingKey {
        case groupId = "group_id"
        case userId = "user_id"
        case newOwnerUserId = "new_owner_user_id"
    }
}

/// One payment in the group's "who pays whom" plan (story #20). Making every payment in the
/// plan brings all balances to zero; the backend keeps the list as short as it can.
struct APISuggestedSettlement: Decodable, Identifiable, Equatable {
    let fromUserId: Int64
    let fromUsername: String
    let fromName: String
    let toUserId: Int64
    let toUsername: String
    let toName: String
    let amountCents: Int64

    /// Each step of the plan clears either the payer or the payee, so a pair appears only once.
    var id: String { "\(fromUserId)-\(toUserId)" }

    enum CodingKeys: String, CodingKey {
        case fromUserId = "from_user_id"
        case fromUsername = "from_username"
        case fromName = "from_name"
        case toUserId = "to_user_id"
        case toUsername = "to_username"
        case toName = "to_name"
        case amountCents = "amount_cents"
    }
}

/// GET /api/v1/groups/{id}/balances/suggested-settlements. Empty `items` means everyone is even.
struct APISuggestedSettlements: Decodable {
    let groupId: Int64
    let items: [APISuggestedSettlement]

    enum CodingKeys: String, CodingKey {
        case items
        case groupId = "group_id"
    }
}

struct APISettlement: Decodable {
    let id: Int64
    let groupId: Int64
    let fromUserId: Int64
    let toUserId: Int64
    let amountCents: Int64
    let createdAt: String
    /// Missing on servers from before story #21.
    var hasProof: Bool? = nil

    enum CodingKeys: String, CodingKey {
        case id
        case groupId = "group_id"
        case fromUserId = "from_user_id"
        case toUserId = "to_user_id"
        case amountCents = "amount_cents"
        case createdAt = "created_at"
        case hasProof = "has_proof"
    }
}

/// One payment in GET /api/v1/groups/{id}/settlements (story #21), newest first.
struct APISettlementHistoryItem: Decodable, Identifiable, Equatable {
    let id: Int64
    let groupId: Int64
    let fromUserId: Int64
    let fromName: String
    let fromUsername: String
    let toUserId: Int64
    let toName: String
    let toUsername: String
    let amountCents: Int64
    let createdAt: String
    let hasProof: Bool

    enum CodingKeys: String, CodingKey {
        case id
        case groupId = "group_id"
        case fromUserId = "from_user_id"
        case fromName = "from_name"
        case fromUsername = "from_username"
        case toUserId = "to_user_id"
        case toName = "to_name"
        case toUsername = "to_username"
        case amountCents = "amount_cents"
        case createdAt = "created_at"
        case hasProof = "has_proof"
    }
}

struct APISettlementHistory: Decodable {
    let groupId: Int64
    let items: [APISettlementHistoryItem]

    enum CodingKeys: String, CodingKey {
        case items
        case groupId = "group_id"
    }
}

/// POST /api/v1/groups/{id}/settlements/{settlement_id}/proof.
struct APISettlementProof: Decodable {
    let groupId: Int64
    let settlementId: Int64
    let contentType: String
    let sizeBytes: Int

    enum CodingKeys: String, CodingKey {
        case groupId = "group_id"
        case settlementId = "settlement_id"
        case contentType = "content_type"
        case sizeBytes = "size_bytes"
    }
}

struct APIReceipt: Decodable {
    let groupId: Int64
    let expenseId: Int64
    let contentType: String
    let sizeBytes: Int

    enum CodingKeys: String, CodingKey {
        case groupId = "group_id"
        case expenseId = "expense_id"
        case contentType = "content_type"
        case sizeBytes = "size_bytes"
    }
}

/// A receipt on its way to or from the server.
/// POST /api/v1/receipts/scan: the items OCR found on a receipt photo. A suggestion only;
/// see backend/docs/receipt-scan-api.md.
struct APIReceiptScan: Decodable, Equatable {
    struct Item: Decodable, Equatable {
        let name: String
        /// Dollars, unlike the cents used everywhere else.
        let price: Double
        /// e.g. "0.290 kg @ $4.39/kg".
        var unitNote: String? = nil

        enum CodingKeys: String, CodingKey {
            case name, price
            case unitNote = "unit_note"
        }
    }

    let items: [Item]
    let rawText: String

    enum CodingKeys: String, CodingKey {
        case items
        case rawText = "raw_text"
    }
}

struct ReceiptFile: Equatable {
    /// Same limit as ReceiptStorageService.
    static let maxBytes = 5 * 1024 * 1024

    let filename: String
    let contentType: String
    let data: Data
}

/// GET /api/v1/dashboard. Mirrors DashboardService.cc; see backend/docs/dashboard-api.md.
struct APIDashboard: Decodable, Equatable {
    struct Group: Decodable, Equatable {
        let groupId: Int64
        let name: String
        let netCents: Int64

        enum CodingKeys: String, CodingKey {
            case name
            case groupId = "group_id"
            case netCents = "net_cents"
        }
    }

    let month: String
    let totalSpentCents: Int64
    let personalSpentCents: Int64
    let groupShareCents: Int64
    let totalIncomeCents: Int64
    /// Nil when the user hasn't set a budget.
    let budgetCents: Int64?
    /// Nil when there is no budget. Negative when over budget.
    let remainingBudgetCents: Int64?
    /// The budget month the monthly budget is measured over, "YYYY-MM-DD". Differs from the
    /// calendar month when the user's budget month starts on another day. Missing on older servers.
    var budgetPeriodStart: String? = nil
    var budgetPeriodEnd: String? = nil
    /// Spending in that budget month; equals `totalSpentCents` for a calendar month.
    var budgetSpentCents: Int64? = nil
    let groups: [Group]

    enum CodingKeys: String, CodingKey {
        case month, groups
        case totalSpentCents = "total_spent_cents"
        case personalSpentCents = "personal_spent_cents"
        case groupShareCents = "group_share_cents"
        case totalIncomeCents = "total_income_cents"
        case budgetCents = "budget_cents"
        case remainingBudgetCents = "remaining_budget_cents"
        case budgetPeriodStart = "budget_period_start"
        case budgetPeriodEnd = "budget_period_end"
        case budgetSpentCents = "budget_spent_cents"
    }
}

/// Error body produced by Errors.cc: {"error": {"code": "...", "message": "..."}}.
struct APIErrorEnvelope: Decodable {
    struct Body: Decodable {
        let code: String
        let message: String
    }

    let error: Body
}
