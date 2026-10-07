//
//  Theme.swift
//  MoneyMate
//
//  Created by Yazan Shehada on 07/10/2026.
//
//  Shared colours and card styling used across the app.
//  Use Theme.<colour> instead of hard-coding colours in views,
//  and .cardStyle() for the standard white rounded card.
//

import Foundation
import SwiftUI

enum Theme {
    static let navy = Color(hex: 0x15194A)
    static let secondaryText = Color(hex: 0x6B7092)

    static let purple = Color(hex: 0x6B2FF6)
    static let purpleSoft = Color(hex: 0xF0EBFF)

    static let teal = Color(hex: 0x1FC8B4)
    static let green = Color(hex: 0x12B76A)
    static let red = Color(hex: 0xF04438)
    static let orange = Color(hex: 0xFF7A30)
    static let yellow = Color(hex: 0xFFC233)
    static let blue = Color(hex: 0x2E8BFF)
    static let pink = Color(hex: 0xF0508C)

    static let background = Color(hex: 0xF8F8FC)
    static let card = Color.white
    static let border = Color(hex: 0xEDEDF4)

    static let cornerRadius: CGFloat = 20
}

extension Color {
    init(hex: UInt) {
        self.init(
            red: Double((hex >> 16) & 0xFF) / 255,
            green: Double((hex >> 8) & 0xFF) / 255,
            blue: Double(hex & 0xFF) / 255
        )
    }
}

struct CardStyle: ViewModifier {
    func body(content: Content) -> some View {
        content
            .padding(20)
            .background(Theme.card, in: RoundedRectangle(cornerRadius: Theme.cornerRadius, style: .continuous))
            .overlay(
                RoundedRectangle(cornerRadius: Theme.cornerRadius, style: .continuous)
                    .stroke(Theme.border, lineWidth: 1)
            )
            .shadow(color: Theme.navy.opacity(0.05), radius: 12, y: 4)
    }
}

extension View {
    func cardStyle() -> some View {
        modifier(CardStyle())
    }
}
