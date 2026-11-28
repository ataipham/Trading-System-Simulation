export type Side = 'buy' | 'sell'

export interface Fill {
  sequence: number
  incomingOrderId: number
  restingOrderId: number
  priceTicks: number
  quantity: number
}

export interface PriceLevel {
  priceTicks: number
  quantity: number
}

export interface OpenOrder extends PriceLevel {
  orderId: number
  side: Side
}

export interface Snapshot {
  symbol: 'NVDA'
  bids: PriceLevel[]
  asks: PriceLevel[]
  openOrders: OpenOrder[]
  recentFills: Fill[]
}

export interface OrderReceipt {
  requestId: string
  orderId: number
  status: 'resting' | 'partiallyFilled' | 'filled'
  filledQuantity: number
  remainingQuantity: number
  acceptedSequence: number
  finalSequence: number
  fills: Fill[]
}

export class ApiError extends Error {
  constructor(readonly status: number, message: string) {
    super(message)
  }
}

async function request<T>(path: string, options?: RequestInit): Promise<T> {
  const response = await fetch(path, options)
  if (!response.ok) {
    const body = await response.json().catch(() => null)
    const message = typeof body?.error === 'string' ? body.error : 'The simulator is unavailable.'
    throw new ApiError(response.status, message)
  }
  return response.json() as Promise<T>
}

export const startSession = () => request<Snapshot>('/api/session', { method: 'POST' })
export const resetSession = () => request<Snapshot>('/api/session/reset', { method: 'POST' })
export const readBook = () => request<Snapshot>('/api/book')

export function placeOrder(side: Side, priceTicks: number, quantity: number) {
  return request<OrderReceipt>('/api/orders', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ requestId: crypto.randomUUID(), symbol: 'NVDA', side, priceTicks, quantity }),
  })
}
