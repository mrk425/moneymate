//
//  SharedComponents.swift
//  MoneyMate
//
//  Small reusable building blocks shared by the screens:
//  page header, primary button, category icon, and progress bar.
//

import SwiftUI

/// Large page title + subtitle, with an optional primary action on the right.
struct PageHeader: View {
    let title: String
    let subtitle: String
    var actionTitle: String? = nil
    var actionIcon: String = "plus"
    var action: () -> Void = {}

    var body: some View {
        HStack(alignment: .top) {
            VStack(alignment: .leading, spacing: 6) {
                Text(title)
                    .font(.system(size: 34, weight: .bold))
                    .foregroundStyle(Theme.navy)
                Text(subtitle)
                    .font(.system(size: 15))
                    .foregroundStyle(Theme.secondaryText)
            }

            Spacer(minLength: 16)

            if let actionTitle {
                Button(action: action) {
                    Label(actionTitle, systemImage: actionIcon)
                }
                .buttonStyle(PrimaryButtonStyle())
            }
        }
    }
}

struct PrimaryButtonStyle: ButtonStyle {
    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.system(size: 15, weight: .semibold))
            .foregroundStyle(.white)
            .padding(.horizontal, 20)
            .padding(.vertical, 12)
            .background(Theme.purple, in: RoundedRectangle(cornerRadius: 12, style: .continuous))
            .opacity(configuration.isPressed ? 0.8 : 1)
    }
}

/// Coloured circle with an SF Symbol, used for categories and stats.
struct CategoryIcon: View {
    let systemName: String
    let color: Color
    var size: CGFloat = 44

    init(systemName: String, color: Color, size: CGFloat = 44) {
        self.systemName = systemName
        self.color = color
        self.size = size
    }

    init(_ category: TransactionCategory, size: CGFloat = 44) {
        self.init(systemName: category.icon, color: category.color, size: size)
    }

    var body: some View {
        Circle()
            .fill(color.opacity(0.14))
            .frame(width: size, height: size)
            .overlay {
                Image(systemName: systemName)
                    .font(.system(size: size * 0.4, weight: .semibold))
                    .foregroundStyle(color)
            }
            .accessibilityHidden(true)
    }
}

/// Rounded horizontal progress bar. `progress` is clamped to 0...1 for drawing only.
struct ProgressBar: View {
    let progress: Double
    var color: Color = Theme.purple
    var height: CGFloat = 10

    var body: some View {
        GeometryReader { proxy in
            ZStack(alignment: .leading) {
                Capsule().fill(Theme.border)
                Capsule()
                    .fill(color)
                    .frame(width: proxy.size.width * min(max(progress, 0), 1))
            }
        }
        .frame(height: height)
        .accessibilityElement()
        .accessibilityValue(progress.formatted(.percent.precision(.fractionLength(0))))
    }
}

/// Simple full-page placeholder for sections that aren't built yet.
struct ComingSoonView: View {
    let section: AppSection

    var body: some View {
        VStack(spacing: 16) {
            CategoryIcon(systemName: section.icon, color: Theme.purple, size: 72)
            Text(section.title)
                .font(.system(size: 28, weight: .bold))
                .foregroundStyle(Theme.navy)
            Text("This screen is coming soon.")
                .foregroundStyle(Theme.secondaryText)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }
}

/// The currency every amount is shown in: the signed-in user's "Currency" setting. It only changes
/// how amounts are written ("CA$12.00" instead of "$12.00"); nothing is converted. Observable, so a
/// view that formats an amount redraws as soon as the setting is saved.
@Observable
final class DisplayCurrency {
    static let shared = DisplayCurrency()
    static let defaultCode = "USD"

    /// ISO 4217 code, e.g. "CAD". SessionStore keeps it in step with the user's preferences.
    var code = DisplayCurrency.defaultCode

    /// An unusable saved value falls back to USD rather than breaking every amount on screen.
    static func validCode(_ code: String) -> String {
        let upper = code.uppercased()
        return upper.count == 3 && upper.allSatisfy(\.isLetter) ? upper : defaultCode
    }
}

extension Decimal {
    /// Currency string in the user's currency, e.g. "$1,234.56" or "CA$1,234.56".
    /// Pass `signed: true` for "+$1,234.56" / "-$1,234.56".
    func currency(signed: Bool = false) -> String {
        currency(code: DisplayCurrency.shared.code, signed: signed)
    }

    func currency(code: String, signed: Bool = false) -> String {
        let style = Decimal.FormatStyle.Currency(code: code)
        return signed ? formatted(style.sign(strategy: .always())) : formatted(style)
    }
}
