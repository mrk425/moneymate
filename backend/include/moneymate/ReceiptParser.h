#pragma once

#include "moneymate/OcrWorker.h"

#include <optional>
#include <string>
#include <vector>

namespace moneymate {

struct ReceiptItem {
    std::string name;
    double price = 0;
    std::optional<std::string> unit_note;  // e.g. "0.290 kg @ $4.39/kg"; JSON null when absent
};

// Exact ports of the Node receipt-scanning helpers. The heuristics were tuned on real
// receipt photos: change them only together with the reference implementation.

// Rebuilds text lines from OCR boxes by vertical position (one line per row, boxes on a
// row joined left to right with a space, rows joined with '\n').
std::string buildLinesFromBoxes(const std::vector<OcrBox>& boxes);

// Extracts item name/price pairs from receipt text, skipping totals, taxes, payment
// lines and other noise. Suggestions only: the user reviews them before saving.
std::vector<ReceiptItem> parseReceiptItems(const std::string& raw_text);

}  // namespace moneymate
