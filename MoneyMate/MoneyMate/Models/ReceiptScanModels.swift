//
//  ReceiptScanModels.swift
//  MoneyMate
//
//  The receipt part of Add Expense: the items read from a scanned receipt, which the user can
//  edit, leave out, and give to one person or share. Kept free of SwiftUI so it can be tested.
//

import Foundation
import UIKit

/// One line from a scanned receipt, as the user has edited it.
struct ReceiptLineItem: Identifiable, Equatable {
    let id = UUID()
    var name: String
    /// What the user sees and edits, e.g. "4.66".
    var price: String
    /// e.g. "0.290 kg @ $4.39/kg", shown under the name.
    var unitNote: String?
    /// Left out of the expense when false (a misread line, or something not being split).
    var isIncluded = true
    /// Who this item is for; nil means it's shared by everyone in the split.
    var assignee: Int64?

    var cents: Int64? { Money.cents(from: price) }

    static func == (lhs: Self, rhs: Self) -> Bool {
        lhs.id == rhs.id && lhs.name == rhs.name && lhs.price == rhs.price && lhs.unitNote == rhs.unitNote
            && lhs.isIncluded == rhs.isIncluded && lhs.assignee == rhs.assignee
    }
}

enum ReceiptScan {
    /// The scanner's suggestions as editable items. Prices are dollars. Zero-priced lines and
    /// lines that look like payments, discounts or weights are listed but switched off, so
    /// they don't count unless the user ticks them.
    static func items(from scan: APIReceiptScan) -> [ReceiptLineItem] {
        scan.items.map { item in
            let cents = Int64((item.price * 100).rounded())
            let name = item.name.trimmingCharacters(in: .whitespacesAndNewlines)
            return ReceiptLineItem(name: name,
                                   price: Money.text(max(cents, 0)),
                                   unitNote: item.unitNote,
                                   isIncluded: cents > 0 && !looksLikeNonItem(name))
        }
    }

    /// Words that mark a payment, discount or summary line rather than something bought.
    private static let nonItemWords: Set<String> = [
        "cash", "loyalty", "coupon", "balance", "payment", "paid", "debit", "due", "rounding",
        "deposit", "refund", "tip", "date", "time", "subtotal", "total", "tax", "change", "tender",
    ]

    /// True for lines the scanner reads as items that usually aren't: "CASH", "LOYALTY -",
    /// "0.808kg NET" (a weight line), or a name with no real word in it.
    static func looksLikeNonItem(_ name: String) -> Bool {
        let lower = name.lowercased()
        let words = lower.split { !$0.isLetter }.map(String.init)
        if words.contains(where: nonItemWords.contains) { return true }
        // A weight or unit-price line: starts with a number and a unit, or has "@" or "/kg".
        if lower.range(of: #"^\s*\d+([.,]\d+)?\s*(kg|lb|lbs|g|oz)"#, options: .regularExpression) != nil
            || lower.contains("@") || lower.contains("/kg") || lower.contains("/lb") {
            return true
        }
        // Mostly punctuation or digits, with no word of three or more letters.
        return !words.contains { $0.count >= 3 }
    }

    /// The total of the included items, or nil if an included price isn't a valid amount.
    static func total(_ items: [ReceiptLineItem]) -> Int64? {
        var total: Int64 = 0
        for item in items where item.isIncluded {
            guard let cents = item.cents else { return nil }
            total += cents
        }
        return total
    }

    /// Each person's share when items are given to people. Items given to someone are theirs;
    /// everything else in `totalCents` (shared items, plus tax or tip not listed as an item) is
    /// split equally between `sharers`. Nil when the given items come to more than the total,
    /// or nobody is left to share the rest.
    static func shares(totalCents: Int64, items: [ReceiptLineItem], sharers: [Int64]) -> [Int64: Int64]? {
        var shares: [Int64: Int64] = [:]
        var assigned: Int64 = 0
        for item in items where item.isIncluded {
            guard let person = item.assignee else { continue }
            guard let cents = item.cents else { return nil }
            shares[person, default: 0] += cents
            assigned += cents
        }
        let rest = totalCents - assigned
        guard rest >= 0 else { return nil }
        if rest > 0 {
            guard !sharers.isEmpty else { return nil }
            for split in Money.equalSplits(amountCents: rest, userIds: sharers) {
                shares[split.userId, default: 0] += split.shareAmountCents
            }
        }
        return shares.filter { $0.value > 0 }
    }

    /// True when any included item is given to one person rather than shared.
    static func hasAssignedItems(_ items: [ReceiptLineItem]) -> Bool {
        items.contains { $0.isIncluded && $0.assignee != nil }
    }

    /// The included items written into the expense description, one per line, kept within the
    /// backend's 1000-byte limit together with anything the user typed.
    static func description(_ items: [ReceiptLineItem], note: String, limit: Int = 1000) -> String {
        let note = note.trimmingCharacters(in: .whitespacesAndNewlines)
        var lines: [String] = []
        for item in items where item.isIncluded {
            let price = item.cents.map { Money.decimal($0).currency() } ?? item.price
            lines.append("• \(item.name) \(price)")
        }
        guard !lines.isEmpty else { return note }
        var text = note.isEmpty ? "Receipt items:" : "\(note)\n\nReceipt items:"
        for (index, line) in lines.enumerated() {
            let remaining = lines.count - index
            let more = "\n…and \(remaining) more"
            if (text + "\n" + line).utf8.count + (remaining > 1 ? more.utf8.count : 0) > limit {
                if (text + more).utf8.count <= limit { text += more }
                break
            }
            text += "\n" + line
        }
        return text
    }

    /// A store name for the title: the first line of the receipt with letters in it.
    static func suggestedTitle(from rawText: String) -> String? {
        let line = rawText.split(whereSeparator: \.isNewline)
            .map { $0.trimmingCharacters(in: .whitespaces) }
            .first { line in line.count >= 3 && line.contains(where: \.isLetter) && !line.contains("$") }
        return line.map { String($0.prefix(60)).capitalized }
    }
}

/// Turns a receipt photo into what the scan and receipt routes accept.
enum ReceiptImage {
    /// Large enough for OCR to read small print, small enough to upload quickly.
    static let maxDimension: CGFloat = 2000

    /// A JPEG under the 5 MB limit, scaled down if the photo is very large.
    static func jpeg(from image: UIImage, filename: String = "receipt.jpg") -> ReceiptFile? {
        let longest = max(image.size.width, image.size.height)
        var prepared = image
        if longest > maxDimension {
            let scale = maxDimension / longest
            let size = CGSize(width: (image.size.width * scale).rounded(), height: (image.size.height * scale).rounded())
            let format = UIGraphicsImageRendererFormat()
            format.scale = 1
            prepared = UIGraphicsImageRenderer(size: size, format: format).image { _ in
                image.draw(in: CGRect(origin: .zero, size: size))
            }
        }
        for quality in [0.8, 0.6, 0.4] {
            if let data = prepared.jpegData(compressionQuality: quality), data.count <= ReceiptFile.maxBytes {
                return ReceiptFile(filename: filename, contentType: "image/jpeg", data: data)
            }
        }
        return nil
    }
}
