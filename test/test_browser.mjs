import assert from 'node:assert/strict'
import { launchBrowser } from './support/browser.mjs'

const base = process.argv[2] ?? 'http://127.0.0.1:8080'
const health = await fetch(new URL('/healthz', base))
assert.equal(health.status, 200)
assert.deepEqual(await health.json(), { status: 'ok' })
const browser = await launchBrowser()
try {
  const app = await browser.open(base)
  const summary = () => app.run("[...document.querySelectorAll('.session-summary dd')].map(term => term.textContent)")
  await app.wait("document.querySelector('.connection.ready') && document.querySelectorAll('.depth.sell .depth-level').length === 2")
  assert.deepEqual(await summary(), ['0 sh.', '0'])
  const secondTab = await browser.open(base)
  await secondTab.wait("document.querySelector('.connection.ready') && document.querySelectorAll('.depth.sell .depth-level').length === 2")
  await app.click('.submit')
  await app.wait("document.querySelector('.cancel-button:not([disabled])')")
  assert.deepEqual(await summary(), ['20 sh.', '2'])

  await secondTab.run(`(() => {
    const picker = document.querySelector('.scenario-picker select')
    picker.value = 'fifo'
    picker.dispatchEvent(new Event('change', { bubbles: true }))
  })()`)
  await secondTab.wait("document.querySelector('.scenario-hint') && !document.querySelector('.submit').disabled")
  assert.deepEqual(await secondTab.run("[...document.querySelectorAll('.session-summary dd')].map(term => term.textContent)"), ['20 sh.', '2'])
  assert.equal(await secondTab.run("document.querySelectorAll('.depth.sell .depth-level').length"), 0)
  assert.equal(await secondTab.run("document.querySelector('.scenario-picker select').value"), 'fifo')
  assert.equal(await secondTab.run("[...document.querySelectorAll('button')].some(button => button.textContent === 'Apply scenario' && !button.disabled)"), true)
  secondTab.close()

  await app.click('.cancel-button')
  await app.wait("document.querySelector('.receipt')?.textContent === 'Cancelled 5 shares from order #3.' && !document.querySelector('.cancel-button')")
  assert.deepEqual(await summary(), ['20 sh.', '2'])

  const current = await app.run("fetch('/api/book').then(response => response.json())")
  const history = await app.run("fetch('/api/replay').then(response => response.json())")
  assert.deepEqual(await app.run("fetch('/api/replay').then(response => response.json())"), history)
  await app.button('View replay')
  await app.wait("document.querySelector('.replay-sequence')?.textContent === 'Sequence 9 of 9'")
  assert.equal(await app.run("document.querySelector('.submit').disabled"), true)
  for (let step = 0; step < 3; ++step) await app.button('Previous event')
  assert.match(await app.run("document.querySelector('.replay-event').textContent"), /Buyer #3 still wants 15 shares/)
  assert.match(await app.run("document.querySelector('.next-resting').textContent"), /seller #2 .*\$99\.05/)
  assert.deepEqual(await summary(), ['10 sh.', '1'])
  await app.button('Return to live')
  await app.wait("!document.querySelector('.replay-panel') && !document.querySelector('.submit').disabled")
  assert.deepEqual(await summary(), ['20 sh.', '2'])
  assert.equal(await app.run("document.querySelector('.open-orders-table tbody').textContent.trim()"), 'You have no open orders.')
  assert.deepEqual(await app.run("fetch('/api/book').then(response => response.json())"), current)
  console.log(`Browser walkthrough passed on ${browser.version}`)

  if (process.argv[3] === '--benchmark') {
    const samples = await app.run(`(async () => {
      const values = []
      const button = document.querySelector('.submit')
      function watch(test, dispatch) {
        return new Promise((resolve, reject) => {
          const timeout = setTimeout(() => {
            observer.disconnect()
            reject(new Error('Timed out waiting for the terminal'))
          }, 3000)
          const observer = new MutationObserver(() => {
            if (test()) {
              clearTimeout(timeout)
              observer.disconnect()
              resolve(performance.now())
            }
          })
          observer.observe(document.getElementById('root'), { childList: true, subtree: true, attributes: true })
          dispatch()
        })
      }
      for (let sample = 0; sample < 45; ++sample) {
        await watch(() => !button.disabled && document.querySelectorAll('.depth.sell .depth-level').length === 2,
          () => [...document.querySelectorAll('button')].find(action => action.textContent === 'Reset simulation').click())
        const start = performance.now()
        const acknowledged = await watch(() => document.querySelector('.receipt-title strong')?.textContent === 'Order #3',
          () => button.click())
        if (sample >= 5) values.push(acknowledged - start)
        if (button.disabled) {
          await watch(() => !button.disabled, () => {})
        }
      }
      return values.sort((left, right) => left - right)
    })()`)
    const percentile = value => samples[Math.ceil(samples.length * value) - 1].toFixed(2)
    console.log(`Browser click-to-visible-receipt samples=${samples.length} p50_ms=${percentile(.5)} p99_ms=${percentile(.99)}`)
  }
  await app.send('Network.clearBrowserCookies')
  await app.button('View replay')
  await app.wait("document.querySelector('.connection.expired')")
  await app.button('Start new simulation')
  await app.wait("document.querySelector('.connection.ready') && document.querySelectorAll('.depth.sell .depth-level').length === 2")
  assert.deepEqual(await summary(), ['0 sh.', '0'])
  assert.notEqual((await app.run("fetch('/api/book').then(response => response.json())")).simulationId, current.simulationId)
  console.log('Browser recovered after losing its session')

  await app.run(`(() => {
    const send = window.fetch
    window.orderAttempts = []
    window.fetch = (path, options) => {
      if (path === '/api/orders' && options?.method === 'POST') {
        window.orderAttempts.push(JSON.parse(options.body))
        if (window.orderAttempts.length === 1) {
          return Promise.resolve(Response.json({ error: 'Try again shortly.', code: 'rateLimited' }, { status: 429 }))
        }
        window.fetch = send
      }
      return send(path, options)
    }
  })()`)
  await app.click('.submit')
  await app.wait("document.querySelector('.error')?.textContent === 'Try again shortly.'")
  assert.equal(await app.run("document.querySelector('.submit').disabled"), true)
  await app.button('Retry order')
  await app.wait("document.querySelector('.cancel-button:not([disabled])')")
  const [attempt, retry] = await app.run('window.orderAttempts')
  assert.deepEqual(retry, attempt)
  assert.deepEqual(await summary(), ['20 sh.', '2'])
  app.close()
} finally {
  await browser.close()
}
