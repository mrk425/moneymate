//
//  ReceiptScanTests.swift
//  MoneyMateTests
//
//  Scanning a receipt in Add Expense: turning the scanner's suggestions into editable items,
//  totals, the split when items are given to people, and the description text.
//

import Foundation
import Testing
import UIKit
import XCTest
@testable import MoneyMate

@MainActor
struct ReceiptScanTests {
    private func item(_ name: String, _ price: String, included: Bool = true, for person: Int64? = nil) -> ReceiptLineItem {
        ReceiptLineItem(name: name, price: price, isIncluded: included, assignee: person)
    }

    @Test func scannerSuggestionsBecomeEditableItems() throws {
        let json = """
        {"items":[{"name":" ZUCHINNI GREEN ","price":4.66,"unit_note":null},
                  {"name":"TOMATOES","price":1.27,"unit_note":"0.290 kg @ $4.39/kg"},
                  {"name":"CASH","price":50.0,"unit_note":null},
                  {"name":"LOYALTY -","price":15.0,"unit_note":null},
                  {"name":"0.808kgNET","price":5.99,"unit_note":null},
                  {"name":"FREEBIE","price":0,"unit_note":null}],
         "raw_text":"FRESHCO #123\\nZUCHINNI GREEN $4.66"}
        """
        let scan = try JSONDecoder().decode(APIReceiptScan.self, from: Data(json.utf8))
        let items = ReceiptScan.items(from: scan)
        #expect(items.map(\.name) == ["ZUCHINNI GREEN", "TOMATOES", "CASH", "LOYALTY -", "0.808kgNET", "FREEBIE"])
        #expect(items.map(\.price) == ["4.66", "1.27", "50.00", "15.00", "5.99", "0.00"])
        #expect(items[1].unitNote == "0.290 kg @ $4.39/kg")
        // Payments, discounts, weight lines and free lines start switched off.
        #expect(items.map(\.isIncluded) == [true, true, false, false, false, false])
        #expect(ReceiptScan.total(items) == 593)
        #expect(ReceiptScan.suggestedTitle(from: scan.rawText) == "Freshco #123")
    }

    @Test func recognisesLinesThatArentItems() {
        for name in ["CASH", "Loyalty -", "SUBTOTAL", "HST TAX", "0.778kg NET", "2 @ 1.99", "1.2 lb", "**", "12"] {
            #expect(ReceiptScan.looksLikeNonItem(name), "\(name) should be left out")
        }
        for name in ["BROCCOLI", "Cashews", "Totally Tea", "Taxi", "PEAS SNOW", "Datemax bars"] {
            #expect(!ReceiptScan.looksLikeNonItem(name), "\(name) is an item")
        }
    }

    @Test func totalNeedsValidPricesOnIncludedItems() {
        #expect(ReceiptScan.total([item("A", "1.50"), item("B", "abc", included: false)]) == 150)
        #expect(ReceiptScan.total([item("A", "1.50"), item("B", "abc")]) == nil)
        #expect(ReceiptScan.total([]) == 0)
    }

    @Test func itemsGivenToPeopleDecideTheSplit() throws {
        let items = [item("Steak", "20.00", for: 2), item("Salad", "6.00", for: 3),
                     item("Bread", "4.00"), item("Gum", "1.00", included: false, for: 2)]
        // $36 total: Steak to 2, Salad to 3, and $10 (bread plus $6 tax) shared by 1, 2 and 3.
        let shares = try #require(ReceiptScan.shares(totalCents: 3600, items: items, sharers: [1, 2, 3]))
        #expect(shares == [1: 334, 2: 2333, 3: 933])
        #expect(shares.values.reduce(0, +) == 3600)
        #expect(ReceiptScan.hasAssignedItems(items))
        // Given items worth more than the amount can't be split.
        #expect(ReceiptScan.shares(totalCents: 2000, items: items, sharers: [1, 2, 3]) == nil)
        // Nothing left over to share: only the people with items pay.
        #expect(ReceiptScan.shares(totalCents: 2600, items: items, sharers: []) == [2: 2000, 3: 600])
        #expect(!ReceiptScan.hasAssignedItems([item("Bread", "4.00"), item("Gum", "1", included: false, for: 2)]))
    }

    @Test func descriptionListsTheItemsWithinTheLimit() {
        let items = [item("Milk", "4.50"), item("Eggs", "6.00"), item("Old line", "1.00", included: false)]
        #expect(ReceiptScan.description(items, note: "") == "Receipt items:\n• Milk $4.50\n• Eggs $6.00")
        #expect(ReceiptScan.description(items, note: " Weekly shop ") ==
                "Weekly shop\n\nReceipt items:\n• Milk $4.50\n• Eggs $6.00")
        #expect(ReceiptScan.description([], note: "Just a note") == "Just a note")

        let many = (1...200).map { item("Item number \($0)", "1.00") }
        let text = ReceiptScan.description(many, note: "")
        #expect(text.utf8.count <= 1000)
        #expect(text.hasSuffix("more"))
        #expect(text.contains("• Item number 1 $1.00"))
    }

    @Test func receiptPhotosAreShrunkToUpload() throws {
        let big = UIGraphicsImageRenderer(size: CGSize(width: 4000, height: 3000),
                                          format: { let f = UIGraphicsImageRendererFormat(); f.scale = 1; return f }())
            .image { context in
                UIColor.white.setFill()
                context.fill(CGRect(x: 0, y: 0, width: 4000, height: 3000))
            }
        let file = try #require(ReceiptImage.jpeg(from: big))
        #expect(file.contentType == "image/jpeg" && file.data.count <= ReceiptFile.maxBytes)
        let decoded = try #require(UIImage(data: file.data))
        #expect(max(decoded.size.width, decoded.size.height) == 2000)
    }

    @Test func scanUploadsUseTheImageField() throws {
        let file = ReceiptFile(filename: "receipt.jpg", contentType: "image/jpeg", data: Data("x".utf8))
        let body = try #require(String(data: APIClient.multipartBody(file, boundary: "B", field: "image"), encoding: .utf8))
        #expect(body.contains("name=\"image\"; filename=\"receipt.jpg\""))
    }
}

/// A real receipt photo through the app's client, the backend and PaddleOCR.
final class LiveReceiptScanTests: XCTestCase {
    private let api = APIClient()

    @MainActor
    func testScanningTheSampleReceiptListsItsItems() async throws {
        do {
            _ = try await api.login(email: "nobody@example.com", password: "not a real password")
        } catch APIError.unreachable {
            throw XCTSkip("MoneyMate backend is not running on 127.0.0.1:8080")
        } catch {}
        let sample = URL(fileURLWithPath: #filePath)
            .deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
            .appending(path: "backend/paddle_ocr/samples/groceryrec1.jpeg")
        let image = try XCTUnwrap(UIImage(contentsOfFile: sample.path), "sample receipt missing at \(sample.path)")
        let file = try XCTUnwrap(ReceiptImage.jpeg(from: image))

        let suffix = UUID().uuidString.prefix(8).lowercased()
        let session = try await api.register(name: "Receipt", email: "receipt\(suffix)@example.com",
                                             password: "correct horse battery", username: "receipt_\(suffix)")
        let scan: APIReceiptScan
        do {
            scan = try await api.scanReceipt(token: session.token, image: file)
        } catch let APIError.server(503, code, _) {
            throw XCTSkip("Receipt scanner isn't set up on this Mac (\(code)); see backend/docs/receipt-scan-api.md")
        }
        let items = ReceiptScan.items(from: scan)
        let names = items.map(\.name)
        XCTAssertTrue(names.contains("ZUCHINNI GREEN"), "\(names)")
        XCTAssertTrue(names.contains("BROCCOLI"), "\(names)")
        // The payment line is found but left out of the total.
        XCTAssertEqual(items.first { $0.name == "CASH" }?.isIncluded, false)
        XCTAssertNotNil(ReceiptScan.total(items))
    }
}
