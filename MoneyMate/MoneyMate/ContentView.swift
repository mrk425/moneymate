//
//  ContentView.swift
//  MoneyMate
//
//  Created by Tejeshwaran Gunasekaran on 9/28/26.
//

import SwiftUI

struct ContentView: View {
    // Demo only: set by the login screen. Replace with real auth state later.
    @State private var isSignedIn = false

    var body: some View {
        Group {
            if isSignedIn {
                AppShell()
            } else {
                AuthView {
                    withAnimation { isSignedIn = true }
                }
            }
        }
        .preferredColorScheme(.light)
    }
}

#Preview {
    ContentView()
}
