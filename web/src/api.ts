/** Side of an NVDA limit order. */
export type Side = 'buy' | 'sell'
export type Scenario = 'sweep' | 'fifo'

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
  apiVersion?: number
  /** ID of the current simulation. Resetting the book assigns a new ID. */
  simulationId: string
  symbol: 'NVDA'
  scenario: Scenario
  scenarioVersion: number
  sequence: number
  position: number
  tradeCount: number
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

export interface CancellationReceipt {
  simulationId: string
  requestId: string
  orderId: number
  cancelledQuantity: number
  sequence: number
}

/** Keep the complete command and its ID together until the server confirms the outcome. */
export type OrderCommand = {
  simulationId: string
  requestId: string
} & (
  | { kind: 'place'; side: Side; priceTicks: number; quantity: number }
  | { kind: 'cancel'; orderId: number }
)

export type ReplayEvent =
  | { type: 'accepted' | 'rested'; sequence: number; order: OpenOrder }
  | { type: 'fill'; sequence: number; fill: Fill & { positionChange: number } }
  | { type: 'cancelled'; sequence: number; cancellation: Pick<CancellationReceipt, 'orderId' | 'cancelledQuantity' | 'sequence'> }

export interface ReplayHistory {
  initialSnapshot: Snapshot
  initialOrders: OpenOrder[]
  events: ReplayEvent[]
  finalSequence: number
}

/** Unsuccessful HTTP response carrying a status and a client-facing message. */
export class ApiError extends Error {
  /**
   * @param status HTTP status returned by the server.
   * @param message Server error message or a fallback.
   * @param code Optional machine-readable reason.
   */
  constructor(readonly status: number, message: string, readonly code?: string) {
    super(message)
  }
}

/** The connected server returned a snapshot from an incompatible version. */
export class IncompatibleServerError extends Error {
  constructor() {
    super('This page needs the current Trading Lab server. Rebuild and restart the C++ server, then reconnect.')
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
    const code = typeof body?.code === 'string' ? body.code : undefined
    throw new ApiError(response.status, message, code)
  }
  return response.json() as Promise<T>
}

/** Checks the fields introduced with cancellation and scenario support. */
function checkSnapshot(snapshot: Snapshot) {
  if (!snapshot || (snapshot.apiVersion !== undefined && snapshot.apiVersion !== 1)
    || (snapshot.scenario !== 'sweep' && snapshot.scenario !== 'fifo')
    || !Number.isSafeInteger(snapshot.position) || !Number.isSafeInteger(snapshot.tradeCount)) {
    throw new IncompatibleServerError()
  }
  return snapshot
}

/**
 * Opens or resumes a simulation with POST /api/session.
 * @returns The seeded or existing session snapshot.
 */
export const startSession = () => request<Snapshot>('/api/session', { method: 'POST' }).then(checkSnapshot)

/**
 * Resets the current simulation with POST /api/session/reset.
 * @param scenario Fixture to use for the new simulation.
 * @param simulationId ID of the book being replaced.
 * @param onlyIfUnused True when changing scenarios without confirmation.
 * @returns The starting book and empty activity for the current session.
 * @throws {ApiError} With status 401 if the session is missing or 409 if a reset precondition fails.
 */
export const resetSession = (scenario: Scenario, simulationId: string, onlyIfUnused: boolean) =>
  post<Snapshot>('/api/session/reset', { scenario, simulationId, onlyIfUnused }).then(checkSnapshot)

/**
 * Reads the current simulation state with GET /api/book.
 * @returns The current book, open orders, and recent fills.
 * @throws {ApiError} With status 401 if the session has no simulation.
 */
export const readBook = () => request<Snapshot>('/api/book').then(checkSnapshot)

/** Sends a JSON POST. */
function post<T>(path: string, data: object) {
  return request<T>(path, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(data),
  })
}

/** Sends a place or cancel command. Retrying passes the same command and request ID. */
export function sendCommand({ kind, ...body }: OrderCommand) {
  return post<OrderReceipt | CancellationReceipt>(kind === 'place' ? '/api/orders' : '/api/orders/cancel', {
    ...body, symbol: 'NVDA',
  })
}

/** Reads a timeline for the displayed simulation without changing the live book. */
export function readReplay(simulationId: string) {
  const query = new URLSearchParams({ simulationId })
  return request<ReplayHistory>(`/api/replay?${query}`)
}
