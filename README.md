# Trading Lab

Trading Lab is a private NVDA trading simulator. The React page shows a live view of the book in your browser session. A C++ matching engine executes limit orders by price and arrival order.

## Demo

Follow the written walkthrough to try a buy against two sellers, cancel the remainder, and step back through the trade. [Try the first trade](#try-the-first-trade)

```mermaid
flowchart LR
    Browser["React terminal"] -->|"HTTP commands and reads"| Queue["Drogon request queue"]
    Queue --> Session["TradingSession"]
    Session --> Engine["C++ order book"]
    Session --> Journal["Command journal and receipts"]
    Journal --> Replay["Fresh C++ order book for replay"]
    Queue -->|"Snapshots, receipts, and replay events"| Browser
```

Use the Windows build and startup instructions below to run the site and API locally. [Build from a fresh checkout](#build-from-a-fresh-checkout) · [Health and command logs](server/README.md#health-and-command-logs)

The example buy's receipt reports the two fills and the five-share remainder.

```json
{
  "orderId": 3,
  "status": "partiallyFilled",
  "filledQuantity": 20,
  "remainingQuantity": 5,
  "acceptedSequence": 5,
  "finalSequence": 8,
  "fills": [
    {"incomingOrderId": 3, "restingOrderId": 1, "priceTicks": 9901, "quantity": 10, "sequence": 6},
    {"incomingOrderId": 3, "restingOrderId": 2, "priceTicks": 9905, "quantity": 10, "sequence": 7}
  ]
}
```

## Quick start on Windows

If you already built the project and have both `build/web/trading_lab_server.exe` and `web/dist/index.html`, open PowerShell in the repository root, the folder that contains this README.

```powershell
$env:Path = "C:\msys64\ucrt64\bin;$env:Path"
.\build\web\trading_lab_server.exe
```

Wait for `Trading Lab listening at http://127.0.0.1:8080`, then open [http://127.0.0.1:8080](http://127.0.0.1:8080). Keep PowerShell open while using the app. Press **Ctrl+C** in that terminal to stop the server.

**Building and starting are separate steps.** `npm.cmd --prefix web run build` creates the site files in `web/dist`. The C++ server serves those files and handles order requests on the same URL.

## Build from a fresh checkout

The Windows setup uses Git, Node.js **22.12+** (Node 24 recommended), and MSYS2 with its **UCRT64** toolchain. Install these first if they are missing. If you installed MSYS2 somewhere other than `C:\msys64`, substitute your own path in the PowerShell commands.

In the **MSYS2 UCRT64** terminal, install the compiler, build tools, and C++ libraries. The project requires CMake **4.2+** and a compiler that supports C++23.

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-gcc \
  mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja \
  mingw-w64-ucrt-x86_64-jsoncpp mingw-w64-ucrt-x86_64-zlib \
  mingw-w64-ucrt-x86_64-openssl mingw-w64-ucrt-x86_64-c-ares
```

Back in **PowerShell**, run the following from the repository root. Run each command in order and resolve any errors before moving on. Use `npm.cmd` to invoke npm directly in PowerShell.

```powershell
$env:Path = "C:\msys64\ucrt64\bin;$env:Path"
cmake -S . -B build/web -G Ninja -DCMAKE_BUILD_TYPE=Release -DTRADING_LAB_BUILD_SERVER=ON -DCMAKE_PREFIX_PATH=C:/msys64/ucrt64 -DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe
cmake --build build/web --parallel 4
npm.cmd --prefix web ci
npm.cmd --prefix web run build
```

The first build can take a few minutes. CMake downloads GoogleTest and, if needed, Drogon and its Trantor submodule from GitHub. npm installs the frontend dependencies from the lockfile. For an offline C++ build with the sources already on disk, point CMake to them with `FETCHCONTENT_SOURCE_DIR_DROGON` and `FETCHCONTENT_SOURCE_DIR_GOOGLETEST`.

Each CMake configuration uses its own directory under `build/`. In CLion, set the Debug profile's **Build directory** to `build/debug` under **Settings → Build, Execution, Deployment → CMake**.

Start the app in the same PowerShell window.

```powershell
.\build\web\trading_lab_server.exe
```

Open [http://127.0.0.1:8080](http://127.0.0.1:8080).

## Package the site and API

After building the frontend and server, use CMake to put the executable and static assets in one directory. Run the server from that directory so it finds the packaged assets. Keep the MSYS2 UCRT64 runtime on `PATH`.

```powershell
cmake --install build/web --prefix build/web/package --component demo
Push-Location build/web/package
.\trading_lab_server.exe
Pop-Location
```

### Download the Ubuntu demo from GitHub Actions

Open a successful **Trading Lab checks** run in the **Actions** tab and download `trading-lab-linux-x64.tar.gz` under **Artifacts**. CI extracts that archive and runs the API and browser walkthrough against it before uploading it. On Ubuntu 24.04 x86-64, install the runtime libraries and start the demo from the extracted directory. [CI workflow](.github/workflows/checks.yml)

```bash
sudo apt-get update
sudo apt-get install libstdc++6 libjsoncpp25 zlib1g libssl3t64 libc-ares2 libuuid1
tar -xzf trading-lab-linux-x64.tar.gz
cd trading-lab
./trading_lab_server
```

Open [http://127.0.0.1:8080](http://127.0.0.1:8080) and follow the walkthrough below.

### Run the Docker image

```powershell
docker build -t trading-lab:local .
docker run --rm -p 127.0.0.1:8080:10000 trading-lab:local
```

Open [http://127.0.0.1:8080](http://127.0.0.1:8080) and run the walkthrough below. The image listens on port `10000` by default and serves the website and API from the same address. Use `/healthz` to check readiness. [Dockerfile](Dockerfile)

### Deploy to Render

1. Push the release commit and wait for the **Trading Lab checks** workflow, including its container job, to pass.
2. In Render, create a **Blueprint** from the repo and select the branch with that commit. The Blueprint configures one Docker web service on the Free plan, uses `/healthz` and enables secure session cookies behind Render's HTTPS proxy. Later deploys are manual. [Blueprint](render.yaml) · [Render Blueprint reference](https://render.com/docs/blueprint-spec)
3. Open the service's HTTPS URL and complete the walkthrough. Refresh after the buy, then use a private window to confirm it gets a separate book. Record the verified URL and deployed commit here.

To revert a later release, open **Deploys** for the service and select **Rollback** on a previous successful deploy. Sessions are stored in memory and start fresh after redeploys. [Render rollback instructions](https://render.com/docs/rollbacks)

## Try the first trade

1. A new session shows two asks, 10 shares at $99.01 and 10 at $99.05.
2. Submit the prefilled buy for 25 shares at $100. The receipt shows 20 filled at an average of $99.03. Order #3 keeps a bid for 5 shares at $100.
3. Select either fill to see the two order IDs. Refresh the page to recover the tape and open bid. Cancel order #3 from **Open orders**. The bid disappears and the position stays at 20 shares with two trades.
4. Click **View replay** and step back to sequence 6. The buyer still wants 15 shares and seller #2 is next at $99.05. Click **Return to live** to see the cancellation again.
5. To demonstrate price-time priority at a tie, choose **Same-price FIFO**. A fresh book switches immediately. After trading, click **Apply scenario** to start a new run. The order book combines both seeded asks into one row of 20 shares at $99.01. Submit the default buy and replay the fills to see seller #1 go before seller #2.

An independent browser session starts with the default price-priority fixture. **Reset simulation** restarts that session's active scenario and clears its book, activity, and replay history.

The native server binds to loopback by default. Books are stored in memory and expire after an hour of inactivity or when the process exits. If the browser loses its session, select **Start new simulation** to reopen the default scenario.

## Develop the frontend

Keep the C++ server running on port `8080`. In a **second** PowerShell window at the repository root, start Vite.

```powershell
npm.cmd --prefix web run dev
```

Open the URL printed by Vite, usually [http://127.0.0.1:5173](http://127.0.0.1:5173). Vite reloads the page as you edit React code and forwards `/api` requests to the C++ server. To see those edits on port `8080`, run `npm.cmd --prefix web run build` again and refresh.

## Run the console demo and tests

```powershell
$env:Path = "C:\msys64\ucrt64\bin;$env:Path"
.\build\web\untitled2.exe
ctest --test-dir build/web --output-on-failure
npm.cmd --prefix web run typecheck
```

With the server running, run `node test/test_milestone3.mjs` using Node 24 to verify retries, cancellation, isolation, and replay. Pass a base URL as the first argument for a server on another port.

Run `node test/test_browser.mjs` with the server running to check the buy, cancel, and replay flow in a fresh browser profile. It runs two replay requests and compares the returned histories. The runner uses Edge on Windows and Chrome on Linux. Set `TRADING_LAB_BROWSER` to the path to a Chromium executable if needed. [CI workflow](.github/workflows/checks.yml)

The console executable runs the same seeded trade as the website. To build just the console demo and C++ tests, use a separate build directory. This skips the Drogon and frontend setup.

```powershell
$env:Path = "C:\msys64\ucrt64\bin;$env:Path"
cmake -S . -B build/engine -G Ninja -DCMAKE_BUILD_TYPE=Release -DTRADING_LAB_BUILD_SERVER=OFF -DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe
cmake --build build/engine --parallel 4
.\build\engine\untitled2.exe
ctest --test-dir build/engine --output-on-failure
```

## Import BTC/USDT practice data

H1 provides an administrator import command and a C++ inspector for the resulting SQLite snapshot. The importer uses Python **3.11+**. To build the inspector, install the SQLite development library, `mingw-w64-ucrt-x86_64-sqlite3` in MSYS2 UCRT64 or `libsqlite3-dev` on Ubuntu.

From the repository root in PowerShell, build the inspector and run the offline checks.

```powershell
$env:Path = "C:\msys64\ucrt64\bin;$env:Path"
cmake -S . -B build/history -G Ninja -DCMAKE_BUILD_TYPE=Release -DTRADING_LAB_BUILD_HISTORY=ON -DCMAKE_PREFIX_PATH=C:/msys64/ucrt64
cmake --build build/history --parallel 4
ctest --test-dir build/history --output-on-failure -R historical_market_import
```

Import the latest 90 complete UTC days with published Binance Vision archives. The importer copies each ZIP into a temporary file, verifies its SHA-256 checksum, and reads the trades from that copy. It stores one row per minute with trades. Rerun the same command to refresh the snapshot. It reuses verified days with matching checksums and can resume from the sibling `.importing` database after an interrupted run.

```powershell
python tools/import_market_history.py --output build/market-history/btcusdt.sqlite
.\build\history\history_inspect.exe build/market-history/btcusdt.sqlite
```

Keep passing the original `--output` path to the importer and C++ inspector. The first import writes a standalone database at that path. After a refresh changes the data, the importer writes a numbered database under `btcusdt.sqlite.snapshots/` and switches its small SQLite manifest once all 90 days are ready. Existing readers keep their snapshot and new readers open the published version. The original database stays available. Later imports remove retired numbered files when the operating system allows it.

To open the latest data in a generic SQLite tool or copy a standalone snapshot for deployment, use the database path printed on the importer's final line.

Pass an ISO UTC date to the inspector to print its candles. To inspect an earlier version of that date still in the snapshot, also pass its archive SHA-256 from the catalog. The minute is measured from midnight UTC, timestamps are Unix microseconds, and prices and BTC volume use integer units of `10⁻⁸`. The open price is the first trade price. For a reproducible import, pass `--end-date YYYY-MM-DD`. To use previously downloaded archives and their `.CHECKSUM` files, pass `--archives DIRECTORY` as well. [Binance Vision archive format and checksums](https://github.com/binance/binance-public-data#data-information)

## Test the BTC/USDT practice simulator

The history build also produces the `historical_practice` C++ library. It uses native 128-bit integer arithmetic with GCC or Clang on 64-bit targets that support `__int128`. Pass a day from `HistoricalMarketStore::loadDay()` to the session to pin its candles and dataset version. Each session starts with 10,000 virtual USDT. The default exercise uses a 0.00001 BTC order increment and a 5 USDT minimum order value. Fills apply a 0.10% fee to the asset received, in BTC for buys and USDT for sells.

Use the history build above to run the simulator tests and the offline importer checks.

```powershell
ctest --test-dir build/history --output-on-failure -R 'HistoricalPracticeTest|historical_market_import'
```

## Benchmark the engine

```powershell
$env:Path = "C:\msys64\ucrt64\bin;$env:Path"
cmake -S . -B build/benchmark -G Ninja -DCMAKE_BUILD_TYPE=Release -DTRADING_LAB_BUILD_BENCHMARK=ON -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe
cmake --build build/benchmark --target order_benchmark --parallel 4
.\build\benchmark\order_benchmark.exe 6000 9
```

The benchmark checks that the production book and the ordered-map alternative return the same receipts and ordered resting orders after every command. The production book stores sorted price levels in vectors and looks up open orders by ID in a hash table. The ordered-map alternative scans for cancellations. Each workload uses seed `104729` and 6,000 timed commands. Initial orders and one warm-up pass are outside the reported results. Rates and per-command latency are sampled in separate passes. The command above reports the median of nine trials. The table takes the median of six such runs.

| Workload | Seeded levels per side | Orders / cancels | Book | Commands/s | Orders/s | p50 ns | p99 ns |
| --- | ---: | ---: | --- | ---: | ---: | ---: | ---: |
| Shallow | 8 | 5,065 / 935 | Vector + ID index | 6.35M | 5.36M | 200 | 400 |
| Shallow | 8 | 5,065 / 935 | Ordered map | 4.35M | 3.67M | 100 | 2,600 |
| Deep | 512 | 5,065 / 935 | Vector + ID index | 5.30M | 4.48M | 200 | 500 |
| Deep | 512 | 5,065 / 935 | Ordered map | 1.31M | 1.10M | 200 | 8,300 |
| Cancellation-heavy | 128 | 3,338 / 2,662 | Vector + ID index | 7.54M | 4.20M | 100 | 400 |
| Cancellation-heavy | 128 | 3,338 / 2,662 | Ordered map | 2.68M | 1.49M | 200 | 1,600 |

Measured on an AMD Ryzen 7 7730U under Windows with MSYS2 GCC 16.1.0 and Release flags `-O3 -DNDEBUG`. Interleaved runs of the previous production engine (`0b60d91`) measured 6.25M, 4.62M and 7.57M commands/s on the same workloads. The largest gain was in the deep book. Keeping the best price at the back lets a fill remove an exhausted best level in constant time. Inserting a new worst price can shift every existing level. [Benchmark source](benchmark/main.cpp)

The browser measurement uses a local server and the default 25-share buy. Run `node test/test_browser.mjs http://127.0.0.1:8080 --benchmark` for click-to-visible-receipt latency. Edge 158 measured **5.10 ms p50** and **10.00 ms p99** over 40 samples after five warm-up buys. This includes the browser and HTTP path.

## Troubleshooting

| Symptom | What to do |
| --- | --- |
| The build completed and no URL appeared. | Start `.\build\web\trading_lab_server.exe`, then open port `8080`. |
| Windows reports a missing DLL or exits immediately. | Put `C:\msys64\ucrt64\bin` at the front of `PATH` in the same PowerShell window, then start the executable again. |
| The server cannot serve the page. | Launch it from the repository root and check that `web/dist/index.html` exists. If it is missing, run the frontend build. The server also accepts a frontend directory as its first argument. |
| Vite opens, but the page says **Disconnected**. | Start the C++ server on port `8080`, then click **Reconnect**. Vite's proxy expects that port. |
| The page says it needs the current Trading Lab server. | Stop the old server, rebuild with `cmake --build build/web --parallel 4`, start the updated executable, and refresh. |
| Port `8080` is already in use. | Close the other server, or set `$env:PORT = "8081"` before launching. Open `http://127.0.0.1:8081` for that run. Update `web/vite.config.ts` if you also want Vite to use the alternate port. |
| CMake reports a generator or compiler mismatch. | Choose a fresh build directory. CMake remembers the generator and compiler in the cache. |
| CMake mentions Doxygen or a deprecation warning, then continues compiling. | Build progress can continue past these notices. Check for an actual error or a nonzero exit code. |

See the [project checklist](plan/checklist.md) for milestone progress.
