import { Fragment, useEffect, useRef, useState } from 'react'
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
function dollars(ticks: number | bigint) {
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

/** Parses the ticket quantity within the engine's supported integer range. */
function parseQuantity(value: string) {
  const shares = Number(value)
  return /^\d+$/.test(value.trim()) && Number.isInteger(shares) && shares >= 1 && shares <= 2_147_483_647
    ? shares
    : null
}

/**
 * Renders one side of the book with bars scaled by resting quantity.
 * @param props Side, price levels, shared scale, and the optional action for selecting a price.
 * @returns Bid or ask depth table.
 */
function Depth({ side, levels, max, onPrice }: {
  side: Side
  levels: PriceLevel[]
  max: number
  onPrice?: (priceTicks: number) => void
}) {
  const isBid = side === 'buy'
  const title = isBid ? 'Bids' : 'Asks'
  const ticketSide = isBid ? 'sell' : 'buy'

  return (
    <div className={`depth ${side}`}>
      <h3 className="depth-title">{title}</h3>
      <table aria-label={title}>
        <thead>
          <tr>{(isBid ? ['Shares', 'Price'] : ['Price', 'Shares']).map(label => (
            <th scope="col" key={label} className={`depth-${label.toLowerCase()}`}>{label}</th>
          ))}</tr>
        </thead>
        <tbody>
          {levels.map(({ priceTicks, quantity }) => {
            const price = dollars(priceTicks)
            const priceCell = (
              <td className="depth-price">
                <button type="button" className="depth-price-button" disabled={!onPrice}
                  aria-label={`Set ${ticketSide} limit to ${price}`}
                  onClick={() => onPrice?.(priceTicks)}>{price}</button>
              </td>
            )
            const shareCell = <td className="depth-shares">{number.format(quantity)}</td>
            return (
              <tr className="depth-level" key={priceTicks} style={{ backgroundSize: `${quantity / max * 100}% 100%` }}>
                {isBid ? <>{shareCell}{priceCell}</> : <>{priceCell}{shareCell}</>}
              </tr>
            )
          })}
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
  const filledPercent = receipt.filledQuantity / (receipt.filledQuantity + receipt.remainingQuantity) * 100

  return (
    <section className="receipt" aria-label="Order receipt" aria-live="polite">
      <div className="receipt-title">
        <strong>Order #{receipt.orderId}</strong>
        <span>{statusNames[receipt.status]}</span>
      </div>
      <div className="fill-progress" aria-hidden="true"><span style={{ width: `${filledPercent}%` }} /></div>
      <dl className="receipt-amounts">
        <div><dt>Filled</dt><dd>{number.format(receipt.filledQuantity)} sh.</dd></div>
        <div><dt>Avg. fill price</dt><dd>{average === null ? '—' : dollars(average)}</dd></div>
        <div><dt>Open</dt><dd>{number.format(receipt.remainingQuantity)} sh.</dd></div>
      </dl>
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
    <section className="panel">
      <div className="panel-title"><h2>Recent fills</h2></div>
      <table className="activity-table" aria-label="Recent fills">
        <thead><tr><th scope="col">Fill</th><th scope="col">Price (USD)</th><th scope="col">Shares</th></tr></thead>
        <tbody>
          {[...fills].reverse().map(fill => (
            <Fragment key={fill.sequence}>
              <tr className={selected === fill ? 'selected' : undefined}>
                <td><button type="button" className="fill-link" aria-expanded={selected === fill}
                  aria-label={`Fill ${fill.sequence} details`}
                  onClick={() => onSelect(selected === fill ? null : fill.sequence)}>#{fill.sequence}</button></td>
                <td>{dollars(fill.priceTicks)}</td><td>{number.format(fill.quantity)}</td>
              </tr>
              {selected === fill && (
                <tr className="fill-detail-row">
                  <td colSpan={3}>
                    <dl className="fill-detail" aria-label={`Fill ${fill.sequence} details`}>
                      <div><dt>Incoming order</dt><dd>#{fill.incomingOrderId}</dd></div>
                      <div><dt>Resting order</dt><dd>#{fill.restingOrderId}</dd></div>
                    </dl>
                  </td>
                </tr>
              )}
            </Fragment>
          ))}
          {!fills.length && <tr><td colSpan={3} className="empty">No trades in this session yet.</td></tr>}
        </tbody>
      </table>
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
  const ticketTitle = useRef<HTMLHeadingElement>(null)
  const busy = pending !== null
  const ticketReady = connection === 'ready' && !busy
  const ticks = parsePrice(price)
  const shares = parseQuantity(quantity)
  const limitValue = ticks === null || shares === null ? null : BigInt(ticks) * BigInt(shares)

  /** Drafts an order on the opposite side at the selected price. */
  function applyBookPrice(bookSide: Side, priceTicks: number) {
    setSide(bookSide === 'buy' ? 'sell' : 'buy')
    setPrice(dollars(priceTicks).slice(1).replaceAll(',', ''))
    setError('')
    ticketTitle.current?.focus()
  }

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
   * Submits against the displayed simulation and refreshes after acceptance or a reset conflict.
   * @param event Form submission event whose default navigation is prevented.
   */
  async function submit(event: FormEvent<HTMLFormElement>) {
    event.preventDefault()
    if (!snapshot || !ticketReady) return

    setError('')
    if (ticks === null) {
      setError('Enter a positive price with no more than two decimal places.')
      return
    }
    if (shares === null) {
      setError('Enter a positive whole number of shares.')
      return
    }

    setPending('order')
    setReceipt(null)
    let accepted = false
    try {
      setReceipt(await placeOrder(snapshot.simulationId, side, ticks, shares))
      // A failed snapshot request can follow a successful order submission.
      accepted = true
      applySnapshot(await readBook())
    } catch (failure) {
      if (!accepted && failure instanceof ApiError && failure.status === 409) {
        try {
          applySnapshot(await readBook())
          setError(failure.message)
        } catch {
          setConnection('offline')
          setError('The simulation changed. Reconnect to review the book before submitting again.')
        }
      } else if (!accepted && failure instanceof ApiError && failure.status === 400) {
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
            <button className="secondary-button" type="button" disabled={!ticketReady}
              onClick={() => void reset()}>{pending === 'reset' ? 'Resetting…' : 'Reset simulation'}</button>
          </div>
        </div>
      </header>
      <main>
        <div className="instrument">
          <h1>NVDA</h1>
          <p>NVIDIA Corporation</p>
        </div>

        <div className="market-grid">
          <section className="panel book-panel">
            <div className="panel-title">
              <h2>Order book</h2>
              {snapshot && <span>{connection === 'ready' ? 'Select a price to set your limit' : 'Last received snapshot'}</span>}
            </div>
            {snapshot ? (
              <>
                <dl className="quotes">
                  <div><dt>Best bid</dt><dd className="buy-text">{bestBid === undefined ? '—' : dollars(bestBid)}</dd></div>
                  <div><dt>Spread</dt><dd>{bestBid === undefined || bestAsk === undefined ? '—' : dollars(bestAsk - bestBid)}</dd></div>
                  <div><dt>Best ask</dt><dd className="sell-text">{bestAsk === undefined ? '—' : dollars(bestAsk)}</dd></div>
                </dl>
                <div className="depth-grid">
                  <Depth side="buy" levels={snapshot.bids} max={maxDepth}
                    onPrice={ticketReady ? priceTicks => applyBookPrice('buy', priceTicks) : undefined} />
                  <Depth side="sell" levels={snapshot.asks} max={maxDepth}
                    onPrice={ticketReady ? priceTicks => applyBookPrice('sell', priceTicks) : undefined} />
                </div>
              </>
            ) : (
              <p className="book-status" role="status">
                {connection === 'offline' ? 'Book unavailable.' : 'Loading book…'}
              </p>
            )}
          </section>

          <section className="panel ticket">
            <div className="panel-title"><h2 ref={ticketTitle} tabIndex={-1}>Order ticket</h2><span>Limit order</span></div>
            <form onSubmit={submit}>
              <fieldset disabled={busy}>
                <legend className="visually-hidden">Side</legend>
                <div className="side-toggle">
                  <label className="buy option"><input type="radio" name="side" checked={side === 'buy'} onChange={() => setSide('buy')} /><span>Buy</span></label>
                  <label className="sell option"><input type="radio" name="side" checked={side === 'sell'} onChange={() => setSide('sell')} /><span>Sell</span></label>
                </div>
                <div className="ticket-fields">
                  <label>Limit price
                    <span className="ticket-input">
                      <span aria-hidden="true">$</span>
                      <input inputMode="decimal" value={price} maxLength={22} onChange={e => setPrice(e.target.value)} />
                    </span>
                  </label>
                  <label>Shares
                    <span className="ticket-input">
                      <input inputMode="numeric" value={quantity} maxLength={10} onChange={e => setQuantity(e.target.value)} />
                    </span>
                  </label>
                </div>
                <dl className="limit-value"><div>
                  <dt>Limit value</dt><dd>{limitValue === null ? '—' : dollars(limitValue)}</dd>
                </div></dl>
                <button className={`submit ${side}`} disabled={!ticketReady}>
                  {pending === 'order' ? 'Submitting…' : side === 'buy' ? 'Place buy order' : 'Place sell order'}
                </button>
              </fieldset>
              {error && <p className="error" role="alert">{error}</p>}
              {connection === 'offline' && <button className="secondary-button reconnect" type="button" onClick={() => void connect()}>Reconnect</button>}
            </form>
            {receipt && <Receipt receipt={receipt} />}
          </section>
        </div>

        {snapshot && (
          <div className="activity-grid">
            <TradeTape fills={snapshot.recentFills} selection={selectedFill} onSelect={setSelectedFill} />
            <section className="panel">
              <div className="panel-title"><h2>Open orders</h2></div>
              <table className="activity-table" aria-label="Open orders">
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
