package net.yehudae.esp32s3notificationsreceiver

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class RingingCallsTest {
    private var silent = false
    private var shown: CallInfo? = null
    private val calls = RingingCalls({ silent = it }, { shown = it })
    private val a = CallInfo(1, "A", "Phone")
    private val b = CallInfo(2, "B", "WhatsApp")

    @Test
    fun silenceEndsWithTheCall() {
        calls.onRinging(a)
        calls.silence(1)
        calls.onRinging(a) // posted again
        assertTrue(silent)
        calls.onEnded(1)
        assertFalse(silent)
        assertNull(shown)
    }

    @Test
    fun theNextCallRingsAlsoWhenTheFirstWasSilenced() {
        calls.onRinging(a)
        calls.silence(1)
        calls.onRinging(b)
        assertFalse(silent)
        assertEquals(b, shown)
    }

    @Test
    fun theCallThatStillRingsIsShownAgain() {
        calls.onRinging(a)
        calls.onRinging(b)
        calls.onEnded(2)
        assertEquals(a, shown)
        assertTrue(1 in calls && 2 !in calls)
        calls.onEnded(5)
        assertEquals(a, shown)
        calls.clear()
        assertNull(shown)
    }
}
