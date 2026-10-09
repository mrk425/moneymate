# MoneyMate

- `backend/`: C++/Drogon API with SQLite and JWT auth.
- `MoneyMate/`: SwiftUI iOS app.

## Run locally (macOS)

### Backend

Install CMake, Ninja, and pkgconf with Homebrew. Clone vcpkg outside this repo, check out commit `0bc1a55f422ceb190877234b3ba88c372f04c485`, run `./bootstrap-vcpkg.sh -disableMetrics`, and set `VCPKG_ROOT` to that folder. Then, from `backend/`:

```sh
cp .env.example .env   # set MONEYMATE_JWT_SECRET to 32+ random characters, e.g. `openssl rand -hex 32`
cmake --preset macos-debug
cmake --build --preset macos-debug
ctest --preset macos-debug
bash scripts/run_local.sh
```

Check that it is up: `curl http://127.0.0.1:8080/health` should return `{"status":"ok"}`. `.env` and `data/` are Git-ignored; never commit them.

### iOS app

With the backend running, open `MoneyMate/MoneyMate.xcodeproj` in Xcode and run on an iOS Simulator. The app talks to `http://127.0.0.1:8080`, set in `MoneyMate/MoneyMate/Networking/APIConfig.swift`.

To run on a physical iPhone, change that address to the Mac's LAN IP and start the backend with `MONEYMATE_BIND_HOST=0.0.0.0`.
