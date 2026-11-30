//
//  ExportDataSheet.swift
//  MoneyMate
//
//  Export data: turns a chosen dataset into a CSV file the user can
//  share, save to Files, or open in a spreadsheet app.
//

import SwiftUI
import UniformTypeIdentifiers

/// The datasets a user can export. Each knows its own columns and rows.
enum ExportDataset: String, CaseIterable, Identifiable {
    case transactions
    case budgets
    case savingsGoals
    case recurring

    var id: String { rawValue }

    var title: String {
        switch self {
        case .transactions: "Transactions"
        case .budgets: "Budgets"
        case .savingsGoals: "Savings goals"
        case .recurring: "Recurring"
        }
    }

    var icon: String {
        switch self {
        case .transactions: "list.bullet.rectangle.fill"
        case .budgets: "chart.pie.fill"
        case .savingsGoals: "target"
        case .recurring: "arrow.triangle.2.circlepath"
        }
    }

    var fileName: String {
        let stamp = ISO8601DateFormatter.exportDay.string(from: Date())
        return "moneymate-\(rawValue.lowercased())-\(stamp).csv"
    }
}

struct ExportDataSheet: View {
    @Environment(SessionStore.self) private var session
    @Environment(\.dismiss) private var dismiss

    @State private var dataset: ExportDataset = .transactions
    @State private var isLoading = false
    @State private var errorMessage: String?
    @State private var csv: String?
    @State private var rowCount = 0
    @State private var fileURL: URL?
    @State private var loadTask: Task<Void, Never>?

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 20) {

                    VStack(alignment: .leading, spacing: 12) {
                        Text("What to export")
                            .font(.system(size: 18, weight: .bold))
                            .foregroundStyle(Theme.navy)
                        Picker("What to export", selection: $dataset) {
                            ForEach(ExportDataset.allCases) { set in
                                Text(set.title).tag(set)
                            }
                        }
                        .pickerStyle(.segmented)
                        Text("Exports as a CSV file you can open in Numbers, Excel or Google Sheets.")
                            .font(.system(size: 13))
                            .foregroundStyle(Theme.secondaryText)
                            .fixedSize(horizontal: false, vertical: true)
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .cardStyle()

                    VStack(alignment: .leading, spacing: 14) {
                        HStack(spacing: 14) {
                            CategoryIcon(systemName: dataset.icon, color: Theme.green, size: 44)
                            VStack(alignment: .leading, spacing: 3) {
                                Text(dataset.title)
                                    .font(.system(size: 16, weight: .semibold))
                                    .foregroundStyle(Theme.navy)
                                Group {
                                    if isLoading {
                                        Text("Preparing…")
                                    } else if let errorMessage {
                                        Text(errorMessage).foregroundStyle(Theme.red)
                                    } else if rowCount == 0 {
                                        Text("Nothing to export yet")
                                    } else {
                                        Text("\(rowCount) \(rowCount == 1 ? "row" : "rows") ready")
                                    }
                                }
                                .font(.system(size: 13))
                                .foregroundStyle(Theme.secondaryText)
                                .fixedSize(horizontal: false, vertical: true)
                            }
                            Spacer(minLength: 8)
                            if isLoading { ProgressView() }
                        }

                        if let fileURL, rowCount > 0 {
                            ShareLink(item: fileURL) {
                                HStack(spacing: 8) {
                                    Image(systemName: "square.and.arrow.up.fill")
                                    Text("Export \(dataset.title.lowercased())")
                                }
                                .font(.system(size: 15, weight: .semibold))
                                .foregroundStyle(.white)
                                .frame(maxWidth: .infinity)
                                .padding(.vertical, 14)
                                .background(Theme.green, in: RoundedRectangle(cornerRadius: 14, style: .continuous))
                            }
                        } else {
                            HStack(spacing: 8) {
                                Image(systemName: "square.and.arrow.up.fill")
                                Text("Export \(dataset.title.lowercased())")
                            }
                            .font(.system(size: 15, weight: .semibold))
                            .foregroundStyle(Theme.secondaryText.opacity(0.7))
                            .frame(maxWidth: .infinity)
                            .padding(.vertical, 14)
                            .background(Theme.border, in: RoundedRectangle(cornerRadius: 14, style: .continuous))
                        }

                        if errorMessage != nil {
                            Button("Try again") { reload() }
                                .font(.system(size: 14, weight: .semibold))
                                .foregroundStyle(Theme.purple)
                                .frame(maxWidth: .infinity)
                        }
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .cardStyle()

                    if let csv, rowCount > 0 {
                        VStack(alignment: .leading, spacing: 10) {
                            Text("Preview")
                                .font(.system(size: 18, weight: .bold))
                                .foregroundStyle(Theme.navy)
                            ScrollView(.horizontal, showsIndicators: false) {
                                Text(previewText(of: csv))
                                    .font(.system(size: 12, design: .monospaced))
                                    .foregroundStyle(Theme.secondaryText)
                                    .textSelection(.enabled)
                            }
                        }
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .cardStyle()
                    }
                }
                .padding(24)
                .frame(maxWidth: 820)
                .frame(maxWidth: .infinity, alignment: .leading)
            }
            .scrollIndicators(.hidden)
            .background(Theme.background)
            .navigationTitle("Export Data")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .confirmationAction) {
                    Button("Done") { dismiss() }
                }
            }
        }
        .task { reload() }
        .onChange(of: dataset) { _, _ in reload() }
        .onDisappear { loadTask?.cancel() }
    }

    /// First few lines of the file, so the user can see they're exporting the right thing.
    private func previewText(of csv: String) -> String {
        csv.split(separator: "\n", omittingEmptySubsequences: false).prefix(6).joined(separator: "\n")
    }

    private func reload() {
        loadTask?.cancel()
        loadTask = Task { await load() }
    }

    private func load() async {
        isLoading = true
        errorMessage = nil
        csv = nil
        fileURL = nil
        rowCount = 0
        defer { isLoading = false }

        do {
            let built: (header: [String], rows: [[String]])
            switch dataset {
            case .transactions:
                let items = try await session.personalExpenses()
                built = (["Date", "Title", "Category", "Type", "Amount", "Source"],
                         items.map { item in
                             [item.date,
                              item.title,
                              // The name, not the stored key, so the file reads well and
                              // Import transactions maps it back.
                              TransactionCategory(serverName: item.category).title,
                              item.isIncome ? "Income" : "Expense",
                              Self.amountString(item.amountCents),
                              Self.sourceLabel(item.sourceType)]
                         })
            case .budgets:
                let items = try await session.budgets()
                built = (["Budget", "Frequency", "Category", "Planned amount"],
                         items.flatMap { budget in
                             budget.categories.map { line in
                                 [budget.name,
                                  budget.frequency.capitalized,
                                  TransactionCategory(serverName: line.category).title,
                                  Self.amountString(line.plannedAmountCents)]
                             }
                         })
            case .savingsGoals:
                let items = try await session.savingsGoals()
                built = (["Goal", "Target amount", "Saved", "Remaining", "Percent complete", "Target date", "Contributions"],
                         items.map { goal in
                             [goal.name,
                              Self.amountString(goal.targetAmountCents),
                              Self.amountString(goal.savedCents),
                              Self.amountString(goal.remainingCents),
                              "\(goal.percentComplete)",
                              goal.targetDate,
                              "\(goal.contributionCount)"]
                         })
            case .recurring:
                let items = try await session.recurringExpenses()
                built = (["Title", "Category", "Amount", "Frequency", "Start date", "Next due"],
                         items.map { item in
                             [item.title,
                              TransactionCategory(serverName: item.category).title,
                              Self.amountString(item.amountCents),
                              item.frequency.capitalized,
                              item.startDate,
                              item.nextDueDate]
                         })
            }

            guard !Task.isCancelled else { return }

            let text = Self.makeCSV(header: built.header, rows: built.rows)
            rowCount = built.rows.count
            csv = text
            if !built.rows.isEmpty {
                fileURL = try Self.write(text, named: dataset.fileName)
            }
        } catch is CancellationError {
            // Superseded by a newer selection.
        } catch let error as URLError where error.code == .cancelled {
            // Same as above.
        } catch {
            guard !Task.isCancelled else { return }
            errorMessage = "Couldn't prepare the export. \(error.localizedDescription)"
        }
    }

    // MARK: - CSV

    /// Amounts are written as plain decimal numbers so spreadsheets treat them as numbers,
    /// not text. No currency symbol, no thousands separator.
    private nonisolated static func amountString(_ cents: Int64) -> String {
        let negative = cents < 0
        let magnitude = abs(cents)
        let text = "\(magnitude / 100).\(String(format: "%02d", magnitude % 100))"
        return negative ? "-" + text : text
    }

    private nonisolated static func sourceLabel(_ sourceType: String?) -> String {
        switch sourceType {
        case "recurring": "Recurring"
        case "group_share": "Group share"
        case "group_settlement": "Settlement"
        default: "Personal"
        }
    }

    /// Escapes a field per RFC 4180: wrap in quotes if it contains a comma,
    /// quote, newline or leading/trailing space, and double any inner quotes.
    private nonisolated static func escape(_ field: String) -> String {
        let needsQuoting = field.contains(",") || field.contains("\"") || field.contains("\n")
            || field.contains("\r") || field.hasPrefix(" ") || field.hasSuffix(" ")
        guard needsQuoting else { return field }
        return "\"" + field.replacingOccurrences(of: "\"", with: "\"\"") + "\""
    }

    private nonisolated static func makeCSV(header: [String], rows: [[String]]) -> String {
        ([header] + rows)
            .map { $0.map(escape).joined(separator: ",") }
            .joined(separator: "\r\n")
    }

    /// Writes the CSV to a temp file so ShareLink can hand a real file to
    /// Files, Mail, AirDrop and the rest, rather than a blob of text.
    private nonisolated static func write(_ text: String, named name: String) throws -> URL {
        let url = FileManager.default.temporaryDirectory.appendingPathComponent(name)
        // A BOM makes Excel open UTF-8 correctly instead of mangling accents.
        let data = Data([0xEF, 0xBB, 0xBF]) + Data(text.utf8)
        try data.write(to: url, options: .atomic)
        return url
    }
}

private extension ISO8601DateFormatter {
    /// "2026-11-30" for the filename.
    static let exportDay: ISO8601DateFormatter = {
        let formatter = ISO8601DateFormatter()
        formatter.formatOptions = [.withFullDate]
        return formatter
    }()
}

#Preview {
    ExportDataSheet()
        .environment(SessionStore(previewUser: .preview))
}
