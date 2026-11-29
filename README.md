# Trading Lab

Trading Lab is a private NVDA trading simulator. The React page shows a live view of the book in your browser session. A C++ matching engine executes limit orders by price and arrival order.

## Quick start on Windows

If you already built the project and have both `cmake-build-web/trading_lab_server.exe` and `web/dist/index.html`, open PowerShell in the repository root, the folder that contains this README.

```powershell
$env:Path = "C:\msys64\ucrt64\bin;$env:Path"
.\cmake-build-web\trading_lab_server.exe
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
cmake -S . -B cmake-build-web -G Ninja -DCMAKE_BUILD_TYPE=Release -DTRADING_LAB_BUILD_SERVER=ON -DCMAKE_PREFIX_PATH=C:/msys64/ucrt64 -DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe
cmake --build cmake-build-web --parallel 4
npm.cmd --prefix web ci
npm.cmd --prefix web run build
```

The first build can take a few minutes. CMake downloads GoogleTest and, if needed, Drogon and its Trantor submodule from GitHub. npm installs the frontend dependencies from the lockfile. For an offline C++ build with the sources already on disk, point CMake to them with `FETCHCONTENT_SOURCE_DIR_DROGON` and `FETCHCONTENT_SOURCE_DIR_GOOGLETEST`.

Start the app in the same PowerShell window.

```powershell
.\cmake-build-web\trading_lab_server.exe
```

Open [http://127.0.0.1:8080](http://127.0.0.1:8080).

## Try the first trade

1. A new session shows two asks, 10 shares at $99.01 and 10 at $99.05.
2. Submit the prefilled buy for 25 shares at $100. The receipt shows 20 filled at an average of $99.03. Order #3 keeps a bid for 5 shares at $100.
3. Select either fill to see the two order IDs. Refresh the page to recover the tape and open bid. Cancel order #3 from **Open orders**. The bid disappears and the position stays at 20 shares with two trades.
4. Click **View replay** and step back to sequence 6. The buyer still wants 15 shares and seller #2 is next at $99.05. Click **Return to live** to see the cancellation again.
5. To demonstrate price-time priority at a tie, choose **Same-price FIFO**. A fresh book switches immediately. After trading, click **Apply scenario** to start a new run. The order book combines both seeded asks into one row of 20 shares at $99.01. Submit the default buy and replay the fills to see seller #1 go before seller #2.

An independent browser session starts with the default price-priority fixture. **Reset simulation** restarts that session's active scenario and clears its book, activity, and replay history.

The server binds to loopback for the local milestone. Books are stored in memory and expire after an hour of inactivity or when the process exits.

## Develop the frontend

Keep the C++ server running on port `8080`. In a **second** PowerShell window at the repository root, start Vite.

```powershell
npm.cmd --prefix web run dev
```

Open the URL printed by Vite, usually [http://127.0.0.1:5173](http://127.0.0.1:5173). Vite reloads the page as you edit React code and forwards `/api` requests to the C++ server. To see those edits on port `8080`, run `npm.cmd --prefix web run build` again and refresh.

## Run the console demo and tests

```powershell
$env:Path = "C:\msys64\ucrt64\bin;$env:Path"
.\cmake-build-web\untitled2.exe
ctest --test-dir cmake-build-web --output-on-failure
npm.cmd --prefix web run typecheck
```

With the server running, run `node test/test_milestone3.mjs` using Node 24 to verify retries, cancellation, isolation, and replay. Pass a base URL as the first argument for a server on another port.

The console executable runs the same seeded trade as the website. To build just the console demo and C++ tests, use a separate build directory. This skips the Drogon and frontend setup.

```powershell
$env:Path = "C:\msys64\ucrt64\bin;$env:Path"
cmake -S . -B cmake-build-engine -G Ninja -DCMAKE_BUILD_TYPE=Release -DTRADING_LAB_BUILD_SERVER=OFF -DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe
cmake --build cmake-build-engine --parallel 4
.\cmake-build-engine\untitled2.exe
ctest --test-dir cmake-build-engine --output-on-failure
```

## Troubleshooting

| Symptom | What to do |
| --- | --- |
| The build completed and no URL appeared. | Start `.\cmake-build-web\trading_lab_server.exe`, then open port `8080`. |
| Windows reports a missing DLL or exits immediately. | Put `C:\msys64\ucrt64\bin` at the front of `PATH` in the same PowerShell window, then start the executable again. |
| The server cannot serve the page. | Launch it from the repository root and check that `web/dist/index.html` exists. If it is missing, run the frontend build. The server also accepts a frontend directory as its first argument. |
| Vite opens, but the page says **Disconnected**. | Start the C++ server on port `8080`, then click **Reconnect**. Vite's proxy expects that port. |
| The page says it needs the current Trading Lab server. | Stop the old server, rebuild with `cmake --build cmake-build-web --parallel 4`, start the updated executable, and refresh. |
| Port `8080` is already in use. | Close the other server, or set `$env:PORT = "8081"` before launching. Open `http://127.0.0.1:8081` for that run. Update `web/vite.config.ts` if you also want Vite to use the alternate port. |
| CMake reports a generator or compiler mismatch. | Choose a fresh build directory. CMake remembers the generator and compiler in the cache. |
| CMake mentions Doxygen or a deprecation warning, then continues compiling. | Build progress can continue past these notices. Check for an actual error or a nonzero exit code. |

See the [project checklist](plan/checklist.md) for milestone progress.
