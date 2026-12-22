# Releasing & Packaging Edgecase (Windows + Native Linux)

Edgecase ships as two clean Player Client artifacts (`EDGECASE_BUILD_STUDIO=OFF` — no Content Studio or Animation Editor exposed to players):

- **Windows x64:** `Edgecase-<version>-windows-x64.zip` (single standalone `.exe` with statically linked MSVC runtime — no `VCRUNTIME140.dll` install required).
- **Linux x64:** `Edgecase-<version>-linux-x64.AppImage` (compiled on Ubuntu 22.04 / `glibc 2.35` with static `libstdc++` so it runs natively on Ubuntu 22.04+, 24.04+, Mint, Pop!_OS, Fedora, Arch, Debian 12+, and SteamOS with zero Wine or Proton).

---

## 1. One-Time GitHub Setup (`xtkoeller/edgecase`)

1. Sign in to GitHub (`xtkoeller`) and click **New repository**:
   - **Repository name:** `edgecase`
   - **Visibility:** **Public** (free unlimited GitHub Actions CI minutes for Windows & Linux + zero-login auto-updates for friends).
   - Leave **"Add a README / .gitignore / license"** unchecked (the local repo already has them).
2. Connect your local repo (`d:\EDGECASE`) and push `main`:
   ```powershell
   cd d:\EDGECASE
   git remote add origin https://github.com/xtkoeller/edgecase.git
   git push -u origin main
   ```
3. *(Optional, whenever your Fly.io or Oracle Cloud server is live)* Bake your cloud server address into every shipped release automatically:
   - Go to **GitHub -> `xtkoeller/edgecase` -> Settings -> Secrets and variables -> Actions -> Variables**.
   - Click **New repository variable**:
     - **Name:** `EDGECASE_DEFAULT_SERVER`
     - **Value:** e.g. `edgecase-lobby.fly.dev:7777` (or `<your-oracle-ip>:7777`)
   - Early installs that still have the default `127.0.0.1:7777` will automatically upgrade to this address on update (while any server a player manually typed stays preserved).

---

## 2. Cutting a Release (Automatic Windows + Linux Build)

Whenever you want to ship a new version to your brother and friends:

1. *(Optional)* Bump `project(edgecase VERSION X.Y.Z LANGUAGES CXX)` in `CMakeLists.txt` and commit to `main`.
2. Push a SemVer git tag starting with `v`:
   ```powershell
   git tag v0.3.0
   git push origin v0.3.0
   ```
   *(Or trigger **Actions -> Release -> Run workflow** manually in the GitHub UI and enter a version + short release notes.)*
3. Wait ~3–5 minutes for the **Release** workflow to finish. It automatically publishes:
   - `Edgecase-<ver>-windows-x64.zip`
   - `Edgecase-<ver>-linux-x64.AppImage`
   - `Edgecase-server-<ver>-linux-x64.tar.gz`
   - `SHA256SUMS.txt`
   - `manifest.json` (read by clients' in-game auto-updater!)

---

## 3. How Friends Install & Auto-Update

### Windows Friends
1. Download `Edgecase-<ver>-windows-x64.zip` from `https://github.com/xtkoeller/edgecase/releases/latest`.
2. Extract it to a normal writable folder (e.g., `Desktop\Edgecase`) and double-click `edgecase_app.exe`.
   - First launch on Windows may show an unsigned-app SmartScreen prompt -> click **More info -> Run anyway**.
3. On future updates, Edgecase checks automatically on startup and shows an **Update Available** banner in the **Online** menu -> click **Update & Restart** (downloads over HTTPS, verifies SHA-256, swaps the binary, and relaunches automatically).

### Linux (Native AppImage)
1. Download `Edgecase-<ver>-linux-x64.AppImage` from `https://github.com/xtkoeller/edgecase/releases/latest` into a writable folder (e.g. `~/Games/`).
2. Make it executable once and launch:
   ```bash
   chmod +x Edgecase-*-linux-x64.AppImage
   ./Edgecase-*-linux-x64.AppImage
   ```
3. On future updates, click **Update & Restart** inside the **Online** menu (downloads over HTTPS via `curl`, verifies SHA-256 & ELF header, atomically replaces the AppImage, and relaunches).

> **Persistent Settings:** Controls (`edgecase_controls.json`), online config & saved login token (`edgecase_online.json`), and window layout (`imgui.ini`) are stored in the OS user data folder (`%APPDATA%\Edgecase\Edgecase` on Windows, `~/.local/share/Edgecase/Edgecase` on Linux), so updates never wipe player settings.

---

## 4. Local Packaging Dry-Run (Windows)

You can build and test a standalone Player Client `.zip` locally anytime (reusing cached FetchContent dependencies for speed):

```powershell
.\packaging\windows\package_win64.ps1 -Version "0.3.0" -ReuseDepsDir "build/_deps"
```

Useful CLI flags on `edgecase_app`:
- `--version`: Print version and platform key and exit.
- `--server <host:port>`: Override the online lobby server for this session.
- `--name <name>`: Override guest name for this session.
- `--update-manifest-url <https://...>`: Override the release manifest URL.
- `--no-update-check`: Skip the automatic startup update check.
