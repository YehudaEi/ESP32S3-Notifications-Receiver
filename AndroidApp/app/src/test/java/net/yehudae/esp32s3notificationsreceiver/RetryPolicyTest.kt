package net.yehudae.esp32s3notificationsreceiver

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class RetryPolicyTest {
    private val policy = RetryPolicy()
    private val far = WatchConnection.End(connected = true, signalLost = true)
    private val refused = WatchConnection.End(connected = true)
    private val failed = WatchConnection.End(connected = false)

    @Test
    fun aWeakSignalNeverStopsIt() {
        repeat(50) { assertEquals(0L, policy.onClosed(far, wasReady = false)) }
    }

    @Test
    fun outOfRangeIsWaitedForAtOnce() {
        /* A timer does not run while the phone sleeps */
        assertEquals(0L, policy.onClosed(far, wasReady = true))
        assertEquals(0L, policy.onClosed(refused, wasReady = true))
    }

    @Test
    fun aWatchThatKeepsRefusingForgotThePairing() {
        repeat(3) { assertTrue(policy.onClosed(refused, wasReady = false)!! > 0) }
        assertNull(policy.onClosed(refused, wasReady = false))
        policy.reset()
        assertEquals(RetryPolicy.MIN_MS, policy.onClosed(refused, wasReady = false))
    }

    @Test
    fun attemptsThatNeverConnectSlowDownAndGoOn() {
        val delays = (1..20).map { policy.onClosed(failed, wasReady = false)!! }
        assertEquals(RetryPolicy.MIN_MS, delays.first())
        assertEquals(RetryPolicy.MAX_MS, delays.last())
    }

    @Test
    fun failedPairingIsNotRepeated() {
        assertNull(policy.onClosed(WatchConnection.End(true, pairingFailed = true), false))
    }
}
