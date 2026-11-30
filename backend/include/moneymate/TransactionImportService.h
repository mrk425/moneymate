#pragma once

#include <json/json.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace moneymate {

// Import transactions (CSV): reads a CSV file into the user's personal income and expenses.
// The first row names the columns; Date, Title and Amount are required, Category and Type are
// optional, and anything else (like the Source column Export data writes) is ignored. Each row is
// checked on its own: bad rows and rows already in the ledger are skipped and reported, the rest
// are saved together in one transaction. See docs/import-api.md.
class TransactionImportService {
  public:
    static constexpr std::size_t kMaxBytes = 1'000'000;
    static constexpr std::size_t kMaxRows = 1000;

    // dry_run: check and report every row without saving anything (the app's preview).
    Json::Value import(std::int64_t user_id, const std::string& csv, bool dry_run) const;

    // RFC 4180 records: quoted fields may hold commas, doubled quotes and line breaks. A UTF-8
    // byte order mark is dropped and blank lines are skipped. Throws DomainError 400 invalid_csv
    // for an unclosed quote. Exposed for tests.
    static std::vector<std::vector<std::string>> parseCsv(const std::string& text);
    // "12.50", "$1,234.56", "-4", "(4.00)", "CA$3" -> cents, ignoring the sign. Empty when the
    // text isn't an amount with at most two decimals. Exposed for tests.
    static std::optional<std::int64_t> parseAmount(const std::string& text);
};

}  // namespace moneymate
