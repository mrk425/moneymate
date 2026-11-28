//
//  GroupModels.swift
//  MoneyMate
//
//  Helpers for shared expenses. The backend works in integer cents and rejects
//  splits that don't add up exactly, so amounts stay in cents here too and are
//  only turned into Decimal for display.
//

import Foundation

/// A group the user belongs to and what they are owed (positive) or owe (negative) in it.
struct GroupSummary: Identifiable {
    let group: APIGroup
    let netCents: Int64

    var id: Int64 { group.id }
}

enum Money {
    /// "12.5" -> 1250. Nil for anything that isn't a positive amount with at most 2 decimals.
    static func cents(from text: String) -> Int64? {
        let trimmed = text.trimmingCharacters(in: .whitespacesAndNewlines).replacingOccurrences(of: ",", with: ".")
        let parts = trimmed.split(separator: ".", omittingEmptySubsequences: false)
        guard (1...2).contains(parts.count), parts.allSatisfy({ $0.allSatisfy(\.isASCII) && $0.allSatisfy(\.isNumber) }) else {
            return nil
        }
        let fraction = parts.count == 2 ? String(parts[1]) : ""
        guard fraction.count <= 2, !(parts[0].isEmpty && fraction.isEmpty),
              let whole = Int64(parts[0].isEmpty ? "0" : String(parts[0])),
              let paddedFraction = Int64(fraction.padding(toLength: 2, withPad: "0", startingAt: 0)) else {
            return nil
        }
        let (scaled, overflowed) = whole.multipliedReportingOverflow(by: 100)
        let (total, overflowedSum) = scaled.addingReportingOverflow(paddedFraction)
        return overflowed || overflowedSum || total <= 0 ? nil : total
    }

    static func decimal(_ cents: Int64) -> Decimal {
        Decimal(cents) / 100
    }

    /// Plain text for an amount field, e.g. 1250 -> "12.50".
    static func text(_ cents: Int64) -> String {
        String(format: "%lld.%02lld", cents / 100, cents % 100)
    }

    /// Splits as evenly as cents allow; the first participants absorb the leftover cents.
    /// Empty when there's less than one cent each, because the backend requires positive shares.
    static func equalSplits(amountCents: Int64, userIds: [Int64]) -> [APIExpenseSplit] {
        let count = Int64(userIds.count)
        guard count > 0, amountCents >= count else { return [] }
        let share = amountCents / count
        let leftover = amountCents % count
        return userIds.enumerated().map { index, userId in
            APIExpenseSplit(userId: userId, shareAmountCents: share + (Int64(index) < leftover ? 1 : 0))
        }
    }
}

/// Custom split autofill: amounts the user typed stay fixed, and whatever is left of the total
/// is shared as evenly as cents allow between everyone whose field is still empty.
/// $100 between 4 people with $30 typed for one gives the other three $23.34, $23.33, $23.33.
enum SplitAutofill {
    /// Typing 0 leaves that person out of the split instead of giving them a share.
    static func isZero(_ text: String) -> Bool {
        let trimmed = text.trimmingCharacters(in: .whitespaces).replacingOccurrences(of: ",", with: ".")
        guard !trimmed.isEmpty, trimmed.allSatisfy({ $0 == "0" || $0 == "." }), trimmed.contains("0") else { return false }
        return true
    }

    /// Cents typed so far; unfinished or invalid text counts as nothing until it parses.
    static func typedCents(_ typed: [Int64: String]) -> Int64 {
        typed.values.reduce(0) { $0 + (Money.cents(from: $1) ?? 0) }
    }

    /// The share for each member with an empty field. Zero when nothing is left to share.
    static func autoShares(totalCents: Int64?, memberIds: [Int64], typed: [Int64: String]) -> [Int64: Int64] {
        let open = memberIds.filter { (typed[$0] ?? "").trimmingCharacters(in: .whitespaces).isEmpty }
        var shares = Dictionary(uniqueKeysWithValues: open.map { ($0, Int64(0)) })
        guard let totalCents, !open.isEmpty else { return shares }
        let remaining = totalCents - typedCents(typed)
        guard remaining > 0 else { return shares }
        let count = Int64(open.count)
        for (index, id) in open.enumerated() {
            shares[id] = remaining / count + (Int64(index) < remaining % count ? 1 : 0)
        }
        return shares
    }
}

/// Wording for the group's Payment History rows (story #21).
enum SettlementText {
    /// "You paid Bea", "Bea paid you" or "Bea paid Cam".
    static func title(_ settlement: APISettlementHistoryItem, userId: Int64?) -> String {
        if settlement.fromUserId == userId { return "You paid \(settlement.toName)" }
        if settlement.toUserId == userId { return "\(settlement.fromName) paid you" }
        return "\(settlement.fromName) paid \(settlement.toName)"
    }

    /// "Nov 27, 2026 · Proof attached".
    static func subtitle(_ settlement: APISettlementHistoryItem) -> String {
        let date = settlement.createdAt.backendDate?.formatted(date: .abbreviated, time: .omitted)
        let proof = settlement.hasProof ? "Proof attached" : "No proof"
        return [date, proof].compactMap { $0 }.joined(separator: " · ")
    }
}

extension String {
    /// The backend's UTC timestamps, e.g. "2026-10-27T12:00:00Z".
    var backendDate: Date? {
        try? Date(self, strategy: .iso8601)
    }
}
