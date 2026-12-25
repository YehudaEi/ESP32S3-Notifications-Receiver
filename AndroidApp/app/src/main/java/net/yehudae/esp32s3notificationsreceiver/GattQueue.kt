package net.yehudae.esp32s3notificationsreceiver

import android.os.Handler
import android.os.Looper

/**
 * Runs GATT operations one after the other. Android drops one that starts before the
 * previous one ended. It also reports things that nobody asked for, like the MTU of a
 * link that was already open, so a report ends only an operation of its own [Kind].
 */
class GattQueue(private val onFailed: (Failure) -> Unit) {
    enum class Kind { MTU, DISCOVER, SUBSCRIBE, WRITE }

    /** [NOT_STARTED]: refused by this phone, so it says nothing about the watch. */
    enum class Failure { NOT_STARTED, REPORTED, TIMEOUT }

    private class Op(
        val kind: Kind, val critical: Boolean, val onDone: () -> Unit, val start: () -> Boolean,
    )

    private val handler = Handler(Looper.getMainLooper())
    private val queue = ArrayDeque<Op>()
    private var running: Op? = null
    private val timeout = Runnable { onFailed(Failure.TIMEOUT) }

    fun add(kind: Kind, critical: Boolean = true, onDone: () -> Unit = {}, start: () -> Boolean) {
        queue.addLast(Op(kind, critical, onDone, start))
        next()
    }

    fun isRunning(kind: Kind) = running?.kind == kind

    fun done(kind: Kind, success: Boolean) {
        if (isRunning(kind)) finish(if (success) null else Failure.REPORTED)
    }

    fun clear() {
        handler.removeCallbacks(timeout)
        queue.clear()
        running = null
    }

    private fun next() {
        while (running == null) {
            val op = queue.removeFirstOrNull() ?: return
            running = op
            if (op.start()) {
                handler.postDelayed(timeout, TIMEOUT_MS)
            } else {
                finish(Failure.NOT_STARTED)
            }
        }
    }

    private fun finish(failure: Failure?) {
        val op = running ?: return
        handler.removeCallbacks(timeout)
        running = null
        if (failure != null && op.critical) {
            onFailed(failure)
            return
        }
        if (failure == null) op.onDone()
        next()
    }

    companion object {
        const val TIMEOUT_MS = 15_000L
    }
}
