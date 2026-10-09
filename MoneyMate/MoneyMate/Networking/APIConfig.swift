//
//  APIConfig.swift
//  MoneyMate
//
//  Where the MoneyMate backend lives. This is the only place the address is set.
//  127.0.0.1 works in the iOS Simulator when the server runs on the same Mac.
//  On a physical iPhone, use the Mac's LAN address instead (the phone's own
//  127.0.0.1 is the phone) and start the server with MONEYMATE_BIND_HOST=0.0.0.0.
//

import Foundation

nonisolated enum APIConfig {
    static let baseURL = URL(string: "http://127.0.0.1:8080")!
}
