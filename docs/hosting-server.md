# Hosting the Edgecase Online Lobby & Relay Server

`edgecase_server` is a tiny, zero-dependency C++20 single-port UDP server (`7777/udp`) that powers:
- The **Online Server Browser** (live open games list, Ranked/Casual rooms, passwords, ruleset hash checks)
- **Persistent Accounts, ELO & Match History** (challenge-response SHA-256/PBKDF2 accounts, pairwise 2–6P ELO starting at `1000`, global leaderboard, and `500`-match history ring saved atomically to `--data-dir`)
- **Pre-Match Lobbies** (character/color picks, Ready checks, ELO badges, lobby chat, automatic host migration)
- **Built-in 2–6P UDP Relay** (zero friend IP addresses shared, 100% connect rate behind home routers & CGNAT, ~20 KB/s per 6-player match)

It compiles headless with `-DEDGECASE_BUILD_APP=OFF` (no SDL3, OpenGL, or ImGui required) and runs identically on **localhost**, **Oracle Cloud Always Free**, **Fly.io**, or any Linux VPS.

---

## Option 1: Run Locally for Testing or LAN

1. Build `edgecase_server` (already built alongside `edgecase_app`):
   ```powershell
   d:\EDGECASE\build\Release\edgecase_server.exe --port 7777 --data-dir server_data
   ```
   Accounts (`accounts.tsv`) and recent matches (`matches.tsv`) are persisted atomically inside `server_data/`. Pass `--data-dir ""` for throwaway in-memory test sessions.
2. Launch two copies of `edgecase_app.exe` to test side-by-side:
   ```powershell
   d:\EDGECASE\build\Release\edgecase_app.exe --name Alex --server 127.0.0.1:7777
   d:\EDGECASE\build\Release\edgecase_app.exe --name Mike --server 127.0.0.1:7777
   ```
3. Click **Play Online**, register accounts (or connect as Guest), create a Ranked or Casual room on Window 1, join from Window 2, Ready Up, and Start Match!

---

## Option 2: Oracle Cloud Always Free (Truly \$0/mo Forever)

Oracle Cloud Always Free gives up to 2 small AMD 1 GB Linux VMs (or Ampere ARM), a **free public IPv4 address**, raw **UDP + TCP**, **10 TB/month** outbound bandwidth, and persistent local boot-volume storage for `--data-dir`.

1. Create an **Always Free** Ubuntu 22.04/24.04 VM (`VM.Standard.E2.1.Micro` is almost always in stock and handles dozens of rooms effortlessly).
2. Open **UDP port `7777`** in your Oracle VCN **Security List** (Ingress Rule: Source `0.0.0.0/0`, IP Protocol `UDP`, Destination Port Range `7777`).
3. SSH into the VM, open Ubuntu's firewall (Oracle Cloud Ubuntu images use `iptables` by default instead of `ufw`), create the persistent data directory, and build headless:
   ```bash
   sudo apt update && sudo apt install -y git build-essential cmake
   sudo iptables -I INPUT 6 -m state --state NEW -p udp --dport 7777 -j ACCEPT
   sudo netfilter-persistent save
   sudo mkdir -p /var/lib/edgecase
   git clone https://github.com/xtkoeller/edgecase.git edgecase && cd edgecase
   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DEDGECASE_BUILD_APP=OFF
   cmake --build build --target edgecase_server -j"$(nproc)"
   sudo cp build/edgecase_server /usr/local/bin/edgecase_server
   ```
4. Create a systemd service `/etc/systemd/system/edgecase-server.service` so it stays online 24/7 and preserves ELO/accounts across reboots:
   ```ini
   [Unit]
   Description=Edgecase Online Lobby & Relay Server
   After=network.target

   [Service]
   ExecStart=/usr/local/bin/edgecase_server --port 7777 --data-dir /var/lib/edgecase --motd "Edgecase Official Server"
   Restart=always
   RestartSec=2

   [Install]
   WantedBy=multi-user.target
   ```
   ```bash
   sudo systemctl enable --now edgecase-server
   ```
5. Point Edgecase clients at `<your-oracle-ip>:7777` (or a free DNS A-record like `play.yourdomain.com:7777`), or bake it in at build time with `-DEDGECASE_DEFAULT_SERVER="play.yourdomain.com:7777"`.

---

## Option 3: Fly.io Developer Plan (1-Command Docker Deploy with Persistent Volume)

> **Cost Transparency:** Public UDP on Fly.io requires a dedicated IPv4 address (\$2.00/mo, requires the \$0-base **Developer / Pay-As-You-Go** plan) plus one always-on `shared-cpu-1x` 256 MB Machine (~\$2.19/mo) plus a 1 GB persistent volume (~\$0.15/mo) = **~\$4.34/mo** total.

1. Install `flyctl` and sign in (`fly auth login`).
2. Edit `app = "edgecase-lobby"` and `primary_region` (e.g., `iad` or `sjc`) in `deploy/fly.toml`.
3. From the **repo root** (`EDGECASE/`), create the app, create the 1 GB persistent volume for `/data`, allocate a dedicated IPv4, and deploy as a **single Machine** (`--ha=false` so all players share one lobby/ELO instance):
   ```bash
   fly apps create edgecase-lobby --org personal
   fly volumes create edgecase_data --size 1 --region iad -a edgecase-lobby --yes
   fly ips allocate-v4 -a edgecase-lobby --yes
   fly deploy -c deploy/fly.toml --dockerfile deploy/Dockerfile --remote-only --ha=false --yes .
   ```
4. Connect Edgecase clients to `edgecase-lobby.fly.dev:7777`. Accounts, session tokens, ELO, and match history persist in `/data` across redeploys and restarts.
