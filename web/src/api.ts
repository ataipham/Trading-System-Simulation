/** Side of an NVDA limit order. */
export type Side = 'buy' | 'sell'

/** One match at the resting order's price, as returned by the server. */
export interface Fill {
  /** Event sequence within the current simulation. */
  sequence: number
  /** ID of the order whose submission triggered the match. */
  incomingOrderId: number
  /** ID of the order already resting in the book. */
  restingOrderId: number
  /** Execution price in whole cents. */
  priceTicks: number
  /** Number of shares executed in this match. */
  quantity: number
}

/** Aggregate quantity resting at one price on one side of the book. */
export interface PriceLevel {
  /** Limit price in whole cents. */
  priceTicks: number
  /** Resting shares at this price. A depth row sums all orders at the level. */
  quantity: number
}

/**
 * An individual visitor order at its limit price.
 * The quantity is the remaining share count for this order.
 */
export interface OpenOrder extends PriceLevel {
  /** ID assigned by the session's matching engine. */
  orderId: number
  /** Side of the individual order. */
  side: Side
}

/**
 * Current book and activity for the browser's session.
 * Bids descend by price, asks ascend by price, and fills arrive oldest first.
 */
export interface Snapshot {
  /** ID of the current simulation. Resetting the book assigns a new ID. */
  simulationId: string
  symbol: 'NVDA'
  bids: PriceLevel[]
  asks: PriceLevel[]
  /** Individual open orders submitted by the visitor. */
  openOrders: OpenOrder[]
  /** At most 50 fills in chronological order. */
  recentFills: Fill[]
}

/** Result of a single submission, including its fills in execution order. */
export interface OrderReceipt {
  /** ID of the simulation that accepted this order. */
  simulationId: string
  /** Client request ID echoed by the server. */
  requestId: string
  /** ID assigned by the book on acceptance. */
  orderId: number
  /** Incoming order state immediately after matching. */
  status: 'resting' | 'partiallyFilled' | 'filled'
  /** Total shares matched immediately. */
  filledQuantity: number
  /** Shares resting after the submission. */
  remainingQuantity: number
  /** Event sequence assigned when the book accepted the order. */
  acceptedSequence: number
  /** Sequence of the last fill or resting event from this submission. */
  finalSequence: number
  /** Individual matches in execution order. */
  fills: Fill[]
}

/** Unsuccessful HTTP response carrying a status and a client-facing message. */
export class ApiError extends Error {
  /**
   * @param status HTTP status returned by the server.
   * @param message Server error message or a fallback.
   */
  constructor(readonly status: number, message: string) {
    super(message)
  }
}

/**
 * Sends a same-origin request and parses the response as JSON.
 *
 * @typeParam T - Expected successful response shape.
 * @param path Relative URL for a Trading Lab API endpoint.
 * @param options HTTP method, headers, and body when needed.
 * @returns Parsed JSON with the caller's expected type.
 * @throws {ApiError} If the server responds outside the 2xx range.
 */
async function request<T>(path: string, options?: RequestInit): Promise<T> {
  // Relative paths let fetch carry the session cookie on same-origin requests.
  const response = await fetch(path, options)
  if (!response.ok) {
    const body = await response.json().catch(() => null)
    const message = typeof body?.error === 'string' ? body.error : 'The simulator is unavailable.'
    throw new ApiError(response.status, message)
  }
  return response.json() as Promise<T>
}

/**
 * Opens or resumes a simulation with POST /api/session.
 * @returns The seeded or existing session snapshot.
 */
export const startSession = () => request<Snapshot>('/api/session', { method: 'POST' })

/**
 * Resets the current simulation with POST /api/session/reset.
 * @returns The starting book and empty activity for the current session.
 * @throws {ApiError} With status 401 if the session has no simulation.
 */
export const resetSession = () => request<Snapshot>('/api/session/reset', { method: 'POST' })

/**
 * Reads the current simulation state with GET /api/book.
 * @returns The current book, open orders, and recent fills.
 * @throws {ApiError} With status 401 if the session has no simulation.
 */
export const readBook = () => request<Snapshot>('/api/book')

/**
 * Submits an NVDA limit order with POST /api/orders and a new request ID.
 * @param simulationId ID of the simulation displayed in the ticket's book snapshot.
 * @param side Buy or sell side.
 * @param priceTicks Positive whole-cent limit price.
 * @param quantity Positive whole number of shares.
 * @returns Receipt for this submission. Call readBook to get the updated snapshot.
 * @throws {ApiError} With status 400 for invalid input, 401 for a missing simulation,
 * or 409 if the simulation has been replaced.
 */
export function placeOrder(simulationId: string, side: Side, priceTicks: number, quantity: number) {
  return request<OrderReceipt>('/api/orders', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ simulationId, requestId: crypto.randomUUID(), symbol: 'NVDA', side, priceTicks, quantity }),
  })
}
