package net.yehudae.esp32s3notificationsreceiver

import net.yehudae.esp32s3notificationsreceiver.GattQueue.Failure
import net.yehudae.esp32s3notificationsreceiver.GattQueue.Kind
import org.junit.Assert.assertEquals
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.shadows.ShadowLooper
import java.util.concurrent.TimeUnit

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [36])
class GattQueueTest {
    private val failures = mutableListOf<Failure>()
    private val started = mutableListOf<String>()
    private val queue = GattQueue { failures += it }

    /** Like Android, refuses to write while another write is on its way */
    private var writing = false
    private fun subscribe(name: String) = queue.add(Kind.SUBSCRIBE) {
        (!writing).also { if (it) started += name; writing = true }
    }

    /** After the app was restarted Android still has the link, and tells its MTU by itself */
    @Test
    fun aReportThatNobodyAskedForEndsNothingElse() {
        queue.add(Kind.MTU) { true }
        queue.add(Kind.DISCOVER) { true }
        queue.done(Kind.MTU, true) // of the open link
        queue.done(Kind.MTU, true) // the answer
        subscribe("battery")
        subscribe("events")
        queue.done(Kind.DISCOVER, true)
        assertEquals(listOf("battery"), started)
        writing = false
        queue.done(Kind.SUBSCRIBE, true)
        assertEquals(listOf("battery", "events"), started)
        assertEquals(emptyList<Failure>(), failures)
    }

    @Test
    fun aCriticalFailureIsReportedWithItsReason() {
        queue.add(Kind.WRITE) { false }
        queue.add(Kind.WRITE) { true }
        queue.done(Kind.WRITE, false)
        queue.add(Kind.WRITE) { true }
        ShadowLooper.idleMainLooper(GattQueue.TIMEOUT_MS + 1, TimeUnit.MILLISECONDS)
        assertEquals(listOf(Failure.NOT_STARTED, Failure.REPORTED, Failure.TIMEOUT), failures)
    }

    @Test
    fun whatIsNotCriticalIsSkipped() {
        var delivered = false
        queue.add(Kind.SUBSCRIBE, critical = false, onDone = { delivered = true }) { false }
        queue.add(Kind.WRITE) { started += "next"; true }
        assertEquals(listOf("next"), started)
        assertEquals(false, delivered)
        assertEquals(emptyList<Failure>(), failures)
    }
}
