import { spawn } from 'node:child_process'
import { readFile, mkdtemp, rm } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { join, dirname, resolve } from 'node:path'
import { setTimeout as delay } from 'node:timers/promises'

export async function waitFor(predicate, timeoutMessage) {
  for (let attempt = 0; attempt < 160; ++attempt) {
    const result = await predicate()
    if (result) return result
    await delay(75)
  }
  throw new Error(timeoutMessage)
}

async function connect(url) {
  const socket = new WebSocket(url)
  await new Promise((resolve, reject) => {
    socket.addEventListener('open', resolve, { once: true })
    socket.addEventListener('error', reject, { once: true })
    socket.addEventListener('close', () => reject(new Error('Browser disconnected')), { once: true })
  })
  let nextId = 0
  const pending = new Map()
  socket.addEventListener('message', event => {
    const { id, result, error } = JSON.parse(event.data)
    const request = pending.get(id)
    if (!request) return
    pending.delete(id)
    if (error) request.reject(new Error(error.message))
    else request.resolve(result)
  })
  socket.addEventListener('close', () => {
    for (const request of pending.values()) {
      request.reject(new Error(`Browser disconnected during ${request.method}`))
    }
    pending.clear()
  })
  return {
    close: () => socket.close(),
    send(method, params) {
      if (socket.readyState !== WebSocket.OPEN) return Promise.reject(new Error(`Browser disconnected before ${method}`))
      const id = ++nextId
      return new Promise((resolve, reject) => {
        socket.send(JSON.stringify({ id, method, params }))
        pending.set(id, { method, resolve, reject })
      })
    },
  }
}

export async function launchBrowser() {
  const executable = process.env.TRADING_LAB_BROWSER ?? (process.platform === 'win32'
    ? join(process.env['ProgramFiles(x86)'] ?? 'C:/Program Files (x86)', 'Microsoft/Edge/Application/msedge.exe')
    : 'google-chrome')
  const temp = resolve(tmpdir())
  const profile = await mkdtemp(join(temp, 'trading-lab-browser-'))
  const processHandle = spawn(executable, [
    '--headless=new', '--disable-gpu', '--no-first-run', '--disable-extensions',
    '--disable-background-networking', '--disable-sync', '--disable-background-timer-throttling',
    '--remote-debugging-port=0',
    `--user-data-dir=${profile}`, 'about:blank',
  ], { stdio: 'ignore', windowsHide: true })
  let launchError
  processHandle.on('error', error => { launchError = error })
  const finished = new Promise(resolve => {
    processHandle.once('exit', resolve)
    processHandle.once('error', resolve)
  })
  let browser
  async function close() {
    if (browser) {
      // Chromium can exit before acknowledging this command.
      await Promise.race([browser.send('Browser.close').catch(() => {}), finished, delay(1000, null, { ref: false })])
      browser.close()
    }
    if (processHandle.pid && !await Promise.race([finished.then(() => true), delay(3000, false)])) {
      processHandle.kill()
    }
    await finished
    if (dirname(resolve(profile)) === temp) {
      await rm(profile, { recursive: true, force: true, maxRetries: 5, retryDelay: 100 })
    }
  }
  try {
    const debug = await waitFor(async () => {
      if (launchError) throw launchError
      if (processHandle.exitCode !== null) throw new Error('The headless browser exited before starting')
      const ports = await readFile(join(profile, 'DevToolsActivePort'), 'utf8').catch(() => '')
      const [port] = ports.split('\n')
      return port ? `http://127.0.0.1:${port.trim()}` : null
    }, 'Could not start the headless browser')
    const info = await (await fetch(debug + '/json/version')).json()
    browser = await connect(info.webSocketDebuggerUrl)
    return {
      close,
      version: info.Browser,
      async open(url, width = 1280, height = 900) {
        const target = await (await fetch(debug + '/json/new?about:blank', { method: 'PUT' })).json()
        const page = await connect(target.webSocketDebuggerUrl)
        await page.send('Page.enable')
        await page.send('Emulation.setDeviceMetricsOverride', { width, height, deviceScaleFactor: 1, mobile: false })
        await page.send('Page.navigate', { url })
        async function run(expression) {
          const { result, exceptionDetails } = await page.send('Runtime.evaluate', {
            expression, awaitPromise: true, returnByValue: true,
          })
          if (exceptionDetails) throw new Error(result.description ?? exceptionDetails.text)
          return result.value
        }
        return {
          ...page, run,
          wait: expression => waitFor(
            () => run(`Promise.resolve(${expression}).then(Boolean)`), `Timed out waiting for ${expression}`,
          ),
          click: selector => run(`document.querySelector(${JSON.stringify(selector)}).click()`),
          button: text => run(`[...document.querySelectorAll('button')].find(button => button.textContent === ${JSON.stringify(text)}).click()`),
        }
      },
    }
  } catch (error) {
    await close()
    throw error
  }
}
