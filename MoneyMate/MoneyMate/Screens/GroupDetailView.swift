//
//  GroupDetailView.swift
//  MoneyMate
//
//  One group: balances, who pays whom, payment history (story #21), shared expenses, members,
//  and the actions on them (add member, add expense, settle up with optional proof, receipts,
//  rename, leave). The backend does all
//  the calculating and enforces the rules; the screen only offers what's allowed:
//  the owner adds members, any member can record who paid, and you leave only when even.
//

import PhotosUI
import QuickLook
import SwiftUI
import UniformTypeIdentifiers

struct GroupDetailView: View {
    private enum Sheet: Identifiable {
        case addMember, addExpense, rename
        /// `recipientId` preselects who you paid (from a suggested payment); nil lets you choose.
        case settleUp(recipientId: Int64?)
        case expense(APIExpense)
        case editExpense(APIExpense)
        case settlement(APISettlementHistoryItem)

        var id: String {
            switch self {
            case .addMember: "addMember"
            case .addExpense: "addExpense"
            case .rename: "rename"
            case .settleUp(let recipientId): "settleUp-\(recipientId.map(String.init) ?? "any")"
            case .expense(let expense): "expense-\(expense.id)"
            case .editExpense(let expense): "edit-expense-\(expense.id)"
            case .settlement(let settlement): "settlement-\(settlement.id)"
            }
        }
    }

    @Environment(SessionStore.self) private var session
    @Environment(\.scenePhase) private var scenePhase
    @Environment(\.dismiss) private var dismiss

    let group: APIGroup

    @State private var detail: APIGroupDetail?
    @State private var balances: [APIBalance] = []
    @State private var expenses: [APIExpense] = []
    @State private var settlements: [APISettlementHistoryItem] = []
    /// Nil until the first load, so the card doesn't flash "settled up" before it knows.
    @State private var suggestions: [APISuggestedSettlement]?
    @State private var errorMessage: String?
    @State private var sheet: Sheet?
    @State private var isConfirmingLeave = false
    /// Why leaving isn't possible right now; shown instead of a request that would fail.
    @State private var leaveBlockedReason: String?
    @State private var isLeaving = false
    @State private var hasLeft = false

    private var userId: Int64? { session.user?.id }
    /// Both can change while the screen is open (a rename, or the owner leaving), so they
    /// come from the latest fetch rather than the group this screen was opened with.
    private var name: String { detail?.name ?? group.name }
    private var ownerId: Int64 { detail?.createdByUserId ?? group.createdByUserId }
    private var members: [APIGroupMember] { detail?.members ?? [] }
    private var otherMembers: [APIGroupMember] { members.filter { $0.id != userId } }

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 24) {
                VStack(alignment: .leading, spacing: 6) {
                    Text(name)
                        .font(.system(size: 34, weight: .bold))
                        .foregroundStyle(Theme.navy)
                    Text(members.count == 1 ? "1 member" : "\(members.count) members")
                        .font(.system(size: 15))
                        .foregroundStyle(Theme.secondaryText)
                }

                if let errorMessage {
                    ErrorLabel(message: errorMessage)
                }

                actions

                GroupCard(title: "Balances") {
                    ForEach(balances) { BalanceRow(balance: $0, isCurrentUser: $0.userId == userId) }
                }

                if let suggestions, !otherMembers.isEmpty {
                    suggestedPayments(suggestions)
                }

                if !settlements.isEmpty {
                    GroupCard(title: "Payment History") {
                        ForEach(settlements) { settlement in
                            Button {
                                sheet = .settlement(settlement)
                            } label: {
                                SettlementRow(settlement: settlement, userId: userId)
                            }
                            .buttonStyle(.plain)
                        }
                    }
                }

                GroupCard(title: "Expenses") {
                    if expenses.isEmpty {
                        Text("No expenses yet.")
                            .font(.system(size: 14))
                            .foregroundStyle(Theme.secondaryText)
                    }
                    ForEach(expenses) { expense in
                        Button {
                            sheet = .expense(expense)
                        } label: {
                            ExpenseRow(expense: expense, payerName: displayName(expense.paidByUserId))
                        }
                        .buttonStyle(.plain)
                    }
                }

                GroupCard(title: "Members") {
                    ForEach(members) { MemberRow(member: $0, isOwner: $0.id == ownerId) }
                }
            }
            .padding(28)
            .frame(maxWidth: 820)
            .frame(maxWidth: .infinity, alignment: .leading)
        }
        .scrollIndicators(.hidden)
        .background(Theme.background)
        .refreshable { await load() }
        .task {
            await load()
            await keepInSync()
        }
        .navigationBarTitleDisplayMode(.inline)
        .toolbar {
            ToolbarItem(placement: .topBarTrailing) {
                Menu {
                    Button("Rename Group", systemImage: "pencil") { sheet = .rename }
                    Button("Leave Group", systemImage: "rectangle.portrait.and.arrow.right", role: .destructive) {
                        requestLeave()
                    }
                } label: {
                    Label("Group options", systemImage: "ellipsis.circle")
                }
                .accessibilityIdentifier("group.options")
                .disabled(detail == nil || isLeaving)
            }
        }
        .confirmationDialog("Leave \(name)?", isPresented: $isConfirmingLeave, titleVisibility: .visible) {
            Button("Leave Group", role: .destructive) { Task { await leave() } }
        } message: {
            Text(ownerId == userId
                 ? "It will disappear from your groups and another member will become the owner."
                 : "It will disappear from your groups. The owner can add you back later.")
        }
        .alert("You can't leave yet", isPresented: Binding(
            get: { leaveBlockedReason != nil },
            set: { if !$0 { leaveBlockedReason = nil } })) {
            Button("OK", role: .cancel) {}
        } message: {
            Text(leaveBlockedReason ?? "")
        }
        .sheet(item: $sheet) { sheet in
            switch sheet {
            case .addMember:
                AddMemberSheet(groupId: group.id) { await load() }
            case .rename:
                RenameGroupSheet(groupId: group.id, currentName: name) { await load() }
            case .addExpense:
                if let userId {
                    AddExpenseSheet(groupId: group.id, currentUserId: userId, members: members) { await load() }
                }
            case .settleUp(let recipientId):
                if let userId {
                    SettleUpSheet(groupId: group.id, senderId: userId, balances: balances,
                                  suggestions: suggestions ?? [], initialRecipientId: recipientId) { await load() }
                }
            case .expense(let expense):
                // Only the payer can edit, and not once someone in the split has left the group
                // (the backend refuses that), so nobody sees a button that would fail.
                ExpenseDetailSheet(expense: expense, displayName: displayName,
                                   onEdit: canEdit(expense) ? { self.sheet = .editExpense(expense) } : nil)
            case .editExpense(let expense):
                if let userId {
                    AddExpenseSheet(groupId: group.id, currentUserId: userId, members: members,
                                    existing: expense) { await load() }
                }
            case .settlement(let settlement):
                SettlementDetailSheet(settlement: settlement, userId: userId) { await load() }
            }
        }
    }

    private var actions: some View {
        ViewThatFits(in: .horizontal) {
            HStack(spacing: 12) { actionButtons }
            VStack(alignment: .leading, spacing: 12) { actionButtons }
        }
    }

    @ViewBuilder
    private var actionButtons: some View {
        Button {
            sheet = .addExpense
        } label: {
            Label("Add Expense", systemImage: "plus")
        }
        .buttonStyle(PrimaryButtonStyle())

        if !otherMembers.isEmpty {
            Button {
                sheet = .settleUp(recipientId: nil)
            } label: {
                Label("Settle Up", systemImage: "arrow.left.arrow.right")
            }
            .buttonStyle(PrimaryButtonStyle())
        }

        if ownerId == userId {
            Button {
                sheet = .addMember
            } label: {
                Label("Add Member", systemImage: "person.badge.plus")
            }
            .buttonStyle(PrimaryButtonStyle())
        }
    }

    /// Story #20: the fewest payments that settle the whole group, from the backend's plan.
    private func suggestedPayments(_ payments: [APISuggestedSettlement]) -> some View {
        GroupCard(title: "Who Pays Whom") {
            if payments.isEmpty {
                Text("Everyone is settled up.")
                    .font(.system(size: 14))
                    .foregroundStyle(Theme.secondaryText)
            } else {
                Text(payments.count == 1
                     ? "1 payment settles everyone up."
                     : "\(payments.count) payments settle everyone up.")
                    .font(.system(size: 13))
                    .foregroundStyle(Theme.secondaryText)
                ForEach(payments) { payment in
                    // Only the payer can record a settlement, so only they get the button.
                    SuggestedPaymentRow(payment: payment, userId: userId,
                                        onSettle: payment.fromUserId == userId
                                            ? { sheet = .settleUp(recipientId: payment.toUserId) } : nil)
                }
            }
        }
    }

    private func canEdit(_ expense: APIExpense) -> Bool {
        let memberIds = Set(members.map(\.id))
        return expense.paidByUserId == userId && expense.splits.allSatisfy { memberIds.contains($0.userId) }
    }

    /// The backend only lets you leave at a zero balance and never as the last member,
    /// so explain those cases up front instead of sending a request that would fail.
    private func requestLeave() {
        let myNet = balances.first { $0.userId == userId }?.netCents ?? 0
        if otherMembers.isEmpty {
            leaveBlockedReason = "You're the only member of this group."
        } else if myNet != 0 {
            leaveBlockedReason = "\(BalanceText.summary(netCents: myNet)) in this group. "
                + "Settle up first so everyone's balances still add up."
        } else {
            isConfirmingLeave = true
        }
    }

    private func leave() async {
        isLeaving = true
        defer { isLeaving = false }
        do {
            try await session.leaveGroup(id: group.id)
            hasLeft = true
            dismiss()
        } catch {
            errorMessage = error.localizedDescription
        }
    }

    private func displayName(_ id: Int64) -> String {
        if id == userId { return "You" }
        return members.first { $0.id == id }?.name ?? "Former member"
    }

    /// How often the open group re-fetches, so changes made by other members (expenses,
    /// settlements, new members) appear without pulling to refresh. Story #19 asks for
    /// balances to update within 2 seconds; one second leaves room for the request itself.
    static let syncInterval: Duration = .seconds(1)

    private func keepInSync() async {
        while true {
            do {
                try await Task.sleep(for: Self.syncInterval)
            } catch {
                return  // The screen went away.
            }
            // Don't change the data behind an open form, and stay quiet in the background.
            guard !hasLeft else { return }
            guard sheet == nil, scenePhase == .active else { continue }
            await load()
        }
    }

    private func load() async {
        do {
            async let loadedDetail = session.group(id: group.id)
            async let loadedBalances = session.balances(groupId: group.id)
            async let loadedExpenses = session.expenses(groupId: group.id)
            async let loadedSuggestions = session.suggestedSettlements(groupId: group.id)
            async let loadedSettlements = session.settlements(groupId: group.id)
            let (newDetail, newBalances, newExpenses, newSuggestions, newSettlements) =
                try await (loadedDetail, loadedBalances, loadedExpenses, loadedSuggestions, loadedSettlements)
            // Assign only what changed, so a sync that finds nothing new doesn't redraw the screen.
            if detail != newDetail { detail = newDetail }
            if balances != newBalances { balances = newBalances }
            if expenses != newExpenses { expenses = newExpenses }
            if suggestions != newSuggestions { suggestions = newSuggestions }
            if settlements != newSettlements { settlements = newSettlements }
            if errorMessage != nil { errorMessage = nil }
        } catch where !error.isCancellation {
            errorMessage = error.localizedDescription
        } catch {}
    }
}

// MARK: - Rows

private struct GroupCard<Content: View>: View {
    let title: String
    @ViewBuilder let content: Content

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text(title)
                .font(.system(size: 18, weight: .bold))
                .foregroundStyle(Theme.navy)
            content
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .cardStyle()
    }
}

private struct BalanceRow: View {
    let balance: APIBalance
    let isCurrentUser: Bool

    var body: some View {
        HStack {
            VStack(alignment: .leading, spacing: 2) {
                Text(isCurrentUser ? "You" : balance.name)
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundStyle(Theme.navy)
                Text("Paid \(amount(balance.paidCents)) · Share \(amount(balance.shareCents))")
                    .font(.system(size: 12))
                    .foregroundStyle(Theme.secondaryText)
            }
            Spacer(minLength: 8)
            Text(statusText)
                .font(.system(size: 14, weight: .semibold))
                .foregroundStyle(BalanceText.color(netCents: balance.netCents))
                .multilineTextAlignment(.trailing)
        }
    }

    private var statusText: String {
        if isCurrentUser { return BalanceText.summary(netCents: balance.netCents) }
        if balance.netCents > 0 { return "Gets back \(amount(balance.netCents))" }
        if balance.netCents < 0 { return "Owes \(amount(-balance.netCents))" }
        return "Settled up"
    }

    private func amount(_ cents: Int64) -> String {
        Money.decimal(cents).currency()
    }
}

private struct SuggestedPaymentRow: View {
    let payment: APISuggestedSettlement
    let userId: Int64?
    let onSettle: (() -> Void)?

    var body: some View {
        HStack(spacing: 12) {
            Image(systemName: "arrow.right.circle.fill")
                .font(.system(size: 22))
                .foregroundStyle(involvesYou ? Theme.purple : Theme.secondaryText.opacity(0.6))
            Text(sentence)
                .font(.system(size: 15, weight: involvesYou ? .semibold : .regular))
                .foregroundStyle(Theme.navy)
            Spacer(minLength: 8)
            Text(Money.decimal(payment.amountCents).currency())
                .font(.system(size: 15, weight: .semibold))
                .foregroundStyle(Theme.navy)
            if let onSettle {
                Button("Settle", action: onSettle)
                    .font(.system(size: 14, weight: .semibold))
                    .buttonStyle(.bordered)
                    .accessibilityIdentifier("suggested.settle.\(payment.toUserId)")
            }
        }
    }

    private var involvesYou: Bool { payment.fromUserId == userId || payment.toUserId == userId }

    private var sentence: String {
        if payment.fromUserId == userId { return "You pay \(payment.toName)" }
        if payment.toUserId == userId { return "\(payment.fromName) pays you" }
        return "\(payment.fromName) pays \(payment.toName)"
    }
}

private struct ExpenseRow: View {
    let expense: APIExpense
    let payerName: String

    var body: some View {
        HStack(spacing: 14) {
            CategoryIcon(systemName: "doc.plaintext.fill", color: Theme.orange, size: 38)
            VStack(alignment: .leading, spacing: 2) {
                Text(expense.title)
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundStyle(Theme.navy)
                Text(subtitle)
                    .font(.system(size: 12))
                    .foregroundStyle(Theme.secondaryText)
            }
            Spacer(minLength: 8)
            Text(Money.decimal(expense.amountCents).currency())
                .font(.system(size: 15, weight: .semibold))
                .foregroundStyle(Theme.navy)
        }
        .contentShape(Rectangle())
    }

    private var subtitle: String {
        let paid = payerName == "You" ? "You paid" : "\(payerName) paid"
        guard let date = expense.createdAt.backendDate else { return paid }
        return "\(paid) · \(date.formatted(date: .abbreviated, time: .omitted))"
    }
}

private struct SettlementRow: View {
    let settlement: APISettlementHistoryItem
    let userId: Int64?

    var body: some View {
        HStack(spacing: 14) {
            CategoryIcon(systemName: "arrow.left.arrow.right", color: Theme.teal, size: 38)
            VStack(alignment: .leading, spacing: 2) {
                Text(SettlementText.title(settlement, userId: userId))
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundStyle(Theme.navy)
                Text(SettlementText.subtitle(settlement))
                    .font(.system(size: 12))
                    .foregroundStyle(Theme.secondaryText)
            }
            Spacer(minLength: 8)
            if settlement.hasProof {
                Image(systemName: "paperclip")
                    .foregroundStyle(Theme.secondaryText)
                    .accessibilityLabel("Has proof")
            }
            Text(Money.decimal(settlement.amountCents).currency())
                .font(.system(size: 15, weight: .semibold))
                .foregroundStyle(Theme.navy)
        }
        .contentShape(Rectangle())
    }
}

private struct MemberRow: View {
    let member: APIGroupMember
    let isOwner: Bool

    var body: some View {
        HStack(spacing: 14) {
            CategoryIcon(systemName: "person.fill", color: Theme.purple, size: 38)
            VStack(alignment: .leading, spacing: 2) {
                Text(member.name)
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundStyle(Theme.navy)
                Text("@\(member.username)")
                    .font(.system(size: 12))
                    .foregroundStyle(Theme.secondaryText)
            }
            Spacer()
            if isOwner {
                Text("Owner")
                    .font(.system(size: 12, weight: .semibold))
                    .foregroundStyle(Theme.purple)
            }
        }
    }
}

// MARK: - Add member

private struct AddMemberSheet: View {
    @Environment(SessionStore.self) private var session
    @Environment(\.dismiss) private var dismiss

    let groupId: Int64
    let onAdded: () async -> Void
    @State private var identifier = ""
    @State private var errorMessage: String?
    @State private var isSaving = false

    var body: some View {
        FormSheet(title: "Add Member", saveTitle: "Add", isSaving: isSaving, errorMessage: errorMessage) {
            Section {
                TextField("Email or username", text: $identifier)
                    .textInputAutocapitalization(.never)
                    .autocorrectionDisabled()
                    .keyboardType(.emailAddress)
            } footer: {
                Text("They need a MoneyMate account already.")
            }
        } onSave: {
            await save()
        }
    }

    private func save() async {
        let trimmed = identifier.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty else {
            errorMessage = "Enter an email or username."
            return
        }
        let lookup = trimmed.contains("@") ? MemberLookupRequest(email: trimmed) : MemberLookupRequest(username: trimmed)
        isSaving = true
        defer { isSaving = false }
        do {
            try await session.addMember(groupId: groupId, lookup: lookup)
            await onAdded()
            dismiss()
        } catch {
            errorMessage = error.localizedDescription
        }
    }
}

// MARK: - Add expense

private struct AddExpenseSheet: View {
    private enum SplitMode: String, CaseIterable, Identifiable {
        case equal = "Equally"
        case custom = "Custom"

        var id: Self { self }
    }

    @Environment(SessionStore.self) private var session
    @Environment(\.dismiss) private var dismiss

    let groupId: Int64
    let currentUserId: Int64
    let members: [APIGroupMember]
    /// When set, the form edits this expense instead of adding a new one.
    let existing: APIExpense?
    let onAdded: () async -> Void

    @State private var paidByUserId: Int64
    @State private var didPrefill = false
    @State private var title = ""
    @State private var description = ""
    @State private var amount = ""
    @State private var mode: SplitMode = .equal
    @State private var excluded: Set<Int64> = []
    @State private var customAmounts: [Int64: String] = [:]
    @State private var errorMessage: String?
    @State private var isSaving = false

    // Receipt: a photo or camera scan, read by the backend's OCR into editable items.
    @State private var receiptImage: UIImage?
    @State private var receiptFile: ReceiptFile?
    @State private var receiptItems: [ReceiptLineItem] = []
    @State private var photoItem: PhotosPickerItem?
    @State private var isShowingCamera = false
    @State private var isReadingReceipt = false
    @State private var receiptMessage: String?
    /// Set once the expense is saved but its receipt didn't upload, so Save only retries that.
    @State private var savedExpenseId: Int64?

    init(groupId: Int64, currentUserId: Int64, members: [APIGroupMember],
         existing: APIExpense? = nil, onAdded: @escaping () async -> Void) {
        self.groupId = groupId
        self.currentUserId = currentUserId
        self.members = members
        self.existing = existing
        self.onAdded = onAdded
        _paidByUserId = State(initialValue: existing?.paidByUserId ?? currentUserId)
    }

    var body: some View {
        FormSheet(title: existing == nil ? "Add Expense" : "Edit Expense",
                  isSaving: isSaving || isReadingReceipt, errorMessage: errorMessage) {
            receiptSection

            if !receiptItems.isEmpty {
                itemsSection
            }

            Section {
                TextField("Title", text: $title)
                TextField("Amount", text: $amount)
                    .keyboardType(.decimalPad)
                TextField("Description (optional)", text: $description)
                if existing == nil {
                    Picker("Paid by", selection: $paidByUserId) {
                        ForEach(members) { member in
                            Text(payerLabel(member)).tag(member.id)
                                .accessibilityIdentifier("expense.payer.\(member.id)")
                        }
                    }
                    .pickerStyle(.menu)
                    .accessibilityIdentifier("expense.payer")
                } else {
                    LabeledContent("Paid by", value: members.first { $0.id == paidByUserId }
                        .map(payerLabel) ?? "Member #\(paidByUserId)")
                        .accessibilityIdentifier("expense.payer.readonly")
                }
            }

            Section {
                Picker("Split", selection: $mode) {
                    ForEach(SplitMode.allCases) { Text($0.rawValue).tag($0) }
                }
                .pickerStyle(.segmented)

                ForEach(members) { member in
                    switch mode {
                    case .equal:
                        Toggle(label(member), isOn: includes(member))
                            .accessibilityIdentifier("split.member.\(member.id)")
                    case .custom:
                        LabeledContent(label(member)) {
                            // An empty field shows (and gets) its share of what's left.
                            TextField(Money.text(autoShares[member.id] ?? 0), text: customAmount(member))
                                .keyboardType(.decimalPad)
                                .multilineTextAlignment(.trailing)
                                .accessibilityIdentifier("split.amount.\(member.id)")
                        }
                    }
                }
            } header: {
                Text("Split")
            } footer: {
                if mode == .custom {
                    customSplitFooter
                }
            }
        } onSave: {
            await save()
        }
        .onAppear(perform: prefill)
        .onChange(of: mode) { _, newMode in
            // People switched off under "Equally" stay out of the custom split.
            guard newMode == .custom else { return }
            for id in excluded where (customAmounts[id] ?? "").isEmpty { customAmounts[id] = "0" }
        }
        .onChange(of: receiptItems) { _, _ in applyItemSplit() }
        .onChange(of: amount) { _, _ in applyItemSplit() }
        .onChange(of: photoItem) { _, item in
            guard let item else { return }
            photoItem = nil
            Task { await usePhoto(item) }
        }
        .fullScreenCover(isPresented: $isShowingCamera) {
            ReceiptCameraScanner { image in
                isShowingCamera = false
                if let image { Task { await read(image) } }
            }
            .ignoresSafeArea()
        }
    }

    // MARK: Receipt

    @ViewBuilder
    private var receiptSection: some View {
        Section {
            if let receiptImage {
                HStack(spacing: 14) {
                    Image(uiImage: receiptImage)
                        .resizable()
                        .scaledToFill()
                        .frame(width: 56, height: 56)
                        .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
                    VStack(alignment: .leading, spacing: 3) {
                        Text("Receipt photo")
                            .font(.system(size: 15, weight: .semibold))
                        Text(isReadingReceipt ? "Reading the items…" : "Attached when you save")
                            .font(.system(size: 13))
                            .foregroundStyle(Theme.secondaryText)
                    }
                    Spacer()
                    if isReadingReceipt {
                        ProgressView()
                    } else {
                        Button("Remove", role: .destructive, action: removeReceipt)
                            .buttonStyle(.borderless)
                            .accessibilityIdentifier("receipt.remove")
                    }
                }
            }
            if ReceiptCameraScanner.isAvailable {
                Button {
                    isShowingCamera = true
                } label: {
                    Label(receiptImage == nil ? "Scan Receipt" : "Scan Again", systemImage: "doc.viewfinder")
                }
                .disabled(isReadingReceipt)
                .accessibilityIdentifier("receipt.scan")
            }
            PhotosPicker(selection: $photoItem, matching: .images) {
                Label(receiptImage == nil ? "Upload Receipt Photo" : "Choose Another Photo", systemImage: "photo")
            }
            .disabled(isReadingReceipt)
            .accessibilityIdentifier("receipt.photo")
        } header: {
            Text("Receipt")
        } footer: {
            if let receiptMessage {
                Text(receiptMessage)
            } else if receiptImage == nil {
                Text("Scan or upload a receipt and MoneyMate lists its items and fills in the amount.")
            }
        }
    }

    @ViewBuilder
    private var itemsSection: some View {
        Section {
            ForEach($receiptItems) { $item in
                ReceiptItemRow(item: $item, members: members, label: label)
            }
            .onDelete { receiptItems.remove(atOffsets: $0) }
            Button {
                receiptItems.append(ReceiptLineItem(name: "", price: ""))
            } label: {
                Label("Add Item", systemImage: "plus")
            }
            .accessibilityIdentifier("receipt.addItem")
        } header: {
            Text("Items")
        } footer: {
            itemsFooter
        }
    }

    @ViewBuilder
    private var itemsFooter: some View {
        let total = ReceiptScan.total(receiptItems)
        VStack(alignment: .leading, spacing: 6) {
            if let total {
                HStack {
                    Text("Items total \(Money.decimal(total).currency())")
                    if total > 0 && Money.cents(from: amount) != total {
                        Button("Use as amount") { amount = Money.text(total) }
                            .font(.footnote.weight(.semibold))
                            .accessibilityIdentifier("receipt.useTotal")
                    }
                }
            } else {
                Text("Fix the prices marked in red.").foregroundStyle(Theme.red)
            }
            if ReceiptScan.hasAssignedItems(receiptItems), let amountCents = Money.cents(from: amount),
               ReceiptScan.shares(totalCents: amountCents, items: receiptItems, sharers: sharers) == nil {
                Text("The items given to people come to more than the amount.").foregroundStyle(Theme.red)
            } else {
                Text("Untick lines that aren't items. Give an item to one person, or leave it Shared; tax and anything else in the amount is shared.")
            }
        }
    }

    /// Everyone in the split who shares the items not given to one person.
    private var sharers: [Int64] {
        members.map(\.id).filter { !excluded.contains($0) }
    }

    /// When items are given to people, the split follows them: their items, plus an equal part
    /// of everything shared.
    private func applyItemSplit() {
        guard ReceiptScan.hasAssignedItems(receiptItems), let total = Money.cents(from: amount),
              let shares = ReceiptScan.shares(totalCents: total, items: receiptItems, sharers: sharers) else { return }
        mode = .custom
        customAmounts = Dictionary(uniqueKeysWithValues: members.map { member in
            (member.id, shares[member.id].map(Money.text) ?? "0")
        })
    }

    private func usePhoto(_ item: PhotosPickerItem) async {
        guard let data = try? await item.loadTransferable(type: Data.self), let image = UIImage(data: data) else {
            receiptMessage = "That photo couldn't be opened."
            return
        }
        await read(image)
    }

    /// Keeps the photo to attach on save and asks the backend's OCR for its items.
    private func read(_ image: UIImage) async {
        guard let file = ReceiptImage.jpeg(from: image) else {
            receiptMessage = "That photo is too large to upload."
            return
        }
        receiptImage = image
        receiptFile = file
        receiptMessage = nil
        isReadingReceipt = true
        defer { isReadingReceipt = false }
        do {
            let scan = try await session.scanReceipt(image: file)
            // A newer photo replaced this one while it was being read.
            guard receiptFile == file else { return }
            receiptItems = ReceiptScan.items(from: scan)
            if receiptItems.isEmpty {
                receiptMessage = "No items found on this receipt. Enter the amount yourself; the photo is still attached."
                return
            }
            if let total = ReceiptScan.total(receiptItems), total > 0 { amount = Money.text(total) }
            if title.trimmingCharacters(in: .whitespaces).isEmpty, let suggested = ReceiptScan.suggestedTitle(from: scan.rawText) {
                title = suggested
            }
            receiptMessage = "Found \(receiptItems.count) \(receiptItems.count == 1 ? "item" : "items"). Check them below."
        } catch where !error.isCancellation {
            guard receiptFile == file else { return }
            receiptMessage = "Couldn't read the items (\(error.localizedDescription)) Enter them yourself; the photo is still attached."
        } catch {}
    }

    private func removeReceipt() {
        receiptImage = nil
        receiptFile = nil
        receiptItems = []
        receiptMessage = nil
    }

    /// Fills the form from `existing` once. An even split shows as "Equally" with the same
    /// people ticked; anything else shows as "Custom" with each person's amount.
    private func prefill() {
        guard let existing, !didPrefill else { return }
        didPrefill = true
        title = existing.title
        description = existing.description
        amount = Money.text(existing.amountCents)

        let shares = Dictionary(uniqueKeysWithValues: existing.splits.map { ($0.userId, $0.shareAmountCents) })
        let includedIds = members.map(\.id).filter { shares[$0] != nil }
        let evenShares = Dictionary(uniqueKeysWithValues:
            Money.equalSplits(amountCents: existing.amountCents, userIds: includedIds)
                .map { ($0.userId, $0.shareAmountCents) })
        if evenShares == shares {
            mode = .equal
            excluded = Set(members.map(\.id).filter { shares[$0] == nil })
        } else {
            mode = .custom
            // People left out show 0, so changing the total later doesn't pull them back in.
            customAmounts = Dictionary(uniqueKeysWithValues: members.map {
                ($0.id, shares[$0.id].map(Money.text) ?? "0")
            })
        }
    }

    private func label(_ member: APIGroupMember) -> String {
        member.id == currentUserId ? "You" : member.name
    }

    private func payerLabel(_ member: APIGroupMember) -> String {
        member.id == currentUserId ? "You" : "\(member.name) (@\(member.username))"
    }

    private func includes(_ member: APIGroupMember) -> Binding<Bool> {
        Binding {
            !excluded.contains(member.id)
        } set: { isIncluded in
            if isIncluded { excluded.remove(member.id) } else { excluded.insert(member.id) }
        }
    }

    /// What each empty custom field gets: the total minus the typed amounts, shared equally.
    private var autoShares: [Int64: Int64] {
        SplitAutofill.autoShares(totalCents: Money.cents(from: amount), memberIds: members.map(\.id),
                                 typed: customAmounts)
    }

    @ViewBuilder
    private var customSplitFooter: some View {
        let typed = SplitAutofill.typedCents(customAmounts)
        let total = Money.cents(from: amount)
        if let total, typed > total {
            Text("The amounts you typed are \(Money.decimal(typed - total).currency()) more than the total.")
                .foregroundStyle(Theme.red)
        } else {
            Text("Type an amount for anyone paying a different share; the rest is split equally between everyone else. Clear a field to share it again, or type 0 to leave someone out.")
        }
    }

    private func customAmount(_ member: APIGroupMember) -> Binding<String> {
        Binding {
            customAmounts[member.id] ?? ""
        } set: {
            customAmounts[member.id] = $0
        }
    }

    /// Nil with `errorMessage` set when the split can't be sent.
    private func makeSplits(amountCents: Int64) -> [APIExpenseSplit]? {
        switch mode {
        case .equal:
            let ids = members.map(\.id).filter { !excluded.contains($0) }
            guard !ids.isEmpty else {
                errorMessage = "Choose at least one person to split with."
                return nil
            }
            let splits = Money.equalSplits(amountCents: amountCents, userIds: ids)
            if splits.isEmpty { errorMessage = "The amount is too small to split between \(ids.count) people." }
            return splits.isEmpty ? nil : splits
        case .custom:
            let shares = SplitAutofill.autoShares(totalCents: amountCents, memberIds: members.map(\.id),
                                                  typed: customAmounts)
            var splits: [APIExpenseSplit] = []
            for member in members {
                let text = (customAmounts[member.id] ?? "").trimmingCharacters(in: .whitespaces)
                let cents: Int64
                if text.isEmpty {
                    cents = shares[member.id] ?? 0
                } else if SplitAutofill.isZero(text) {
                    cents = 0
                } else if let typed = Money.cents(from: text) {
                    cents = typed
                } else {
                    errorMessage = "Enter a valid amount for \(label(member))."
                    return nil
                }
                // The backend needs positive shares; someone with nothing to pay isn't in the split.
                if cents > 0 { splits.append(APIExpenseSplit(userId: member.id, shareAmountCents: cents)) }
            }
            guard !splits.isEmpty else {
                errorMessage = "Choose at least one person to split with."
                return nil
            }
            guard splits.reduce(0, { $0 + $1.shareAmountCents }) == amountCents else {
                errorMessage = "The custom amounts must add up to \(Money.decimal(amountCents).currency())."
                return nil
            }
            return splits
        }
    }

    private func save() async {
        // The expense saved but its receipt didn't upload: only retry the upload.
        if let savedExpenseId {
            await attachReceipt(to: savedExpenseId)
            return
        }
        let trimmedTitle = title.trimmingCharacters(in: .whitespacesAndNewlines)
        // Items from a receipt go after anything the user wrote, replacing an older item list.
        let note = description.components(separatedBy: "Receipt items:").first ?? description
        let trimmedDescription = receiptItems.isEmpty
            ? description.trimmingCharacters(in: .whitespacesAndNewlines)
            : ReceiptScan.description(receiptItems, note: note)
        // Same limits as Validation.cc validateExpenseCreate (measured in UTF-8 bytes).
        guard !trimmedTitle.isEmpty, trimmedTitle.utf8.count <= 100 else {
            errorMessage = "Title must be 1 to 100 characters."
            return
        }
        guard trimmedDescription.utf8.count <= 1000 else {
            errorMessage = "Description must be at most 1000 characters."
            return
        }
        guard let amountCents = Money.cents(from: amount) else {
            errorMessage = "Enter a valid amount, like 12.50."
            return
        }
        if !receiptItems.isEmpty && ReceiptScan.total(receiptItems) == nil {
            errorMessage = "Fix the item prices marked in red, or delete those items."
            return
        }
        if ReceiptScan.hasAssignedItems(receiptItems)
            && ReceiptScan.shares(totalCents: amountCents, items: receiptItems, sharers: sharers) == nil {
            errorMessage = "The items given to people come to more than the amount."
            return
        }
        guard let splits = makeSplits(amountCents: amountCents) else { return }

        errorMessage = nil
        isSaving = true
        defer { isSaving = false }
        do {
            let request = ExpenseCreateRequest(
                title: trimmedTitle,
                description: trimmedDescription.isEmpty ? nil : trimmedDescription,
                amountCents: amountCents,
                paidByUserId: paidByUserId,
                splits: splits)
            let expenseId: Int64
            if let existing {
                try await session.updateExpense(groupId: groupId, expenseId: existing.id, expense: request)
                expenseId = existing.id
            } else {
                expenseId = try await session.createExpense(groupId: groupId, expense: request).id
            }
            if receiptFile != nil {
                savedExpenseId = expenseId
                await attachReceipt(to: expenseId)
                return
            }
            await onAdded()
            dismiss()
        } catch {
            errorMessage = error.localizedDescription
        }
    }

    private func attachReceipt(to expenseId: Int64) async {
        guard let receiptFile else { return }
        isSaving = true
        defer { isSaving = false }
        do {
            try await session.uploadReceipt(groupId: groupId, expenseId: expenseId, file: receiptFile)
            await onAdded()
            dismiss()
        } catch {
            errorMessage = "The expense was saved, but the receipt couldn't be attached: \(error.localizedDescription) "
                + "Tap Save to try again, or Cancel to keep the expense without it."
        }
    }
}

/// One editable receipt line: include it, fix its name or price, and say who it's for.
private struct ReceiptItemRow: View {
    @Binding var item: ReceiptLineItem
    let members: [APIGroupMember]
    let label: (APIGroupMember) -> String

    private var assigneeTitle: String {
        guard let id = item.assignee, let member = members.first(where: { $0.id == id }) else { return "Shared" }
        return label(member)
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            HStack(spacing: 10) {
                Button {
                    item.isIncluded.toggle()
                } label: {
                    Image(systemName: item.isIncluded ? "checkmark.circle.fill" : "circle")
                        .font(.system(size: 20))
                        .foregroundStyle(item.isIncluded ? Theme.purple : Theme.secondaryText)
                }
                .buttonStyle(.borderless)
                .accessibilityLabel(item.isIncluded ? "Included" : "Left out")
                TextField("Item", text: $item.name)
                    .foregroundStyle(item.isIncluded ? Theme.navy : Theme.secondaryText)
                TextField("0.00", text: $item.price)
                    .keyboardType(.decimalPad)
                    .multilineTextAlignment(.trailing)
                    .frame(width: 80)
                    .foregroundStyle(item.isIncluded && item.cents == nil ? Theme.red : Theme.navy)
            }
            HStack {
                if let note = item.unitNote {
                    Text(note)
                        .font(.system(size: 12))
                        .foregroundStyle(Theme.secondaryText)
                }
                Spacer()
                Menu {
                    Button("Shared") { item.assignee = nil }
                    ForEach(members) { member in
                        Button(label(member)) { item.assignee = member.id }
                    }
                } label: {
                    Label(assigneeTitle, systemImage: item.assignee == nil ? "person.2.fill" : "person.fill")
                        .font(.system(size: 13, weight: .semibold))
                }
                .disabled(!item.isIncluded)
            }
        }
        .padding(.vertical, 2)
    }
}

// MARK: - Rename

private struct RenameGroupSheet: View {
    @Environment(SessionStore.self) private var session
    @Environment(\.dismiss) private var dismiss

    let groupId: Int64
    let onRenamed: () async -> Void
    @State private var name: String
    @State private var errorMessage: String?
    @State private var isSaving = false

    init(groupId: Int64, currentName: String, onRenamed: @escaping () async -> Void) {
        self.groupId = groupId
        self.onRenamed = onRenamed
        _name = State(initialValue: currentName)
    }

    var body: some View {
        FormSheet(title: "Rename Group", isSaving: isSaving, errorMessage: errorMessage) {
            Section {
                TextField("Group name", text: $name)
            } footer: {
                Text("Everyone in the group will see the new name.")
            }
        } onSave: {
            await save()
        }
    }

    private func save() async {
        let trimmed = name.trimmingCharacters(in: .whitespacesAndNewlines)
        // Same limit as Validation.cc validateName (measured in UTF-8 bytes).
        guard !trimmed.isEmpty, trimmed.utf8.count <= 100 else {
            errorMessage = "Name must be 1 to 100 characters."
            return
        }
        isSaving = true
        defer { isSaving = false }
        do {
            try await session.renameGroup(id: groupId, name: trimmed)
            await onRenamed()
            dismiss()
        } catch {
            errorMessage = error.localizedDescription
        }
    }
}

// MARK: - Settle up

private struct SettleUpSheet: View {
    @Environment(SessionStore.self) private var session
    @Environment(\.dismiss) private var dismiss

    let groupId: Int64
    let senderId: Int64
    let balances: [APIBalance]
    /// The group's suggested payments; the ones you make decide the defaults.
    var suggestions: [APISuggestedSettlement] = []
    var initialRecipientId: Int64? = nil
    let onRecorded: () async -> Void

    @State private var recipientId: Int64?
    @State private var amount = ""
    @State private var errorMessage: String?
    @State private var isSaving = false
    // Story #21: an optional screenshot of the transfer, sent right after the settlement.
    @State private var proofItem: PhotosPickerItem?
    @State private var proof: ReceiptFile?
    /// Set once the settlement is recorded, so a retry after a failed proof upload
    /// only re-sends the proof instead of recording the payment twice.
    @State private var recordedId: Int64?

    /// Whoever is owed the most comes first, as the likeliest person to pay.
    private var recipients: [APIBalance] {
        balances.filter { $0.userId != senderId }.sorted { $0.netCents > $1.netCents }
    }

    var body: some View {
        FormSheet(title: "Settle Up", saveTitle: "Record", isSaving: isSaving, errorMessage: errorMessage) {
            Section {
                Picker("Pay to", selection: $recipientId) {
                    ForEach(recipients) { Text($0.name).tag(Optional($0.userId)) }
                }
                TextField("Amount", text: $amount)
                    .keyboardType(.decimalPad)
                    .disabled(recordedId != nil)
            } footer: {
                Text("This records a payment you already made. It moves no money and can't be undone.")
            }

            Section {
                PhotosPicker(proof == nil ? "Attach Photo" : "Replace Photo", selection: $proofItem, matching: .images)
                if proof != nil {
                    Label("Photo attached", systemImage: "checkmark.circle.fill")
                        .foregroundStyle(Theme.green)
                    Button("Remove Photo", role: .destructive) {
                        proof = nil
                        proofItem = nil
                    }
                }
            } header: {
                Text("Proof (optional)")
            } footer: {
                Text("A screenshot of the e-transfer, so the group can see you paid. You can also add it later from Payment History.")
            }
        } onSave: {
            await save()
        }
        .onAppear(perform: prefill)
        .onChange(of: recipientId) { if recordedId == nil { prefill() } }
        .onChange(of: proofItem) { _, item in
            guard let item else { return }
            Task {
                do {
                    proof = try await UploadFile.jpeg(from: item, filename: "proof.jpg")
                    if proof == nil { errorMessage = "That photo couldn't be read." }
                } catch {
                    errorMessage = error.localizedDescription
                }
            }
        }
    }

    private var myPayments: [APISuggestedSettlement] {
        suggestions.filter { $0.fromUserId == senderId }
    }

    /// Defaults to a payment from the group's plan (story #20). For someone outside the plan it
    /// suggests the most that clears both your debt and what this person is owed.
    private func prefill() {
        if recipientId == nil {
            recipientId = initialRecipientId ?? myPayments.first?.toUserId ?? recipients.first?.userId
        }
        if let planned = myPayments.first(where: { $0.toUserId == recipientId }) {
            amount = Money.text(planned.amountCents)
            return
        }
        let myNet = balances.first { $0.userId == senderId }?.netCents ?? 0
        let theirNet = balances.first { $0.userId == recipientId }?.netCents ?? 0
        let suggestion = min(-myNet, theirNet)
        amount = suggestion > 0 ? Money.text(suggestion) : ""
    }

    private func save() async {
        guard let recipientId else {
            errorMessage = "Choose who you paid."
            return
        }
        guard let amountCents = Money.cents(from: amount) else {
            errorMessage = "Enter a valid amount, like 12.50."
            return
        }
        if let proof, proof.data.count > ReceiptFile.maxBytes {
            errorMessage = "That photo is larger than 5 MB."
            return
        }
        errorMessage = nil
        isSaving = true
        defer { isSaving = false }
        do {
            let settlementId: Int64
            if let recordedId {
                settlementId = recordedId
            } else {
                settlementId = try await session.recordSettlement(groupId: groupId, settlement: SettlementCreateRequest(
                    fromUserId: senderId, toUserId: recipientId, amountCents: amountCents)).id
                recordedId = settlementId
            }
            if let proof {
                do {
                    try await session.uploadSettlementProof(groupId: groupId, settlementId: settlementId, file: proof)
                } catch {
                    await onRecorded()
                    errorMessage = "The payment was recorded, but the photo didn't upload: "
                        + "\(error.localizedDescription) Tap Record to try the photo again."
                    return
                }
            }
            await onRecorded()
            dismiss()
        } catch {
            errorMessage = error.localizedDescription
        }
    }
}

// MARK: - Expense details and receipt

private struct ExpenseDetailSheet: View {
    @Environment(SessionStore.self) private var session
    @Environment(\.dismiss) private var dismiss

    let expense: APIExpense
    let displayName: (Int64) -> String
    /// Nil hides the Edit button (the requester didn't pay for this expense).
    var onEdit: (() -> Void)? = nil

    @State private var photo: PhotosPickerItem?
    @State private var isImportingFile = false
    @State private var isWorking = false
    @State private var message: String?
    @State private var previewURL: URL?

    var body: some View {
        NavigationStack {
            Form {
                Section {
                    LabeledContent("Amount", value: Money.decimal(expense.amountCents).currency())
                    LabeledContent("Paid by", value: displayName(expense.paidByUserId))
                    if !expense.description.isEmpty {
                        Text(expense.description)
                    }
                }

                Section("Split") {
                    ForEach(expense.splits, id: \.userId) { split in
                        LabeledContent(displayName(split.userId),
                                       value: Money.decimal(split.shareAmountCents).currency())
                    }
                }

                Section {
                    Button("View Receipt") { Task { await viewReceipt() } }
                    PhotosPicker("Add Photo", selection: $photo, matching: .images)
                    Button("Add File") { isImportingFile = true }
                } header: {
                    Text("Receipt")
                } footer: {
                    Text(message ?? "JPEG, PNG or PDF, up to 5 MB. Adding a new one replaces the old one.")
                }
                .disabled(isWorking)
            }
            .navigationTitle(expense.title)
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                if let onEdit {
                    ToolbarItem(placement: .cancellationAction) {
                        Button("Edit", action: onEdit)
                            .disabled(isWorking)
                    }
                }
                ToolbarItem(placement: .confirmationAction) {
                    if isWorking {
                        ProgressView()
                    } else {
                        Button("Done") { dismiss() }
                    }
                }
            }
            .onChange(of: photo) { _, item in
                if let item { Task { await uploadPhoto(item) } }
            }
            .fileImporter(isPresented: $isImportingFile, allowedContentTypes: [.jpeg, .png, .pdf]) { result in
                Task { await uploadFile(result) }
            }
            .quickLookPreview($previewURL)
        }
    }

    private func viewReceipt() async {
        await work {
            do {
                let file = try await session.receipt(groupId: expense.groupId, expenseId: expense.id)
                previewURL = try UploadFile.previewURL(for: file)
            } catch APIError.server(_, "receipt_not_found", _) {
                message = "No receipt has been added yet."
            }
        }
    }

    /// Photos can be HEIC, which the backend refuses, so always send a JPEG.
    private func uploadPhoto(_ item: PhotosPickerItem) async {
        await work {
            guard let jpeg = try await UploadFile.jpeg(from: item, filename: "receipt.jpg") else {
                message = "That photo couldn't be read."
                return
            }
            try await upload(jpeg)
        }
    }

    private func uploadFile(_ result: Result<URL, Error>) async {
        await work {
            try await upload(try UploadFile.file(at: result.get()))
        }
    }

    private func upload(_ file: ReceiptFile) async throws {
        guard file.data.count <= ReceiptFile.maxBytes else {
            message = "That file is larger than 5 MB."
            return
        }
        try await session.uploadReceipt(groupId: expense.groupId, expenseId: expense.id, file: file)
        message = "Receipt saved."
    }

    private func work(_ action: () async throws -> Void) async {
        isWorking = true
        defer { isWorking = false }
        message = nil
        do {
            try await action()
        } catch {
            message = error.localizedDescription
        }
    }
}

// MARK: - Settlement details and proof (story #21)

private struct SettlementDetailSheet: View {
    @Environment(SessionStore.self) private var session
    @Environment(\.dismiss) private var dismiss

    let settlement: APISettlementHistoryItem
    let userId: Int64?
    let onChanged: () async -> Void

    @State private var hasProof: Bool
    @State private var photo: PhotosPickerItem?
    @State private var isImportingFile = false
    @State private var isWorking = false
    @State private var message: String?
    @State private var previewURL: URL?

    init(settlement: APISettlementHistoryItem, userId: Int64?, onChanged: @escaping () async -> Void) {
        self.settlement = settlement
        self.userId = userId
        self.onChanged = onChanged
        _hasProof = State(initialValue: settlement.hasProof)
    }

    /// Only the person who paid can attach proof; everyone in the group can see it.
    private var isSender: Bool { settlement.fromUserId == userId }

    var body: some View {
        NavigationStack {
            Form {
                Section {
                    LabeledContent("Amount", value: Money.decimal(settlement.amountCents).currency())
                    LabeledContent("Paid by", value: settlement.fromUserId == userId ? "You" : settlement.fromName)
                    LabeledContent("Paid to", value: settlement.toUserId == userId ? "You" : settlement.toName)
                    if let date = settlement.createdAt.backendDate {
                        LabeledContent("Recorded", value: date.formatted(date: .abbreviated, time: .shortened))
                    }
                }

                Section {
                    if hasProof {
                        Button("View Proof") { Task { await viewProof() } }
                    } else {
                        Text(isSender ? "No proof attached yet." : "\(settlement.fromName) hasn't attached proof.")
                            .foregroundStyle(Theme.secondaryText)
                    }
                    if isSender {
                        PhotosPicker(hasProof ? "Replace with Photo" : "Add Photo", selection: $photo, matching: .images)
                        Button(hasProof ? "Replace with File" : "Add File") { isImportingFile = true }
                    }
                } header: {
                    Text("Proof of payment")
                } footer: {
                    Text(message ?? "JPEG, PNG or PDF, up to 5 MB.")
                }
                .disabled(isWorking)
            }
            .navigationTitle("Payment")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .confirmationAction) {
                    if isWorking {
                        ProgressView()
                    } else {
                        Button("Done") { dismiss() }
                    }
                }
            }
            .onChange(of: photo) { _, item in
                if let item { Task { await uploadPhoto(item) } }
            }
            .fileImporter(isPresented: $isImportingFile, allowedContentTypes: [.jpeg, .png, .pdf]) { result in
                Task { await work { try await upload(try UploadFile.file(at: result.get())) } }
            }
            .quickLookPreview($previewURL)
        }
    }

    private func viewProof() async {
        await work {
            let file = try await session.settlementProof(groupId: settlement.groupId, settlementId: settlement.id)
            previewURL = try UploadFile.previewURL(for: file)
        }
    }

    private func uploadPhoto(_ item: PhotosPickerItem) async {
        await work {
            guard let jpeg = try await UploadFile.jpeg(from: item, filename: "proof.jpg") else {
                message = "That photo couldn't be read."
                return
            }
            try await upload(jpeg)
        }
    }

    private func upload(_ file: ReceiptFile) async throws {
        guard file.data.count <= ReceiptFile.maxBytes else {
            message = "That file is larger than 5 MB."
            return
        }
        try await session.uploadSettlementProof(groupId: settlement.groupId, settlementId: settlement.id, file: file)
        hasProof = true
        message = "Proof saved."
        await onChanged()
    }

    private func work(_ action: () async throws -> Void) async {
        isWorking = true
        defer { isWorking = false }
        message = nil
        do {
            try await action()
        } catch {
            message = error.localizedDescription
        }
    }
}

/// Turning picked photos and files into what the receipt and proof routes accept.
private enum UploadFile {
    /// Photos can be HEIC, which the backend refuses, so always send a JPEG.
    static func jpeg(from item: PhotosPickerItem, filename: String) async throws -> ReceiptFile? {
        guard let data = try await item.loadTransferable(type: Data.self),
              let jpeg = UIImage(data: data)?.jpegData(compressionQuality: 0.8) else { return nil }
        return ReceiptFile(filename: filename, contentType: "image/jpeg", data: jpeg)
    }

    static func file(at url: URL) throws -> ReceiptFile {
        let hasAccess = url.startAccessingSecurityScopedResource()
        defer { if hasAccess { url.stopAccessingSecurityScopedResource() } }
        let type = UTType(filenameExtension: url.pathExtension)
        return ReceiptFile(filename: url.lastPathComponent,
                           contentType: type?.preferredMIMEType ?? "application/octet-stream",
                           data: try Data(contentsOf: url))
    }

    /// Writes a downloaded file somewhere Quick Look can open it.
    static func previewURL(for file: ReceiptFile) throws -> URL {
        let url = FileManager.default.temporaryDirectory.appending(path: file.filename)
        try file.data.write(to: url, options: [.atomic, .completeFileProtection])
        return url
    }
}

#Preview {
    NavigationStack {
        GroupDetailView(group: APIGroup(id: 1, name: "Apartment", createdByUserId: 1, createdAt: "2026-10-01T12:00:00Z"))
    }
    .environment(SessionStore(previewUser: .preview))
}
