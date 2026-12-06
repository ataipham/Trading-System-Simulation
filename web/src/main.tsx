import { Fragment, useEffect, useMemo, useRef, useState } from 'react'
import type { FormEvent } from 'react'
import { createRoot } from 'react-dom/client'
import { ApiError, IncompatibleServerError, readBook, readReplay, resetSession, sendCommand, startSession } from './api'
import type { CancellationReceipt, Fill, OrderCommand, OrderReceipt, PriceLevel, ReplayEvent, ReplayHistory, Scenario, Side, Snapshot } from './api'
import { loadPendingCommand, savePendingCommand } from './pendingCommand'
import { replayFrame } from './replay'
import './style.css'

const number = new Intl.NumberFormat('en-US')
const defaultPrice = '100.00'
const defaultQuantity = '25'
const unconfirmedAction = 'Your action could not be confirmed. Retry it to check the outcome.'

/**
 * Formats an integer tick price as dollars with two decimal places.
 * @param ticks Price in cents.
 * @returns Formatted dollar amount, such as $99.05.
 */
function dollars(ticks: number | bigint) {
  const cents = BigInt(ticks)
  return '$' + number.format(cents / 100n) + '.' + String(cents % 100n).padStart(2, '0')
}

/** Formats a price for the order ticket without currency or grouping characters. */
function priceInput(ticks: number) {
  return dollars(ticks).slice(1).replaceAll(',', '')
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
function Depth({ side, levels, max, onPrice, nextPrice }: {
  side: Side
  levels: PriceLevel[]
  max: number
  onPrice?: (priceTicks: number) => void
  nextPrice?: number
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
              <tr className={`depth-level${priceTicks === nextPrice ? ' next-match' : ''}`}
                key={priceTicks} style={{ backgroundSize: `${quantity / max * 100}% 100%` }}>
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

function eventDescription(event?: ReplayEvent) {
  switch (event?.type) {
    case 'accepted':
      return `Order #${event.order.orderId} accepted for ${number.format(event.order.quantity)} shares.`
    case 'fill':
      return `Order #${event.fill.incomingOrderId} filled ${number.format(event.fill.quantity)} shares at ${dollars(event.fill.priceTicks)} against order #${event.fill.restingOrderId}.`
    case 'rested':
      return `${number.format(event.order.quantity)} shares from order #${event.order.orderId} entered the book at ${dollars(event.order.priceTicks)}.`
    case 'cancelled':
      return `Cancelled ${number.format(event.cancellation.cancelledQuantity)} shares from order #${event.cancellation.orderId}.`
    default:
      return 'Starting book'
  }
}

/** Shows the current event and the next resting order at an intermediate match step. */
function ReplayControls({ history, step, frame, onStep }: {
  history: ReplayHistory
  step: number
  frame: ReturnType<typeof replayFrame>
  onStep: (step: number) => void
}) {
  const { snapshot, incoming, nextResting } = frame
  return (
    <section className="panel replay-panel" aria-label="Session replay">
      <div className="panel-title"><h2>Session replay</h2><span>Read only</span></div>
      <div className="replay-body">
        <div className="replay-nav">
          <button type="button" className="secondary-button" disabled={step === 0}
            onClick={() => onStep(step - 1)}>Previous event</button>
          <button type="button" className="secondary-button" disabled={step === history.events.length}
            onClick={() => onStep(step + 1)}>Next event</button>
          <span className="replay-sequence">Sequence {snapshot.sequence} of {history.finalSequence}</span>
        </div>
        <div className="replay-event" aria-live="polite">
          <p>{eventDescription(history.events[step - 1])}</p>
          {incoming && <p>{incoming.side === 'buy' ? 'Buyer' : 'Seller'} #{incoming.orderId} still wants {number.format(incoming.quantity)} shares.</p>}
          {nextResting && <p className="next-resting">
            Next {nextResting.side === 'sell' ? 'seller' : 'buyer'} #{nextResting.orderId} is at the front of the queue at {dollars(nextResting.priceTicks)}.
          </p>}
        </div>
      </div>
    </section>
  )
}

/** Renders the NVDA terminal and owns its session, form, and feedback state. */
function TradingLab() {
  const [snapshot, setSnapshot] = useState<Snapshot | null>(null)
  const [connection, setConnection] = useState<'connecting' | 'ready' | 'offline' | 'expired'>('connecting')
  const [side, setSide] = useState<Side>('buy')
  const [price, setPrice] = useState(defaultPrice)
  const [quantity, setQuantity] = useState(defaultQuantity)
  const [receipt, setReceipt] = useState<OrderReceipt | CancellationReceipt | null>(null)
  const [selectedFill, setSelectedFill] = useState<number | null>(null)
  const [error, setError] = useState('')
  const [pending, setPending] = useState<'place' | 'cancel' | 'reset' | 'replay' | 'live' | null>(null)
  const [retryCommand, setRetryCommand] = useState(loadPendingCommand)
  const [scenario, setScenario] = useState<Scenario>('sweep')
  const [replay, setReplay] = useState<{ history: ReplayHistory; step: number } | null>(null)
  const ticketTitle = useRef<HTMLHeadingElement>(null)
  const busy = pending !== null
  const canAct = connection === 'ready' && !busy && !replay
  const ticketReady = canAct && !retryCommand
  const frame = useMemo(() => replay && replayFrame(replay.history, replay.step), [replay])
  const view = frame?.snapshot ?? snapshot
  const scenarioChanged = snapshot !== null && scenario !== snapshot.scenario && !replay
  const ticks = parsePrice(price)
  const shares = parseQuantity(quantity)
  const limitValue = ticks === null || shares === null ? null : BigInt(ticks) * BigInt(shares)

  /** Drafts an order on the opposite side at the selected price. */
  function applyBookPrice(bookSide: Side, priceTicks: number) {
    setSide(bookSide === 'buy' ? 'sell' : 'buy')
    setPrice(priceInput(priceTicks))
    setError('')
    ticketTitle.current?.focus()
  }

  function rememberCommand(command: OrderCommand | null) {
    savePendingCommand(command)
    setRetryCommand(command)
  }

  /** Applies a snapshot and discards selections and receipts from a replaced simulation. */
  function applySnapshot(next: Snapshot) {
    if (next.simulationId !== snapshot?.simulationId) {
      setSelectedFill(null)
      setScenario(next.scenario)
      setReplay(null)
    }
    setReceipt(current => current?.simulationId === next.simulationId ? current : null)
    if (retryCommand && retryCommand.simulationId !== next.simulationId) {
      rememberCommand(null)
    } else if (!snapshot && retryCommand?.kind === 'place') {
      setSide(retryCommand.side)
      setPrice(priceInput(retryCommand.priceTicks))
      setQuantity(String(retryCommand.quantity))
    }
    setSnapshot(next)
  }

  /** Opens or resumes the browser's simulation and updates its connection status. */
  async function connect() {
    setConnection('connecting')
    setError('')
    try {
      const next = await startSession()
      applySnapshot(next)
      if (retryCommand?.simulationId === next.simulationId) setError(unconfirmedAction)
      setConnection('ready')
    } catch (failure) {
      setConnection('offline')
      setError(failure instanceof ApiError || failure instanceof IncompatibleServerError
        ? failure.message
        : 'Could not reach the simulator. Reconnect to try again.')
    }
  }

  useEffect(() => { void connect() }, [])

  function markExpired(failure: unknown) {
    if (!(failure instanceof ApiError) || failure.status !== 401) return false
    setConnection('expired')
    setError(failure.message)
    rememberCommand(null)
    return true
  }

  /**
   * Switches a fresh book immediately or explicitly replaces an active run.
   */
  async function reset(nextScenario: Scenario, onlyIfUnused = false) {
    if (!snapshot || !canAct) return

    setPending('reset')
    setError('')
    try {
      applySnapshot(await resetSession(nextScenario, snapshot.simulationId, onlyIfUnused))
      setSide('buy')
      setPrice(defaultPrice)
      setQuantity(defaultQuantity)
    } catch (failure) {
      if (failure instanceof ApiError && failure.code === 'simulationHasActivity') {
        await refreshAfterRejection()
      } else if (failure instanceof ApiError && failure.code === 'simulationChanged') {
        await refreshAfterRejection(failure.message)
      } else if (!markExpired(failure)) {
        if (failure instanceof ApiError && failure.status === 429) {
          setError(failure.message)
          return
        }
        setConnection('offline')
        setError(failure instanceof IncompatibleServerError
          ? failure.message
          : 'The reset could not be confirmed. Reconnect to check the current book.')
      }
    } finally {
      setPending(null)
    }
  }

  function chooseScenario(nextScenario: Scenario) {
    setScenario(nextScenario)
    if (snapshot?.apiVersion === 1 && nextScenario !== snapshot.scenario) {
      void reset(nextScenario, true)
    }
  }

  /**
   * Validates and submits a draft against the displayed simulation.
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

    await executeCommand({
      kind: 'place', simulationId: snapshot.simulationId, requestId: crypto.randomUUID(),
      side, priceTicks: ticks, quantity: shares,
    })
  }

  function cancel(orderId: number) {
    if (!snapshot || !ticketReady) return
    void executeCommand({
      kind: 'cancel', simulationId: snapshot.simulationId, requestId: crypto.randomUUID(), orderId,
    })
  }

  /** Refreshes after a definite rejection caused by a changed book. */
  async function refreshAfterRejection(message = '') {
    try {
      applySnapshot(await readBook())
      setConnection('ready')
      setError(message)
    } catch (failure) {
      if (!markExpired(failure)) {
        setConnection('offline')
        setError(`${message} Reconnect to refresh the book.`.trimStart())
      }
    }
  }

  /** Keeps a command's request ID when its outcome cannot be confirmed. */
  async function executeCommand(command: OrderCommand) {
    if (busy || replay) return
    setPending(command.kind)
    setError('')
    rememberCommand(command)
    setReceipt(null)
    let accepted = false
    try {
      setReceipt(await sendCommand(command))
      accepted = true
      rememberCommand(null)
      applySnapshot(await readBook())
      setConnection('ready')
    } catch (failure) {
      if (markExpired(failure)) return
      if (!accepted && failure instanceof ApiError && failure.status === 429) {
        setError(failure.message)
        return
      }
      if (!accepted && failure instanceof ApiError && (failure.code === 'simulationChanged' || failure.status === 404)) {
        rememberCommand(null)
        await refreshAfterRejection(failure.message)
      } else if (!accepted && failure instanceof ApiError && failure.status < 500 && failure.status !== 408) {
        rememberCommand(null)
        setConnection('ready')
        setError(failure.message)
      } else {
        setConnection('offline')
        setError(accepted
          ? 'Your action was accepted. Reconnect to refresh the book.'
          : unconfirmedAction)
      }
    } finally {
      setPending(null)
    }
  }

  /** Enters replay with the latest event selected, or refreshes the book when leaving. */
  async function toggleReplay() {
    if (!snapshot || busy) return
    setError('')
    setSelectedFill(null)
    setPending(replay ? 'live' : 'replay')
    try {
      if (replay) {
        setReplay(null)
        applySnapshot(await readBook())
      } else {
        const history = await readReplay(snapshot.simulationId)
        setReplay({ history, step: history.events.length })
      }
    } catch (failure) {
      if (failure instanceof ApiError && failure.code === 'simulationChanged') {
        await refreshAfterRejection(failure.message)
      } else if (!markExpired(failure)) {
        setConnection('offline')
        setError(failure instanceof ApiError ? failure.message : 'Could not load the book. Reconnect to try again.')
      }
    } finally {
      setPending(null)
    }
  }

  const bestBid = view?.bids[0]?.priceTicks
  const bestAsk = view?.asks[0]?.priceTicks
  const maxDepth = view
    ? [...view.bids, ...view.asks].reduce((max, level) => Math.max(max, level.quantity), 1)
    : 1
  const connectionLabel = { connecting: 'Connecting', ready: 'Connected', offline: 'Disconnected', expired: 'Session expired' }[connection]

  return (
    <>
      <header className="topbar">
        <div className="topbar-inner">
          <div className="brand"><span className="brand-mark" aria-hidden="true"><i /><i /><i /></span>Trading Lab</div>
          <div className="topbar-actions">
            <div className={`connection ${connection}`} role="status">{connectionLabel}</div>
            <button className="secondary-button" type="button" disabled={busy || (!replay && !canAct)}
              onClick={() => void toggleReplay()}>{replay ? 'Return to live' : 'View replay'}</button>
            <button className="secondary-button" type="button" disabled={!canAct}
              onClick={() => void reset(scenario)}>
              {pending === 'reset' ? 'Starting…' : scenarioChanged ? 'Apply scenario' : 'Reset simulation'}
            </button>
          </div>
        </div>
      </header>
      <main>
        <div className="instrument">
          <div><h1>NVDA</h1><p>NVIDIA Corporation</p></div>
          {view && (
            <div className="session-summary">
              <dl>
                <div><dt>Position</dt><dd>{number.format(view.position)} sh.</dd></div>
                <div><dt>Trades</dt><dd>{number.format(view.tradeCount)}</dd></div>
              </dl>
              <label className="scenario-picker">Scenario
                <select value={replay ? view.scenario : scenario} disabled={!canAct}
                  onChange={event => chooseScenario(event.target.value as Scenario)}>
                  <option value="sweep">Price priority</option>
                  <option value="fifo">Same-price FIFO</option>
                </select>
              </label>
              {scenarioChanged && pending !== 'reset' && canAct && (
                <p className="scenario-hint">
                  {snapshot.scenario === 'fifo' ? 'Same-price FIFO' : 'Price priority'} is still active.
                  {' '}Apply scenario to start a new run and clear this run’s history.
                </p>
              )}
            </div>
          )}
        </div>

        {replay && frame && <ReplayControls history={replay.history} step={replay.step} frame={frame}
          onStep={step => setReplay({ ...replay, step })} />}

        <div className="market-grid">
          <section className="panel book-panel">
            <div className="panel-title">
              <h2>Order book</h2>
              {view && <span>{replay ? 'Historical book' : connection === 'ready' ? 'Select a price to set your limit' : 'Last received snapshot'}</span>}
            </div>
            {view ? (
              <>
                <dl className="quotes">
                  <div><dt>Best bid</dt><dd className="buy-text">{bestBid === undefined ? '—' : dollars(bestBid)}</dd></div>
                  <div><dt>Spread</dt><dd>{bestBid === undefined || bestAsk === undefined ? '—' : dollars(bestAsk - bestBid)}</dd></div>
                  <div><dt>Best ask</dt><dd className="sell-text">{bestAsk === undefined ? '—' : dollars(bestAsk)}</dd></div>
                </dl>
                <div className="depth-grid">
                  <Depth side="buy" levels={view.bids} max={maxDepth}
                    nextPrice={frame?.nextResting?.side === 'buy' ? frame.nextResting.priceTicks : undefined}
                    onPrice={ticketReady ? priceTicks => applyBookPrice('buy', priceTicks) : undefined} />
                  <Depth side="sell" levels={view.asks} max={maxDepth}
                    nextPrice={frame?.nextResting?.side === 'sell' ? frame.nextResting.priceTicks : undefined}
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
              <fieldset disabled={busy || replay !== null || retryCommand !== null}>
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
                  {pending === 'place' ? 'Submitting…' : side === 'buy' ? 'Place buy order' : 'Place sell order'}
                </button>
              </fieldset>
              {error && <p className="error" role="alert">{error}</p>}
              {retryCommand && retryCommand.simulationId === snapshot?.simulationId && !replay && !busy && <button className="secondary-button reconnect" type="button"
                disabled={connection === 'connecting'}
                onClick={() => void executeCommand(retryCommand)}>Retry {retryCommand.kind === 'place' ? 'order' : 'cancellation'}</button>}
              {(connection === 'offline' || connection === 'expired') &&
                <button className="secondary-button reconnect" type="button" disabled={busy}
                  onClick={() => void connect()}>{connection === 'expired' ? 'Start new simulation' : 'Reconnect'}</button>}
            </form>
            {!replay && receipt && ('cancelledQuantity' in receipt
              ? <p className="receipt" role="status">Cancelled {number.format(receipt.cancelledQuantity)} shares from order #{receipt.orderId}.</p>
              : <Receipt receipt={receipt} />)}
          </section>
        </div>

        {view && (
          <div className="activity-grid">
            <TradeTape fills={view.recentFills} selection={selectedFill} onSelect={setSelectedFill} />
            <section className="panel">
              <div className="panel-title"><h2>Open orders</h2></div>
              <table className="activity-table open-orders-table" aria-label="Open orders">
                <thead><tr><th scope="col">Order</th><th scope="col">Side</th><th scope="col">Limit (USD)</th><th scope="col">Open</th>
                  {!replay && <th scope="col" className="order-actions"><span className="visually-hidden">Actions</span></th>}</tr></thead>
                <tbody>
                  {view.openOrders.map(order => (
                    <tr key={order.orderId}><td>#{order.orderId}</td>
                      <td className={`${order.side}-text`}>{order.side === 'buy' ? 'Buy' : 'Sell'}</td>
                      <td>{dollars(order.priceTicks)}</td><td>{number.format(order.quantity)}</td>
                      {!replay && <td className="order-actions"><button type="button" className="secondary-button cancel-button" disabled={!ticketReady}
                        aria-label={`Cancel order #${order.orderId}`} onClick={() => cancel(order.orderId)}>Cancel</button></td>}
                    </tr>
                  ))}
                  {!view.openOrders.length && <tr><td colSpan={replay ? 4 : 5} className="empty">You have no open orders.</td></tr>}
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
