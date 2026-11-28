import { useEffect, useState } from 'react'
import type { FormEvent } from 'react'
import { createRoot } from 'react-dom/client'
import { ApiError, placeOrder, readBook, resetSession, startSession } from './api'
import type { Fill, OrderReceipt, PriceLevel, Side, Snapshot } from './api'
import './style.css'

const number = new Intl.NumberFormat('en-US')
const defaultPrice = '100.00'
const defaultQuantity = '25'

/**
 * Formats an integer tick price as dollars with two decimal places.
 * @param ticks Price in cents.
 * @returns Formatted dollar amount, such as $99.05.
 */
function dollars(ticks: number) {
  const cents = BigInt(ticks)
  return '$' + number.format(cents / 100n) + '.' + String(cents % 100n).padStart(2, '0')
}

/**
 * Parses a positive dollar amount with up to two decimal places.
 * @param value Raw price text from the order form.
 * @returns Integer cents, or null for invalid input or an unsafe integer.
 */
function parsePrice(value: string) {
  const parts = /^(\d+)(?:\.(\d{0,2}))?$/.exec(value.trim())
  if (!parts) return null
  // Convert the text to cents exactly before converting to a JSON number.
  const ticks = BigInt(parts[1]) * 100n + BigInt((parts[2] ?? '').padEnd(2, '0'))
  return ticks > 0n && ticks <= BigInt(Number.MAX_SAFE_INTEGER) ? Number(ticks) : null
}

/**
 * Renders one side of the book with bars scaled by resting quantity.
 * @param props Side, ordered price levels, and maximum quantity across both sides.
 * @returns Bid or ask depth table.
 */
function Depth({ side, levels, max }: { side: Side; levels: PriceLevel[]; max: number }) {
  const title = side === 'buy' ? 'Bids' : 'Asks'
  return (
    <div className={`depth ${side}`}>
      <div className="depth-title"><span className="depth-dot" />{title}</div>
      <table aria-label={title}>
        <thead><tr><th scope="col">Price (USD)</th><th scope="col">Shares</th></tr></thead>
        <tbody>
          {levels.map(({ priceTicks, quantity }) => (
            <tr key={priceTicks} style={{ backgroundSize: `${quantity / max * 100}% 100%` }}>
              <td>{dollars(priceTicks)}</td><td>{number.format(quantity)}</td>
            </tr>
          ))}
          {!levels.length && <tr><td colSpan={2} className="empty">No {title.toLowerCase()} resting.</td></tr>}
        </tbody>
      </table>
    </div>
  )
}

const statusNames = { resting: 'Resting', partiallyFilled: 'Partially filled', filled: 'Filled' }

/**
 * Displays the incoming order's outcome and its volume-weighted fill price.
 * @param props Receipt received from the order endpoint.
 * @returns Receipt panel for the latest submission.
 */
function Receipt({ receipt }: { receipt: OrderReceipt }) {
  const filled = BigInt(receipt.filledQuantity)
  const totalCents = receipt.fills.reduce((total, fill) => total + BigInt(fill.priceTicks) * BigInt(fill.quantity), 0n)
  const average = filled > 0n ? Number((totalCents + filled / 2n) / filled) : null

  return (
    <section className="receipt" aria-label="Order receipt" aria-live="polite">
      <div className="receipt-title">
        <strong>Order #{receipt.orderId}</strong>
        <span>{statusNames[receipt.status]}</span>
      </div>
      <div className="receipt-amounts">
        <span><b>{number.format(receipt.filledQuantity)}</b> filled</span>
        {average !== null && <span><b>{dollars(average)}</b> avg.</span>}
        <span><b>{number.format(receipt.remainingQuantity)}</b> open</span>
      </div>
    </section>
  )
}

/**
 * Shows recent fills newest first and the order IDs of the selected match.
 * @param props Chronological fills, the selected sequence, and its change callback.
 * @returns Trade tape and optional details for the selected fill.
 */
function TradeTape({ fills, selection, onSelect }: {
  fills: Fill[]
  selection: number | null
  onSelect: (sequence: number | null) => void
}) {
  const selected = fills.find(fill => fill.sequence === selection)

  return (
    <section className="panel lower-panel">
      <div className="panel-title"><h2>Recent fills</h2><span>Last 50</span></div>
      <table aria-label="Recent fills">
        <thead><tr><th scope="col">Fill</th><th scope="col">Price (USD)</th><th scope="col">Shares</th></tr></thead>
        <tbody>
          {[...fills].reverse().map(fill => (
            <tr key={fill.sequence} className={selected === fill ? 'selected' : undefined}>
              <td><button className="fill-link" aria-pressed={selected === fill}
                onClick={() => onSelect(selected === fill ? null : fill.sequence)}>#{fill.sequence}</button></td>
              <td>{dollars(fill.priceTicks)}</td><td>{number.format(fill.quantity)}</td>
            </tr>
          ))}
          {!fills.length && <tr><td colSpan={3} className="empty">No trades in this session yet.</td></tr>}
        </tbody>
      </table>
      {selected && (
        <dl className="fill-detail" aria-label={`Fill ${selected.sequence} details`}>
          <div><dt>Incoming order</dt><dd>#{selected.incomingOrderId}</dd></div>
          <div><dt>Resting order</dt><dd>#{selected.restingOrderId}</dd></div>
        </dl>
      )}
    </section>
  )
}

/** Renders the NVDA terminal and owns its session, form, and feedback state. */
function TradingLab() {
  const [snapshot, setSnapshot] = useState<Snapshot | null>(null)
  const [connection, setConnection] = useState<'connecting' | 'ready' | 'offline'>('connecting')
  const [side, setSide] = useState<Side>('buy')
  const [price, setPrice] = useState(defaultPrice)
  const [quantity, setQuantity] = useState(defaultQuantity)
  const [receipt, setReceipt] = useState<OrderReceipt | null>(null)
  const [selectedFill, setSelectedFill] = useState<number | null>(null)
  const [error, setError] = useState('')
  // Submit and reset both mutate the same session.
  const [pending, setPending] = useState<'order' | 'reset' | null>(null)
  const busy = pending !== null

  /** Applies a snapshot and discards selections and receipts from a replaced simulation. */
  function applySnapshot(next: Snapshot) {
    if (next.simulationId !== snapshot?.simulationId) {
      setSelectedFill(null)
    }
    setReceipt(current => current?.simulationId === next.simulationId ? current : null)
    setSnapshot(next)
  }

  /** Opens or resumes the browser's simulation and updates its connection status. */
  async function connect() {
    setConnection('connecting')
    setError('')
    try {
      applySnapshot(await startSession())
      setConnection('ready')
    } catch {
      setConnection('offline')
      setError('Could not reach the simulator. Reconnect to try again.')
    }
  }

  useEffect(() => { void connect() }, [])

  /**
   * Resets the current book and restores the order form defaults on success.
   * Clears the receipt and fill selection after the request ends.
   */
  async function reset() {
    if (connection !== 'ready' || busy) return

    setPending('reset')
    setError('')
    try {
      applySnapshot(await resetSession())
      setSide('buy')
      setPrice(defaultPrice)
      setQuantity(defaultQuantity)
    } catch {
      setConnection('offline')
      setError('The reset could not be confirmed. Reconnect to check the current book.')
    } finally {
      // A reset can reuse order IDs and event sequences in the fresh book.
      setReceipt(null)
      setSelectedFill(null)
      setPending(null)
    }
  }

  /**
   * Validates the order ticket, submits it, and refreshes the book after acceptance.
   * @param event Form submission event whose default navigation is prevented.
   */
  async function submit(event: FormEvent<HTMLFormElement>) {
    event.preventDefault()
    if (connection !== 'ready' || busy) return

    setError('')
    const ticks = parsePrice(price)
    if (ticks === null) {
      setError('Enter a positive price with no more than two decimal places.')
      return
    }
    const shares = Number(quantity)
    if (!/^\d+$/.test(quantity.trim()) || !Number.isInteger(shares) || shares < 1 || shares > 2_147_483_647) {
      setError('Enter a positive whole number of shares.')
      return
    }

    setPending('order')
    setReceipt(null)
    let accepted = false
    try {
      setReceipt(await placeOrder(side, ticks, shares))
      // A failed snapshot request can follow a successful order submission.
      accepted = true
      applySnapshot(await readBook())
    } catch (failure) {
      if (failure instanceof ApiError && failure.status === 400 && !accepted) {
        setError(failure.message)
      } else {
        setConnection('offline')
        setError(accepted
          ? 'Your order was accepted. Reconnect to refresh the book.'
          : 'The order could not be confirmed. Reconnect and check the book before trying again.')
      }
    } finally {
      setPending(null)
    }
  }

  const bestBid = snapshot?.bids[0]?.priceTicks
  const bestAsk = snapshot?.asks[0]?.priceTicks
  const maxDepth = snapshot
    ? [...snapshot.bids, ...snapshot.asks].reduce((max, level) => Math.max(max, level.quantity), 1)
    : 1
  const connectionLabel = { connecting: 'Connecting', ready: 'Connected', offline: 'Disconnected' }[connection]

  return (
    <>
      <header className="topbar">
        <div className="topbar-inner">
          <div className="brand"><span className="brand-mark" aria-hidden="true"><i /><i /><i /></span>Trading Lab</div>
          <div className="topbar-actions">
            <div className={`connection ${connection}`} role="status">{connectionLabel}</div>
            <button className="reset-button" type="button" disabled={connection !== 'ready' || busy}
              onClick={() => void reset()}>{pending === 'reset' ? 'Resetting…' : 'Reset simulation'}</button>
          </div>
        </div>
      </header>
      <main>
        <div className="market-header">
          <div className="instrument">
            <span className="ticker-mark" aria-hidden="true">N</span>
            <div><h1>NVDA</h1><p>NVIDIA · Limit order book</p></div>
          </div>
          <dl className="quotes">
            <div><dt>Best bid</dt><dd className="buy-text">{bestBid === undefined ? '—' : dollars(bestBid)}</dd></div>
            <div><dt>Best ask</dt><dd className="sell-text">{bestAsk === undefined ? '—' : dollars(bestAsk)}</dd></div>
            <div><dt>Spread</dt><dd>{bestBid === undefined || bestAsk === undefined ? '—' : dollars(bestAsk - bestBid)}</dd></div>
          </dl>
        </div>

        <div className="market-grid">
          <section className="panel book-panel">
            <div className="panel-title"><h2>Order book</h2><span>Market depth</span></div>
            {snapshot ? (
              <div className="depth-grid">
                <Depth side="buy" levels={snapshot.bids} max={maxDepth} />
                <Depth side="sell" levels={snapshot.asks} max={maxDepth} />
              </div>
            ) : (
              <p className="book-status" role="status">
                {connection === 'offline' ? 'Book unavailable.' : 'Loading book…'}
              </p>
            )}
          </section>

          <section className="panel ticket">
            <div className="panel-title"><h2>Order ticket</h2><span>Limit</span></div>
            <form onSubmit={submit}>
              <fieldset disabled={busy}>
                <legend className="visually-hidden">Side</legend>
                <div className="side-toggle">
                  <label className="buy option"><input type="radio" name="side" checked={side === 'buy'} onChange={() => setSide('buy')} /><span>Buy</span></label>
                  <label className="sell option"><input type="radio" name="side" checked={side === 'sell'} onChange={() => setSide('sell')} /><span>Sell</span></label>
                </div>
                <div className="ticket-fields">
                  <label>Limit price <span>USD</span><input inputMode="decimal" value={price} maxLength={22} onChange={e => setPrice(e.target.value)} /></label>
                  <label>Quantity <span>shares</span><input inputMode="numeric" value={quantity} maxLength={10} onChange={e => setQuantity(e.target.value)} /></label>
                </div>
                <button className={`submit ${side}`} disabled={connection !== 'ready' || busy}>
                  {pending === 'order' ? 'Submitting…' : side === 'buy' ? 'Place buy order' : 'Place sell order'}
                </button>
              </fieldset>
              {error && <p className="error" role="alert">{error}</p>}
              {connection === 'offline' && <button className="reconnect" type="button" onClick={() => void connect()}>Reconnect</button>}
            </form>
            {receipt && <Receipt receipt={receipt} />}
          </section>
        </div>

        {snapshot && (
          <div className="activity-grid">
            <TradeTape fills={snapshot.recentFills} selection={selectedFill} onSelect={setSelectedFill} />
            <section className="panel lower-panel">
              <div className="panel-title"><h2>Open orders</h2><span>Your orders</span></div>
              <table aria-label="Open orders">
                <thead><tr><th scope="col">Order</th><th scope="col">Side</th><th scope="col">Limit (USD)</th><th scope="col">Open</th></tr></thead>
                <tbody>
                  {snapshot.openOrders.map(order => (
                    <tr key={order.orderId}><td>#{order.orderId}</td>
                      <td className={`${order.side}-text`}>{order.side === 'buy' ? 'Buy' : 'Sell'}</td>
                      <td>{dollars(order.priceTicks)}</td><td>{number.format(order.quantity)}</td></tr>
                  ))}
                  {!snapshot.openOrders.length && <tr><td colSpan={4} className="empty">You have no open orders.</td></tr>}
                </tbody>
              </table>
            </section>
          </div>
        )}
      </main>
    </>
  )
}

createRoot(document.getElementById('root')!).render(<TradingLab />)
