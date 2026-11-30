//
//  ImportTransactionsSheet.swift
//  MoneyMate
//
//  Import transactions (CSV): pick a file, see what the backend makes of every row, then
//  import the good ones (POST /api/v1/personal-expenses/import, backend/docs/import-api.md).
//  The format is the one Export data writes, so an export can be imported again.
//

import SwiftUI
import UniformTypeIdentifiers

struct ImportTransactionsSheet: View {
    @Environment(SessionStore.self) private var session
    @Environment(\.dismiss) private var dismiss

    @State private var isPickingFile = false
    @State private var fileName: String?
    @State private var csv: String?
    @State private var preview: APIImportResult?
    @State private var imported: APIImportResult?
    @State private var isWorking = false
    @State private var errorMessage: String?

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 20) {
                    if let imported {
                        ImportDoneCard(result: imported)
                    } else {
                        fileCard
                        if let preview { ImportPreviewCard(result: preview) }
                        if preview == nil { formatCard }
                    }
                }
                .padding(24)
                .frame(maxWidth: 820)
                .frame(maxWidth: .infinity, alignment: .leading)
            }
            .scrollIndicators(.hidden)
            .background(Theme.background)
            .navigationTitle("Import Transactions")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    if imported == nil { Button("Cancel") { dismiss() } }
                }
                ToolbarItem(placement: .confirmationAction) {
                    if imported != nil { Button("Done") { dismiss() } }
                }
            }
            .fileImporter(isPresented: $isPickingFile,
                          allowedContentTypes: [.commaSeparatedText, .plainText, .text]) { result in
                Task { await picked(result) }
            }
        }
        .interactiveDismissDisabled(isWorking)
    }

    private var fileCard: some View {
        VStack(alignment: .leading, spacing: 14) {
            HStack(spacing: 14) {
                CategoryIcon(systemName: "doc.text.fill", color: Theme.blue, size: 44)
                VStack(alignment: .leading, spacing: 3) {
                    Text(fileName ?? "No file chosen")
                        .font(.system(size: 16, weight: .semibold))
                        .foregroundStyle(Theme.navy)
                        .lineLimit(1)
                    Text(isWorking ? "Checking…" : "A .csv file from Export data, a spreadsheet or your bank.")
                        .font(.system(size: 13))
                        .foregroundStyle(Theme.secondaryText)
                        .fixedSize(horizontal: false, vertical: true)
                }
                Spacer(minLength: 8)
                if isWorking { ProgressView() }
            }

            if let errorMessage {
                Text(errorMessage)
                    .font(.system(size: 14))
                    .foregroundStyle(Theme.red)
                    .fixedSize(horizontal: false, vertical: true)
            }

            if let preview, preview.readyCount > 0 {
                WideButton(title: "Import \(preview.readyCount) \(preview.readyCount == 1 ? "transaction" : "transactions")",
                           icon: "square.and.arrow.down.fill", color: Theme.purple, isEnabled: !isWorking) {
                    Task { await importNow() }
                }
            }
            WideButton(title: csv == nil ? "Choose CSV file" : "Choose another file", icon: "folder.fill",
                       color: preview?.readyCount ?? 0 > 0 ? Theme.secondaryText : Theme.purple,
                       isEnabled: !isWorking) {
                isPickingFile = true
            }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .cardStyle()
    }

    private var formatCard: some View {
        VStack(alignment: .leading, spacing: 10) {
            Text("File format")
                .font(.system(size: 18, weight: .bold))
                .foregroundStyle(Theme.navy)
            Text("The first row names the columns. Date, Title and Amount are required; Category and Type are optional. Other columns are ignored.")
                .font(.system(size: 14))
                .foregroundStyle(Theme.secondaryText)
                .fixedSize(horizontal: false, vertical: true)
            Text("Date,Title,Category,Type,Amount\n2026-11-03,Groceries,Groceries,Expense,45.10\n2026-11-05,Pay day,,Income,1500.00")
                .font(.system(size: 12, design: .monospaced))
                .foregroundStyle(Theme.navy)
                .padding(12)
                .frame(maxWidth: .infinity, alignment: .leading)
                .background(Theme.background, in: RoundedRectangle(cornerRadius: 10, style: .continuous))
                .textSelection(.enabled)
            Text("Dates are YYYY-MM-DD. Type is Expense or Income (Expense if left out). Unknown categories go in Other. Rows already in your transactions are skipped, so importing a file twice is safe.")
                .font(.system(size: 13))
                .foregroundStyle(Theme.secondaryText)
                .fixedSize(horizontal: false, vertical: true)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .cardStyle()
    }

    private func picked(_ result: Result<URL, Error>) async {
        errorMessage = nil
        preview = nil
        csv = nil
        do {
            let url = try result.get()
            fileName = url.lastPathComponent
            let text = try ImportFile.read(url)
            csv = text
            await check(text)
        } catch where !error.isCancellation {
            errorMessage = error.localizedDescription
        } catch {}
    }

    private func check(_ text: String) async {
        isWorking = true
        defer { isWorking = false }
        do {
            preview = try await session.importTransactions(csv: text, dryRun: true)
        } catch where !error.isCancellation {
            errorMessage = error.localizedDescription
        } catch {}
    }

    private func importNow() async {
        guard let csv else { return }
        isWorking = true
        defer { isWorking = false }
        do {
            imported = try await session.importTransactions(csv: csv, dryRun: false)
        } catch where !error.isCancellation {
            errorMessage = error.localizedDescription
        } catch {}
    }
}

/// Reads a picked file as text.
enum ImportFile {
    enum Problem: LocalizedError {
        case unreadable, tooLarge

        var errorDescription: String? {
            switch self {
            case .unreadable: "That file isn't text MoneyMate can read. Save it as CSV (UTF-8) and try again."
            case .tooLarge: "That file is too large. Import at most 1 MB at a time."
            }
        }
    }

    static let maxBytes = 1_000_000

    static func read(_ url: URL) throws -> String {
        // Files picked outside the app's sandbox need this to be readable.
        let scoped = url.startAccessingSecurityScopedResource()
        defer { if scoped { url.stopAccessingSecurityScopedResource() } }
        let data = try Data(contentsOf: url)
        return try text(from: data)
    }

    /// UTF-8 first (with or without a byte order mark), then Windows' Western encoding, which
    /// is what Excel uses for "CSV" without "UTF-8".
    static func text(from data: Data) throws -> String {
        guard data.count <= maxBytes else { throw Problem.tooLarge }
        if let text = String(data: data, encoding: .utf8) { return text }
        if let text = String(data: data, encoding: .windowsCP1252) { return text }
        throw Problem.unreadable
    }
}

private struct ImportPreviewCard: View {
    let result: APIImportResult

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text("Preview")
                .font(.system(size: 18, weight: .bold))
                .foregroundStyle(Theme.navy)
            ImportCounts(ready: result.readyCount, duplicates: result.duplicateCount, errors: result.errorCount,
                         readyLabel: "ready")
            if result.readyCount == 0 {
                Text("Nothing new to import from this file.")
                    .font(.system(size: 14))
                    .foregroundStyle(Theme.secondaryText)
            }
            let shown = Array(ImportPreview.ordered(result.rows).prefix(ImportPreview.rowLimit))
            VStack(spacing: 0) {
                ForEach(shown) { row in
                    ImportRowView(row: row)
                    if row.id != shown.last?.id {
                        Divider().overlay(Theme.border)
                    }
                }
            }
            if result.rows.count > ImportPreview.rowLimit {
                Text("And \(result.rows.count - ImportPreview.rowLimit) more rows.")
                    .font(.system(size: 13))
                    .foregroundStyle(Theme.secondaryText)
            }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .cardStyle()
    }
}

enum ImportPreview {
    /// Rows listed in the preview; skipped rows come first so problems are easy to find.
    static let rowLimit = 100

    static func ordered(_ rows: [APIImportResult.Row]) -> [APIImportResult.Row] {
        rows.filter(\.isSkipped) + rows.filter { !$0.isSkipped }
    }
}

private struct ImportDoneCard: View {
    let result: APIImportResult

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            HStack(spacing: 14) {
                CategoryIcon(systemName: "checkmark.circle.fill", color: Theme.green, size: 44)
                Text("Imported \(result.importedCount) \(result.importedCount == 1 ? "transaction" : "transactions")")
                    .font(.system(size: 18, weight: .bold))
                    .foregroundStyle(Theme.navy)
            }
            ImportCounts(ready: result.importedCount, duplicates: result.duplicateCount, errors: result.errorCount,
                         readyLabel: "imported")
            Text("They're in Transactions now, and count toward your dashboard and budgets.")
                .font(.system(size: 14))
                .foregroundStyle(Theme.secondaryText)
                .fixedSize(horizontal: false, vertical: true)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .cardStyle()
    }
}

private struct ImportCounts: View {
    let ready: Int
    let duplicates: Int
    let errors: Int
    let readyLabel: String

    var body: some View {
        HStack(spacing: 8) {
            pill("\(ready) \(readyLabel)", Theme.green)
            if duplicates > 0 { pill("\(duplicates) already added", Theme.secondaryText) }
            if errors > 0 { pill("\(errors) with problems", Theme.red) }
        }
    }

    private func pill(_ text: String, _ color: Color) -> some View {
        Text(text)
            .font(.system(size: 12, weight: .semibold))
            .foregroundStyle(color)
            .padding(.horizontal, 10)
            .padding(.vertical, 4)
            .background(color.opacity(0.14), in: Capsule())
            .fixedSize()
    }
}

private struct ImportRowView: View {
    let row: APIImportResult.Row

    private var color: Color {
        switch row.status {
        case "error": Theme.red
        case "duplicate": Theme.secondaryText
        default: Theme.green
        }
    }

    private var symbol: String {
        switch row.status {
        case "error": "exclamationmark.circle.fill"
        case "duplicate": "minus.circle.fill"
        default: "checkmark.circle.fill"
        }
    }

    var body: some View {
        HStack(alignment: .top, spacing: 12) {
            Image(systemName: symbol)
                .foregroundStyle(color)
                .font(.system(size: 16))
            VStack(alignment: .leading, spacing: 2) {
                Text(row.title ?? "Line \(row.line)")
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundStyle(Theme.navy)
                Text(detail)
                    .font(.system(size: 13))
                    .foregroundStyle(row.status == "error" ? Theme.red : Theme.secondaryText)
                    .fixedSize(horizontal: false, vertical: true)
            }
            Spacer(minLength: 8)
            if let cents = row.amountCents {
                Text(Money.decimal(cents).currency())
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundStyle(row.type == "income" ? Theme.green : Theme.navy)
                    .fixedSize()
            }
        }
        .padding(.vertical, 10)
        .accessibilityElement(children: .combine)
    }

    private var detail: String {
        var parts: [String] = []
        if row.title != nil {
            parts.append("Line \(row.line)")
            if let date = row.date { parts.append(date) }
            if let category = row.category { parts.append(TransactionCategory(serverName: category).title) }
        }
        if !row.message.isEmpty { parts.append(row.message) }
        return parts.joined(separator: " · ")
    }
}

/// Full-width rounded action button.
private struct WideButton: View {
    let title: String
    let icon: String
    let color: Color
    var isEnabled = true
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            HStack(spacing: 8) {
                Image(systemName: icon)
                Text(title)
            }
            .font(.system(size: 15, weight: .semibold))
            .foregroundStyle(.white)
            .frame(maxWidth: .infinity)
            .padding(.vertical, 14)
            .background(isEnabled ? color : Theme.border,
                        in: RoundedRectangle(cornerRadius: 14, style: .continuous))
        }
        .buttonStyle(.plain)
        .disabled(!isEnabled)
    }
}

#Preview {
    ImportTransactionsSheet()
        .environment(SessionStore(previewUser: .preview))
}
