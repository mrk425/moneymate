/*
This file turns PaddleOCR text boxes into receipt items. It is a line-for-line port of
the Node implementation (buildLinesFromBoxes / parseReceiptItems): same regexes, same
keyword lists, same order of operations. Every rule was tuned against real receipt
photos, so do not "improve" one here without changing the reference too.

Porting notes:
- std::regex uses the ECMAScript grammar like JS; each JS `i` flag is std::regex::icase.
- JS sorts are stable, so both sorts use std::stable_sort.
- `\s`, `\d` and trim are ASCII-only here, where JS also accepts Unicode spaces/digits.
*/

#include "moneymate/ReceiptParser.h"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <regex>
#include <string_view>

namespace moneymate
{
    namespace
    {
        constexpr double kLineGapFactor = 0.5;

        const std::regex &priceAtEnd()
        {
            static const std::regex re(R"(\$?\s*(\d+\.\d{2})[^\d]{0,20}$)");
            return re;
        }

        const std::regex &quantityLine()
        {
            static const std::regex re(
                R"((\(?\d+\)?\s*[x@])|(\bkg\s*@)|(/\s*kg)|(\blb\s*@)|(/\s*lb)|(\d+[.,]\d+\s*kg\b)|(\d+[.,]\d+\s*lb\b))",
                std::regex::icase);
            return re;
        }

        constexpr std::string_view kNoiseKeywords[] = {
            "subtotal", "total", "saving", "saved", "credit", "store #", "hst", "gst",
            "e&oe", "trans.", "account", "card", "auth", "visa", "thank you",
            "customer care", "rewards", "points", "cashier", "datetime", "ref #",
            "ref#", "approved", "purchase", "food basic", "items sold",
            "retain receipt", "within 14", "how did we", "feedback", "promotional",
            "discount", "number of items", "tender", "change", "chance", "mastercard",
            "price match", "served by", "member card", "spend $", "earn",
        };

        // Category labels can get fused onto the first item of their section;
        // strip ONLY the leading label, keep parsing the rest of the line.
        const std::vector<std::regex> &categoryHeaderPrefixes()
        {
            static const std::vector<std::regex> prefixes = [] {
                std::vector<std::regex> result;
                for (const char *keyword : {"grocery", "produce", "meat", "dairy", "bakery", "frozen", "deli"})
                    result.emplace_back(std::string("^") + keyword + R"(\b\s*)", std::regex::icase);
                return result;
            }();
            return prefixes;
        }

        // "YOU SAVED $1.00" etc. can get fused onto the item line it applies to
        // ("Cheese Cheddar YOU SAVED $1.00 $5.79 C"). Strip just the phrase so the
        // line isn't thrown away as noise by the keyword 'saved'.
        const std::regex &embeddedSavingsPhrase()
        {
            static const std::regex re(
                R"(\b(you\s+)?(instant\s+)?(price\s+matched\s*&?\s*)?sav(?:ed|ing)s?\b[^$\d]{0,25}-?\$?\d+\.\d{2})",
                std::regex::icase);
            return re;
        }

        const std::regex &whitespaceRun()
        {
            static const std::regex re(R"(\s+)");
            return re;
        }

        // Product/PLU/UPC codes glued before or after the name. A number followed
        // by x / × / @ is a quantity marker and is kept. "×" is two bytes in UTF-8, so
        // the JS class [x×@] is written as an alternation.
        const std::regex &leadingItemCode()
        {
            static const std::regex re(R"(^\(?\d{1,13}\)?[.):-]?\s+(?!x|X|×|@))", std::regex::icase);
            return re;
        }

        const std::regex &trailingItemCode()
        {
            static const std::regex re(R"(\s+\(?\d{4,13}\)?$)");
            return re;
        }

        std::string trim(const std::string &text)
        {
            constexpr const char *kWhitespace = " \t\r\n\f\v";
            const auto first = text.find_first_not_of(kWhitespace);
            if (first == std::string::npos)
                return "";
            const auto last = text.find_last_not_of(kWhitespace);
            return text.substr(first, last - first + 1);
        }

        std::string replaceFirst(const std::string &text, const std::regex &re, const char *with)
        {
            return std::regex_replace(text, re, with, std::regex_constants::format_first_only);
        }

        std::string stripCategoryHeaderPrefix(const std::string &line)
        {
            for (const auto &prefix : categoryHeaderPrefixes())
            {
                if (std::regex_search(line, prefix))
                    return trim(replaceFirst(line, prefix, ""));
            }
            return line;
        }

        // Substring check, not a word check: "CARDAMOM" contains "card" and is dropped.
        bool isNoiseLine(const std::string &line)
        {
            std::string lower = line;
            std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) {
                return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
            });
            return std::any_of(std::begin(kNoiseKeywords), std::end(kNoiseKeywords),
                               [&](std::string_view keyword) { return lower.find(keyword) != std::string::npos; });
        }

        std::string stripItemCodeNoise(const std::string &name)
        {
            return trim(replaceFirst(replaceFirst(name, leadingItemCode(), ""), trailingItemCode(), ""));
        }

        bool hasEnoughLetters(const std::string &text)
        {
            const auto letters = std::count_if(text.begin(), text.end(), [](unsigned char c) {
                return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
            });
            return letters >= 2;
        }
    } // namespace

    std::string buildLinesFromBoxes(const std::vector<OcrBox> &boxes)
    {
        if (boxes.empty())
            return "";

        struct Entry
        {
            const OcrBox *box;
            double center_y;
            double height;
        };
        std::vector<Entry> with_centers;
        with_centers.reserve(boxes.size());
        for (const auto &box : boxes)
            with_centers.push_back({&box, (box.y0 + box.y1) / 2, box.y1 - box.y0});

        std::stable_sort(with_centers.begin(), with_centers.end(),
                         [](const Entry &a, const Entry &b) { return a.center_y < b.center_y; });

        // Each box is compared with the previous box only, using the smaller height.
        // (Growing a line span and testing overlap snowballs into giant merged lines.)
        std::vector<std::vector<const OcrBox *>> lines;
        const Entry *prev = nullptr;
        for (const auto &entry : with_centers)
        {
            const double gap_threshold = prev ? std::min(entry.height, prev->height) * kLineGapFactor : 0;
            if (!lines.empty() && prev && entry.center_y - prev->center_y <= gap_threshold)
                lines.back().push_back(entry.box);
            else
                lines.push_back({entry.box});
            prev = &entry;
        }

        std::string result;
        for (std::size_t i = 0; i < lines.size(); ++i)
        {
            auto line = lines[i];
            std::stable_sort(line.begin(), line.end(),
                             [](const OcrBox *a, const OcrBox *b) { return a->x0 < b->x0; });
            if (i > 0)
                result += '\n';
            for (std::size_t j = 0; j < line.size(); ++j)
            {
                if (j > 0)
                    result += ' ';
                result += line[j]->text;
            }
        }
        return result;
    }

    std::vector<ReceiptItem> parseReceiptItems(const std::string &raw_text)
    {
        std::vector<std::string> lines;
        std::size_t start = 0;
        while (true)
        {
            const auto newline = raw_text.find('\n', start);
            auto line = trim(raw_text.substr(start, newline == std::string::npos ? std::string::npos : newline - start));
            if (!line.empty())
                lines.push_back(std::move(line));
            if (newline == std::string::npos)
                break;
            start = newline + 1;
        }

        std::vector<ReceiptItem> items;
        std::optional<std::string> last_non_price_line;

        for (const auto &raw_line : lines)
        {
            std::string line = stripCategoryHeaderPrefix(raw_line);
            line = std::regex_replace(line, embeddedSavingsPhrase(), " ");
            line = trim(std::regex_replace(line, whitespaceRun(), " "));

            if (line.empty() || isNoiseLine(line))
                continue; // never an item, never a fallback name candidate

            std::smatch price_match;
            if (!std::regex_search(line, price_match, priceAtEnd()))
            {
                last_non_price_line = line;
                continue;
            }

            const double price = std::stod(price_match[1].str());
            const std::string name_part = trim(line.substr(0, static_cast<std::size_t>(price_match.position(0))));

            std::optional<std::string> name = name_part;
            std::optional<std::string> unit_note;
            if (name_part.empty() || !hasEnoughLetters(name_part))
            {
                name = last_non_price_line;
            }
            else
            {
                // Quantity clause fused onto the name line: keep the text before it
                // as the name, keep the clause itself as unit_note.
                std::smatch quantity_match;
                if (std::regex_search(name_part, quantity_match, quantityLine()))
                {
                    const auto index = static_cast<std::size_t>(quantity_match.position(0));
                    auto note = trim(name_part.substr(index));
                    if (!note.empty())
                        unit_note = std::move(note);
                    const auto leading = trim(name_part.substr(0, index));
                    name = hasEnoughLetters(leading) ? std::optional<std::string>(leading) : last_non_price_line;
                }
            }

            if (name && !name->empty())
                name = stripItemCodeNoise(*name);

            if (name && !name->empty() && hasEnoughLetters(*name))
                items.push_back({*name, price, unit_note});

            last_non_price_line.reset();
        }

        return items;
    }

} // namespace moneymate
