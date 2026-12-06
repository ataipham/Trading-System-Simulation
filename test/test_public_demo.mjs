import assert from 'node:assert/strict'
import { randomUUID } from 'node:crypto'

const base = process.argv[2] ?? 'http://127.0.0.1:8080'
const expectSecure = process.argv[3] === '--secure-cookie'

async function request(path, { cookie, body, method = 'GET', status = 200 } = {}) {
  const headers = {}
  if (cookie) headers.cookie = cookie
  if (body) headers['content-type'] = 'application/json'
  const response = await fetch(new URL(path, base), { method, headers, body: body && JSON.stringify(body) })
  const json = await response.json()
  assert.equal(response.status, status, `${method} ${path} returned ${JSON.stringify(json)}`)
  return { json, headers: response.headers }
}

async function start(previousCookie) {
  const response = await request('/api/session', { method: 'POST', cookie: previousCookie })
  const cookie = response.headers.get('set-cookie')
  assert.match(cookie, /(?:^|;)\s*HttpOnly(?:;|$)/i)
  assert.match(cookie, /(?:^|;)\s*SameSite=Lax(?:;|$)/i)
  assert.equal(/(?:^|;)\s*Secure(?:;|$)/i.test(cookie), expectSecure)
  return { cookie: cookie.split(';')[0], simulationId: response.json.simulationId }
}

assert.deepEqual((await request('/healthz')).json, { status: 'ok' })
const oldCookie = `trading_lab_session=${randomUUID()}`
const { cookie, simulationId } = await start(oldCookie)
assert.notEqual(oldCookie, cookie)
assert.equal((await request('/api/book', { cookie: oldCookie, status: 401 })).json.code, 'sessionRequired')

const order = { simulationId, symbol: 'NVDA', side: 'buy', priceTicks: 9000, quantity: 1 }
const place = (body, status = 200) => request('/api/orders', { method: 'POST', cookie, body, status })
await place({ ...order, requestId: 'oversize', quantity: 100_001 }, 400)
const first = { ...order, requestId: 'order-0', quantity: 100_000 }
const firstReceipt = (await place(first)).json
for (let index = 1; index < 128; ++index) {
  await place({ ...order, requestId: `order-${index}` })
}
const snapshot = (await request('/api/book', { cookie })).json
assert.equal(snapshot.openOrders.length, 128)
assert.equal((await place({ ...order, requestId: 'overflow' }, 409)).json.code, 'historyLimit')
assert.deepEqual((await place(first)).json, firstReceipt)
assert.deepEqual((await request('/api/book', { cookie })).json, snapshot)
const reset = (await request('/api/session/reset', {
  method: 'POST', cookie, body: { scenario: 'sweep', simulationId },
})).json
await place({ ...order, simulationId: reset.simulationId, requestId: first.requestId })

const visitor = await start()
let limited
for (let index = 0; index < 200; ++index) {
  const response = await fetch(new URL('/api/book', base), { headers: { cookie: visitor.cookie } })
  const body = await response.json()
  if (response.status === 429) {
    assert.equal(response.headers.get('retry-after'), '10')
    assert.equal(body.code, 'rateLimited')
    limited = true
    break
  }
  assert.equal(response.status, 200)
}
assert.equal(limited, true)
assert.equal((await request('/api/book', { cookie })).json.openOrders.length, 1)
console.log('Demo cookie, ownership, rate and history checks passed')
