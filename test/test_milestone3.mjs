import assert from 'node:assert/strict'
import { replayFrame } from '../web/src/replay.ts'

const base = process.argv[2] ?? 'http://127.0.0.1:8080'

function session() {
  let cookie
  return async (path, method = 'GET', data, status = 200) => {
    const headers = {}
    if (cookie) headers.cookie = cookie
    if (data) headers['content-type'] = 'application/json'
    const response = await fetch(base + path, {
      method, headers, body: data && JSON.stringify(data),
    })
    const setCookie = response.headers.get('set-cookie')
    if (setCookie) cookie = setCookie.split(';')[0]
    const body = await response.json()
    assert.equal(response.status, status, `${method} ${path}: ${JSON.stringify(body)}`)
    return body
  }
}

const visitor = session()
const other = session()
const start = await visitor('/api/session', 'POST')
const otherStart = await other('/api/session', 'POST')
assert.equal(start.apiVersion, 1)
const fresh = session()
const freshStart = await fresh('/api/session', 'POST')
const switched = await fresh('/api/session/reset', 'POST', {
  simulationId: freshStart.simulationId, scenario: 'fifo', onlyIfUnused: true,
})
assert.equal(switched.scenario, 'fifo')
assert.deepEqual(switched.asks, [{ priceTicks: 9901, quantity: 20 }])
assert.equal((await fresh('/api/session/reset', 'POST', {
  simulationId: freshStart.simulationId, scenario: 'sweep', onlyIfUnused: false,
}, 409)).code, 'simulationChanged')
const order = {
  simulationId: start.simulationId, requestId: 'sweep-order',
  symbol: 'NVDA', side: 'buy', priceTicks: 10000, quantity: 25,
}
const receipt = await visitor('/api/orders', 'POST', order)
assert.deepEqual(await visitor('/api/orders', 'POST', order), receipt)
assert.equal((await visitor('/api/orders', 'POST', { ...order, quantity: 26 }, 409)).code, 'requestIdConflict')
assert.equal(receipt.filledQuantity, 20)
assert.equal(receipt.remainingQuantity, 5)

const cancellation = {
  simulationId: start.simulationId, requestId: 'cancel-remainder', orderId: receipt.orderId,
}
await visitor('/api/orders/cancel', 'POST', { ...cancellation, requestId: order.requestId }, 409)
await other('/api/orders/cancel', 'POST', cancellation, 409)
await other('/api/orders/cancel', 'POST', { ...cancellation, simulationId: otherStart.simulationId, orderId: 1 }, 404)
const cancelled = await visitor('/api/orders/cancel', 'POST', cancellation)
assert.equal(cancelled.cancelledQuantity, 5)
assert.deepEqual(await visitor('/api/orders/cancel', 'POST', cancellation), cancelled)
await visitor('/api/orders/cancel', 'POST', { ...cancellation, orderId: 1 }, 409)

const live = await visitor('/api/book')
assert.equal(live.position, 20)
assert.equal(live.tradeCount, 2)
assert.deepEqual(live.openOrders, [])
assert.deepEqual(live.recentFills, receipt.fills)
assert.equal((await visitor('/api/session/reset', 'POST', {
  simulationId: start.simulationId, scenario: 'fifo', onlyIfUnused: true,
}, 409)).code, 'simulationHasActivity')
assert.deepEqual(await visitor('/api/book'), live)
const replay = await visitor('/api/replay')
assert.deepEqual(await visitor('/api/replay'), replay)
assert.deepEqual(replay.initialSnapshot, start)
assert.deepEqual(replay.events.map(event => event.type), ['accepted', 'fill', 'fill', 'rested', 'cancelled'])
const midpoint = await visitor('/api/replay?through=6')
assert.deepEqual(midpoint.events, replay.events.slice(0, 2))
const frame = replayFrame(midpoint, midpoint.events.length)
assert.equal(frame.incoming.quantity, 15)
assert.equal(replayFrame(replay, 2).nextResting.orderId, 2)
assert.equal(frame.snapshot.position, 10)
assert.deepEqual(replayFrame(replay, replay.events.length).snapshot, live)
assert.deepEqual(await visitor('/api/book'), live)
assert.deepEqual(await other('/api/book'), otherStart)

const fifo = await visitor('/api/session/reset', 'POST', {
  simulationId: start.simulationId, scenario: 'fifo', onlyIfUnused: false,
})
await visitor('/api/orders/cancel', 'POST', cancellation, 409)
assert.deepEqual(fifo.asks, [{ priceTicks: 9901, quantity: 20 }])
const fifoBuy = await visitor('/api/orders', 'POST', {
  ...order, simulationId: fifo.simulationId, quantity: 15,
})
assert.deepEqual(fifoBuy.fills.map(fill => [fill.restingOrderId, fill.priceTicks, fill.quantity]),
  [[1, 9901, 10], [2, 9901, 5]])
const fifoReplay = await visitor('/api/replay')
assert.equal(replayFrame(fifoReplay, 1).nextResting.orderId, 1)
assert.equal(replayFrame(fifoReplay, 2).nextResting.orderId, 2)
assert.deepEqual(replayFrame(fifoReplay, fifoReplay.events.length).snapshot, await visitor('/api/book'))

const bid = { ...order, simulationId: fifo.simulationId, priceTicks: 9900, quantity: 5 }
const queue = []
for (const requestId of ['first-bid', 'middle-bid', 'last-bid']) {
  queue.push(await visitor('/api/orders', 'POST', { ...bid, requestId }))
}
await visitor('/api/orders/cancel', 'POST', {
  ...cancellation, simulationId: fifo.simulationId, orderId: queue[1].orderId,
})
const remainingIds = [queue[0].orderId, queue[2].orderId]
assert.deepEqual((await visitor('/api/book')).openOrders.map(open => open.orderId), remainingIds)
const queueReplay = await visitor('/api/replay')
assert.deepEqual(replayFrame(queueReplay, queueReplay.events.length).snapshot, await visitor('/api/book'))
const sale = await visitor('/api/orders', 'POST', {
  ...bid, requestId: 'sell-into-bids', side: 'sell', quantity: 10,
})
assert.deepEqual(sale.fills.map(fill => fill.restingOrderId), remainingIds)
assert.equal((await visitor('/api/book')).position, 15)
const fullReplay = await visitor('/api/replay')
assert.deepEqual(replayFrame(fullReplay, fullReplay.events.length).snapshot, await visitor('/api/book'))

console.log('Milestone 3 API and replay checks passed')
