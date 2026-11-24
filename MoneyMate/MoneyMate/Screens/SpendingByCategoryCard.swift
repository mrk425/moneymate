//
//  SpendingByCategoryCard.swift
//  MoneyMate
//
//  Story #26: where the money went over any date range, from
//  GET /api/v1/spending/by-category. Pick a ready-made range or choose both dates.
//  Shown on the Reports screen, independent of the month report above it.
//

import SwiftUI

struct SpendingByCategoryCard: View {
    @Environment(SessionStore.self) private var session

    /// Changing it reloads the card, e.g. on pull-to-refresh.
    var refreshCount = 0

    @State private var range: SpendingRange = .thisMonth
    @State private var customFrom = Calendar.current.date(byAdding: .day, value: -6, to: .now) ?? .now
    @State private var customTo = Date.now
    @State private var result: APICategorySpending?
    @State private var errorMessage: String?

    /// The "YYYY-MM-DD" pair sent to the server; changing it reloads.
    private var query: (from: String, to: String) {
        let dates = range.dates() ?? (min(customFrom, customTo), max(customFrom, customTo))
        return (CalendarDay.text(from: dates.from), CalendarDay.text(from: dates.to))
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            HStack {
                Text("Spending by Date Range")
                    .font(.system(size: 18, weight: .bold))
                    .foregroundStyle(Theme.navy)
                Spacer()
                Picker("Range", selection: $range) {
                    ForEach(SpendingRange.allCases) { Text($0.title).tag($0) }
                }
                .tint(Theme.purple)
                .accessibilityIdentifier("spending.range")
            }

            if range == .custom {
                DatePicker("From", selection: $customFrom, displayedComponents: .date)
                DatePicker("To", selection: $customTo, displayedComponents: .date)
            }

            if let errorMessage {
                Text(errorMessage)
                    .font(.system(size: 14))
                    .foregroundStyle(Theme.red)
            } else if let result {
                summary(result)
                if result.categories.isEmpty {
                    Text("No spending in this range.")
                        .font(.system(size: 14))
                        .foregroundStyle(Theme.secondaryText)
                }
                VStack(spacing: 14) {
                    ForEach(result.categories, id: \.category) { CategoryShareRow(item: $0) }
                }
            } else {
                ProgressView().frame(maxWidth: .infinity)
            }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .cardStyle()
        .task(id: "\(query.from)…\(query.to)#\(refreshCount)") { await load() }
    }

    private func summary(_ result: APICategorySpending) -> some View {
        HStack(alignment: .firstTextBaseline) {
            Text(Money.decimal(result.totalCents).currency())
                .font(.system(size: 24, weight: .bold))
                .foregroundStyle(Theme.navy)
                .accessibilityIdentifier("spending.total")
            Text("spent · \(result.entryCount) \(result.entryCount == 1 ? "entry" : "entries")")
                .font(.system(size: 14))
                .foregroundStyle(Theme.secondaryText)
        }
    }

    private func load() async {
        let (from, to) = query
        do {
            let loaded = try await session.spendingByCategory(from: from, to: to)
            // A slow answer for a range the user already changed away from is dropped.
            guard (from, to) == query else { return }
            result = loaded
            errorMessage = nil
        } catch where !error.isCancellation {
            errorMessage = error.localizedDescription
        } catch {}
    }
}

private struct CategoryShareRow: View {
    let item: APICategorySpending.Item

    var body: some View {
        let category = TransactionCategory(serverName: item.category)
        HStack(spacing: 14) {
            CategoryIcon(category, size: 36)
            VStack(alignment: .leading, spacing: 6) {
                HStack {
                    Text(category.title)
                        .font(.system(size: 15, weight: .semibold))
                        .foregroundStyle(Theme.navy)
                    Text("\(item.percent, format: .number.precision(.fractionLength(0...1)))%")
                        .font(.system(size: 13))
                        .foregroundStyle(Theme.secondaryText)
                    Spacer()
                    Text(Money.decimal(item.amountCents).currency())
                        .font(.system(size: 15, weight: .semibold))
                        .foregroundStyle(Theme.navy)
                }
                ProgressBar(progress: item.percent / 100, color: category.color, height: 8)
            }
        }
        .accessibilityElement(children: .combine)
    }
}

#Preview {
    SpendingByCategoryCard()
        .padding()
        .background(Theme.background)
        .environment(SessionStore(previewUser: .preview))
}
