//
//  Sidebar.swift
//  MoneyMate
//
//  Created by Yazan Shehada on 07/10/2026.
//
//  Left navigation sidebar shown inside the app
//  Shows the logo, one row per AppSection, and the account area.
//  The selected section is owned by the parent view (AppShell).
//  Pass userName/userEmail once real account data exists.


import Foundation
import SwiftUI

struct Sidebar: View {
    @Binding var selection: AppSection
    var userName: String? = nil
    var userEmail: String? = nil

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            MoneyMateLogo()
                .padding(.horizontal, 12)
                .padding(.bottom, 36)

            VStack(spacing: 6) {
                ForEach(AppSection.allCases) { section in
                    NavItem(section: section, isSelected: section == selection) {
                        selection = section
                    }
                }
            }

            Spacer()

            AccountBadge(name: userName, email: userEmail)
        }
        .padding(.horizontal, 16)
        .padding(.vertical, 28)
        .frame(width: 240)
        .frame(maxHeight: .infinity, alignment: .top)
        .background(Theme.card)
    }
}

private struct NavItem: View {
    let section: AppSection
    let isSelected: Bool
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            HStack(spacing: 14) {
                Image(systemName: section.icon)
                    .symbolVariant(isSelected ? .fill : .none)
                    .font(.system(size: 18, weight: .medium))
                    .frame(width: 24)

                Text(section.title)
                    .font(.system(size: 16, weight: isSelected ? .semibold : .regular))

                Spacer()
            }
            .foregroundStyle(isSelected ? Theme.purple : Theme.navy)
            .padding(.horizontal, 14)
            .padding(.vertical, 12)
            .background(isSelected ? Theme.purpleSoft : .clear, in: RoundedRectangle(cornerRadius: 12, style: .continuous))
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
    }
}

private struct AccountBadge: View {
    let name: String?
    let email: String?

    var body: some View {
        HStack(spacing: 12) {
            Circle()
                .fill(Theme.purpleSoft)
                .frame(width: 44, height: 44)
                .overlay {
                    if let initials {
                        Text(initials)
                            .font(.system(size: 16, weight: .semibold))
                            .foregroundStyle(Theme.purple)
                    } else {
                        Image(systemName: "person.fill")
                            .foregroundStyle(Theme.purple)
                    }
                }

            VStack(alignment: .leading, spacing: 2) {
                Text(name ?? "Not signed in")
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundStyle(Theme.navy)

                if let email {
                    Text(email)
                        .font(.system(size: 12))
                        .foregroundStyle(Theme.secondaryText)
                }
            }
        }
        .padding(.horizontal, 8)
    }

    private var initials: String? {
        guard let name else { return nil }
        let letters = name.split(separator: " ").prefix(2).compactMap(\.first)
        return letters.isEmpty ? nil : String(letters).uppercased()
    }
}

#Preview {
    HStack(spacing: 0) {
        Sidebar(selection: .constant(.dashboard))
        Divider()
        Theme.background
    }
}
