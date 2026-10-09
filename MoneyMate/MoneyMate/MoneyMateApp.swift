//
//  MoneyMateApp.swift
//  MoneyMate
//
//  Created by Tejeshwaran Gunasekaran on 9/28/26.
//

import SwiftUI

@main
struct MoneyMateApp: App {
    @State private var session = SessionStore()

    var body: some Scene {
        WindowGroup {
            ContentView()
                .environment(session)
        }
    }
}
