package net.yehudae.esp32s3notificationsreceiver

/** When to connect again after a connection ended. */
class RetryPolicy {
    private var delayMs = MIN_MS
    private var refusals = 0

    fun reset() {
        delayMs = MIN_MS
        refusals = 0
    }

    /** Milliseconds to wait, or null: stop, because the pairing is gone. */
    fun onClosed(end: WatchConnection.End, wasReady: Boolean): Long? {
        if (end.pairingFailed) return null
        /* At the edge of the range this happens again and again. It says nothing about
         * the pairing, and a timer would not run while the phone sleeps: Android waits
         * for the watch by itself from the moment it is asked to connect.
         */
        if (end.connected && (wasReady || end.signalLost)) return 0
        if (end.connected && ++refusals >= MAX_REFUSALS) return null
        return delayMs.also { delayMs = (it * 2).coerceAtMost(MAX_MS) }
    }

    companion object {
        const val MIN_MS = 2_000L
        const val MAX_MS = 60_000L
        const val MAX_REFUSALS = 4
    }
}
