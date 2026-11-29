import type { OrderCommand } from './api'

const storageKey = 'trading-lab.pending-command'

function positiveInteger(value: unknown): value is number {
  return typeof value === 'number' && Number.isSafeInteger(value) && value > 0
}

/** Restores a command saved by this tab before its outcome was confirmed. */
export function loadPendingCommand(): OrderCommand | null {
  try {
    const saved = sessionStorage.getItem(storageKey)
    if (!saved) return null

    const command = JSON.parse(saved) as Partial<OrderCommand> | null
    const simulationId = command?.simulationId
    const requestId = command?.requestId
    if (!command || typeof simulationId !== 'string' || !simulationId
      || typeof requestId !== 'string' || !requestId) return null

    if (command.kind === 'cancel' && positiveInteger(command.orderId)) {
      return { kind: 'cancel', simulationId, requestId, orderId: command.orderId }
    }
    if (command.kind === 'place' && (command.side === 'buy' || command.side === 'sell')
      && positiveInteger(command.priceTicks) && positiveInteger(command.quantity)) {
      return {
        kind: 'place', simulationId, requestId, side: command.side,
        priceTicks: command.priceTicks, quantity: command.quantity,
      }
    }
  } catch {
    // Storage can be blocked or contain invalid JSON.
  }
  return null
}

/** Saves a pending command before dispatch or removes it once resolved. */
export function savePendingCommand(command: OrderCommand | null) {
  try {
    if (command) {
      sessionStorage.setItem(storageKey, JSON.stringify(command))
    } else {
      sessionStorage.removeItem(storageKey)
    }
  } catch {
    // The page still retains the pending command in memory.
  }
}
