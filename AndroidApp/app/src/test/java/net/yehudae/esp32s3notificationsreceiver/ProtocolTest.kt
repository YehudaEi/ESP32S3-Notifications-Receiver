package net.yehudae.esp32s3notificationsreceiver

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class ProtocolTest {
    private fun hex(s: String) =
        s.split(' ').map { it.toInt(16).toByte() }.toByteArray()

    /** The example in docs/protocol.md. tests/unit checks the same bytes on the watch side. */
    @Test
    fun notificationMatchesTheSpecification() {
        val message = WatchSession.encode(
            WatchNotification(
                id = 0x11223344, timeSeconds = 1000, category = Category.MESSAGE, app = "WA",
                title = "אמא", text = "Hi", priority = true, revision = 5,
                actions = listOf(NotificationAction("Re", isReply = true)),
            )
        )
        assertArrayEquals(
            hex(
                "c0 01 01 04 00 44 33 22 11 02 04 00 e8 03 00 00 13 04 00 05 00 00 00 " +
                    "03 01 00 01 04 01 00 01 05 02 00 57 41 06 06 00 d7 90 d7 9e d7 90 07 02 00 48 69 08 03 00 01 52 65"
            ),
            Protocol.frames(message, 244).single()
        )
    }

    @Test
    fun longTitleIsNotCutToTheLengthOfAName() {
        fun titleBytes(letters: Int) = WatchSession.encode(
            WatchNotification(1, 0, Category.OTHER, "", "ש".repeat(letters), "")
        ).size - WatchSession.encode(WatchNotification(1, 0, Category.OTHER, "", "ש", "")).size + 2
        assertEquals(190, titleBytes(95))
        assertEquals(190, titleBytes(120)) // what the watch keeps, in whole letters
    }

    @Test
    fun longMessageIsSplitAndNumbered() {
        val message = ByteArray(1000) { it.toByte() }
        val frames = Protocol.frames(message, 20)
        assertTrue(frames.all { it.size <= 20 })
        assertEquals(0x80, frames.first()[0].toInt() and 0xff)
        assertEquals(1, frames[1][0].toInt())
        val last = frames.lastIndex
        assertEquals(0x40 or last, frames.last()[0].toInt() and 0xff)
        assertArrayEquals(message, frames.flatMap { it.drop(1) }.toByteArray())
    }

    @Test
    fun sequenceNumberWraps() {
        val frames = Protocol.frames(ByteArray(66), 2)
        assertEquals(63, frames[63][0].toInt() and 0xff)
        assertEquals(0, frames[64][0].toInt() and 0xff)
    }

    @Test
    fun textIsCutBetweenCharacters() {
        assertEquals("אב", Protocol.utf8("אבג", 5).toString(Charsets.UTF_8))
        assertEquals("a", Protocol.utf8("a🎉", 4).toString(Charsets.UTF_8))
        assertEquals("a🎉", Protocol.utf8("a🎉", 5).toString(Charsets.UTF_8))
    }

    @Test
    fun events() {
        assertEquals(WatchEvent.Hello(2, 55), Protocol.parseEvent(hex("c0 81 12 01 00 02 0a 01 00 37")))
        assertEquals(WatchEvent.Hello(2, null), Protocol.parseEvent(hex("c0 81 12 01 00 02")))
        assertEquals(WatchEvent.Dismiss(0xdeadbeef.toInt(), null),
            Protocol.parseEvent(hex("c0 82 01 04 00 ef be ad de")))
        assertEquals(WatchEvent.Dismiss(5, 0x11223344),
            Protocol.parseEvent(hex("c0 82 01 04 00 05 00 00 00 13 04 00 44 33 22 11")))
        assertEquals(WatchEvent.DismissAll, Protocol.parseEvent(hex("c0 83")))
        assertEquals(WatchEvent.Dismiss(5, 0x11223344, onPhone = false),
            Protocol.parseEvent(hex("c0 8a 01 04 00 05 00 00 00 13 04 00 44 33 22 11")))
        assertEquals(WatchEvent.HideAll, Protocol.parseEvent(hex("c0 8b")))
        assertEquals(WatchEvent.FindPhone(true), Protocol.parseEvent(hex("c0 84 0e 01 00 01")))
        assertEquals(WatchEvent.Media(MediaKey.NEXT), Protocol.parseEvent(hex("c0 86 11 01 00 01")))
        assertEquals(WatchEvent.Reply(7, 1, 2),
            Protocol.parseEvent(hex("c0 88 01 04 00 07 00 00 00 10 01 00 01 11 01 00 02")))
        assertEquals(WatchEvent.Call(7, CallAction.DECLINE),
            Protocol.parseEvent(hex("c0 89 01 04 00 07 00 00 00 11 01 00 01")))
    }

    @Test
    fun badEventsAreIgnored() {
        listOf("c0", "80 83", "c0 82", "c0 82 01 04 00 01", "c0 7f", "c0 86 11 01 00 63")
            .forEach { assertNull(it, Protocol.parseEvent(hex(it))) }
    }
}
