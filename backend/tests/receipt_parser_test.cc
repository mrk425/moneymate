// Expected outputs come from the original Node implementation; the C++ port must
// match them exactly.

#include "moneymate/ReceiptParser.h"

#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace {
using moneymate::OcrBox;
using moneymate::ReceiptItem;

int failures = 0;

std::string show(const std::vector<ReceiptItem>& items) {
    std::ostringstream out;
    out << '[';
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i > 0) out << ',';
        out << "{\"name\":\"" << items[i].name << "\",\"price\":" << items[i].price << ",\"unit_note\":"
            << (items[i].unit_note ? "\"" + *items[i].unit_note + "\"" : "null") << '}';
    }
    out << ']';
    return out.str();
}

void expectItems(const std::string& input, const std::vector<ReceiptItem>& expected) {
    const auto actual = moneymate::parseReceiptItems(input);
    bool same = actual.size() == expected.size();
    for (std::size_t i = 0; same && i < actual.size(); ++i) {
        same = actual[i].name == expected[i].name && actual[i].price == expected[i].price &&
               actual[i].unit_note == expected[i].unit_note;
    }
    if (!same) {
        ++failures;
        std::cerr << "FAIL parseReceiptItems(" << input << ")\n  expected " << show(expected)
                  << "\n  actual   " << show(actual) << '\n';
    }
}

ReceiptItem item(std::string name, double price, std::optional<std::string> unit_note = std::nullopt) {
    return {std::move(name), price, std::move(unit_note)};
}

OcrBox box(std::string text, double x0, double x1, double y0, double y1) {
    return {std::move(text), 1.0, x0, x1, y0, y1};
}
}  // namespace

int main() {
    expectItems("BANANAS 1.29", {item("BANANAS", 1.29)});
    expectItems("Milk 2% 4L $5.49 C", {item("Milk 2% 4L", 5.49)});
    expectItems("SUBTOTAL 25.00", {});
    expectItems("TOTAL $27.50", {});
    expectItems("VISA ************1234 27.50", {});
    expectItems("06038301095 PC SPLENDIDO TMT 3.99", {item("PC SPLENDIDO TMT", 3.99)});
    expectItems("Lentils Red 5574252489 2.49", {item("Lentils Red", 2.49)});
    expectItems("Cheese Cheddar YOU SAVED $1.00 $5.79 C", {item("Cheese Cheddar", 5.79)});
    expectItems("GROCERY Bread White 2.99", {item("Bread White", 2.99)});
    expectItems("TOMATOES\n0.290 kg @ $4.39/kg 1.27", {item("TOMATOES", 1.27, "0.290 kg @ $4.39/kg")});
    expectItems("Apples 0,750 kg @ $3.00/kg 2.25", {item("Apples", 2.25, "0,750 kg @ $3.00/kg")});
    expectItems("Yogurt 2 @ $0.59 1.18", {item("Yogurt", 1.18, "2 @ $0.59")});
    expectItems("COKE 2 x 1.99 3.98", {item("COKE", 3.98, "2 x 1.99")});
    expectItems("INSTANT SAVINGS -$1.20", {});
    expectItems("HST 13% 1.30", {});
    expectItems("Change due 0.00", {});
    expectItems("12.99", {});
    expectItems("Eggs Large\n4.99", {item("Eggs Large", 4.99)});
    expectItems("Thank you for shopping", {});
    expectItems("Chips $3.49 HC", {item("Chips", 3.49)});
    expectItems("PRODUCE", {});
    expectItems("Bread 3.49 2.99", {item("Bread 3.49", 2.99)});

    // Deliberately out of order.
    const std::vector<OcrBox> boxes = {
        box("$3.99", 300, 360, 102, 122),
        box("MILK", 10, 60, 100, 120),
        box("BREAD", 10, 70, 130, 150),
        box("$2.49", 300, 360, 133, 153),
        box("STORE NAME", 50, 300, 10, 60),
    };
    const std::string expected_lines = "STORE NAME\nMILK $3.99\nBREAD $2.49";
    const auto lines = moneymate::buildLinesFromBoxes(boxes);
    if (lines != expected_lines) {
        ++failures;
        std::cerr << "FAIL buildLinesFromBoxes\n  expected:\n" << expected_lines << "\n  actual:\n" << lines << '\n';
    }
    if (!moneymate::buildLinesFromBoxes({}).empty()) {
        ++failures;
        std::cerr << "FAIL buildLinesFromBoxes(empty) should be \"\"\n";
    }

    if (failures > 0) {
        std::cerr << failures << " receipt parser check(s) failed\n";
        return 1;
    }
    std::cout << "receipt parser: all checks passed\n";
    return 0;
}
