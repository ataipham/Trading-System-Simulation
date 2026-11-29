import type { Fill, OpenOrder, PriceLevel, ReplayHistory, Side, Snapshot } from './api'

/** Projects the server's ordered events into the book visible at a single step. */
export function replayFrame(history: ReplayHistory, step: number) {
  const { initialSnapshot, initialOrders, events } = history
  const resting = new Map(initialOrders.map(order => [order.orderId, order]))
  const seedIds = new Set(resting.keys())
  const recentFills: Fill[] = []
  let incoming: OpenOrder | null = null
  let position = initialSnapshot.position
  let tradeCount = initialSnapshot.tradeCount

  for (let index = 0; index < step; ++index) {
    const event = events[index]
    switch (event.type) {
      case 'accepted':
        incoming = event.order
        break
      case 'fill': {
        const { positionChange, ...fill } = event.fill
        const matched = subtractFill(resting.get(fill.restingOrderId)!, fill.quantity)
        if (matched) {
          resting.set(fill.restingOrderId, matched)
        } else {
          resting.delete(fill.restingOrderId)
        }
        incoming = incoming && subtractFill(incoming, fill.quantity)
        position += positionChange
        ++tradeCount
        recentFills.push(fill)
        break
      }
      case 'rested':
        resting.set(event.order.orderId, event.order)
        incoming = null
        break
      case 'cancelled':
        resting.delete(event.cancellation.orderId)
        break
    }
  }

  // Maps keep insertion order, and a stable sort preserves it for equal prices.
  const ordered = (side: Side) => [...resting.values()].filter(order => order.side === side)
    .sort((a, b) => side === 'buy' ? b.priceTicks - a.priceTicks : a.priceTicks - b.priceTicks)
  const bids = ordered('buy')
  const asks = ordered('sell')
  const next = events[step]
  const nextResting = next?.type === 'fill' ? resting.get(next.fill.restingOrderId) : undefined
  const snapshot: Snapshot = {
    ...initialSnapshot,
    sequence: events[step - 1]?.sequence ?? initialSnapshot.sequence,
    bids: depth(bids),
    asks: depth(asks),
    openOrders: [...bids, ...asks].filter(order => !seedIds.has(order.orderId)),
    recentFills: recentFills.slice(-50),
    position,
    tradeCount,
  }
  return { snapshot, incoming, nextResting }
}

function subtractFill(order: OpenOrder, filled: number): OpenOrder | null {
  const quantity = order.quantity - filled
  return quantity > 0 ? { ...order, quantity } : null
}

function depth(orders: OpenOrder[]) {
  const levels: PriceLevel[] = []
  for (const { priceTicks, quantity } of orders) {
    const level = levels.at(-1)
    if (level?.priceTicks === priceTicks) {
      level.quantity += quantity
    } else {
      levels.push({ priceTicks, quantity })
    }
  }
  return levels
}
