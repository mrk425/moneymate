//
//  MoneyMateLogo.swift
//  MoneyMate
//
//  Created by Yazan Shehada on 07/10/2026.
//
//  Temporary SwiftUI version. To use a real logo asset later, replace the `mark` property with an image.

import SwiftUI

struct MoneyMateLogo: View {
    var size: CGFloat = 28
    var showsWordmark = true

    var body: some View {
        HStack(spacing: size * 0.3) {
            mark

            if showsWordmark {
                Text("MoneyMate")
                    .font(.system(size: size * 0.7, weight: .bold))
                    .foregroundStyle(Theme.navy)
            }
        }
    }

    private var mark: some View {
        ZStack {
            Capsule()
                .fill(LinearGradient(colors: [Theme.orange, Theme.yellow], startPoint: .top, endPoint: .bottom))
                .frame(width: size * 0.38, height: size)
                .rotationEffect(.degrees(-15))
                .offset(x: -size * 0.17)

            Capsule()
                .fill(LinearGradient(colors: [Theme.teal, Theme.purple], startPoint: .bottomLeading, endPoint: .topTrailing))
                .frame(width: size * 0.38, height: size)
                .rotationEffect(.degrees(20))
                .offset(x: size * 0.17)
        }
        .frame(width: size * 1.1, height: size)
    }
}

#Preview {
    VStack(spacing: 40) {
        MoneyMateLogo()
        MoneyMateLogo(size: 80, showsWordmark: false)
    }
}
