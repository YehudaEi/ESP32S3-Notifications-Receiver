package net.yehudae.esp32s3notificationsreceiver

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class WatchSessionTest {
    private class FakePhone : Phone {
        val list = mutableListOf<WatchNotification>()
        val calls = mutableListOf<String>()
        var now = 1_000_000
        var offset = 120

        override fun notifications() = list.toList()
        override fun status() = PhoneStatus(80, false, false)
        override fun media(): MediaInfo? = null
        override fun call(): CallInfo? = null
        override fun cannedReplies() = listOf("yes", "", "no")
        override fun epochSeconds() = now
        override fun utcOffsetMinutes() = offset
        override fun dismiss(id: Int) { calls += "dismiss $id" }
        override fun runAction(id: Int, index: Int) { calls += "action $id $index" }
        override fun reply(id: Int, index: Int, text: String) { calls += "reply $id $index $text" }
        override fun mediaKey(key: MediaKey) { calls += "media $key" }
        override fun callAction(id: Int, action: CallAction) { calls += "call $id $action" }
        override fun findPhone(on: Boolean) { calls += "find $on" }
    }

    private val phone = FakePhone()
    private val sent = mutableListOf<ByteArray>()
    private val session = WatchSession(phone) { sent += it }
    private val hello = WatchEvent.Hello(Protocol.VERSION, 50)

    private fun n(id: Int, text: String = "text $id", time: Int = id) =
        WatchNotification(id, time, Category.MESSAGE, "app", "title", text)

    private fun commands() = sent.map { it[0].toInt() }
    private fun ids(cmd: Int) = sent.filter { it[0].toInt() == cmd }.map { it[4].toInt() }

    private fun connect() {
        session.onEvent(hello)
        sent.clear()
    }

    private fun reconnect() {
        session.onDisconnected()
        session.onEvent(hello)
    }

    @Test
    fun nothingIsSentBeforeHello() {
        session.notificationPosted(n(1))
        session.statusChanged()
        session.findWatch(true)
        assertTrue(sent.isEmpty())
    }

    @Test
    fun otherVersionIsNotSpokenTo() {
        session.onEvent(WatchEvent.Hello(3, 50))
        assertFalse(session.ready)
        assertTrue(sent.isEmpty())
    }

    @Test
    fun helloSyncsNewestFirstAndSilently() {
        phone.list += listOf(n(1), n(3), n(2))
        session.onEvent(hello)
        assertEquals(Protocol.Cmd.TIME, commands().first())
        assertEquals(listOf(3, 2, 1), ids(Protocol.Cmd.NOTIFY))
        val silent = WatchSession.encode(n(3).copy(silent = true))
        assertTrue(sent.any { it.contentEquals(silent) })
        val sync = commands().filter { it in 5..6 || it == 1 }
        assertEquals(listOf(5, 1, 1, 1, 6), sync)
    }

    @Test
    fun syncIsLimitedToWhatTheWatchHolds() {
        phone.list += (1..50).map { n(it) }
        session.onEvent(hello)
        assertEquals((50 downTo 21).toList(), ids(Protocol.Cmd.NOTIFY))
    }

    @Test
    fun removalIsSentOnlyForWhatTheWatchHas() {
        connect()
        session.notificationRemoved(1)
        assertTrue(sent.isEmpty())
        session.notificationPosted(n(1))
        session.notificationRemoved(1)
        assertEquals(listOf(1), ids(Protocol.Cmd.REMOVE))
    }

    @Test
    fun dismissedDoesNotComeBack() {
        connect()
        phone.list += n(1)
        session.notificationPosted(n(1))
        session.onDisconnected()
        session.onEvent(WatchEvent.Dismiss(1)) // the watch sends these ahead of HELLO
        assertEquals(listOf("dismiss 1"), phone.calls)
        sent.clear()
        session.onEvent(hello)
        assertTrue(ids(Protocol.Cmd.NOTIFY).isEmpty())
        /* The app posts the same again */
        session.notificationPosted(n(1))
        assertTrue(ids(Protocol.Cmd.NOTIFY).isEmpty())
        /* A new message in the same chat is news */
        session.notificationPosted(n(1, "another"))
        assertEquals(listOf(1), ids(Protocol.Cmd.NOTIFY))
    }

    @Test
    fun dismissingOldTextKeepsTheNewOne() {
        connect()
        phone.list += n(1)
        session.notificationPosted(n(1))
        session.onDisconnected()
        phone.list[0] = n(1, "never seen")
        session.notificationPosted(phone.list[0])
        session.onEvent(WatchEvent.Dismiss(1))
        assertTrue(phone.calls.isEmpty())
        session.onEvent(hello)
        assertEquals(listOf(1, 1), ids(Protocol.Cmd.NOTIFY))
    }

    @Test
    fun dismissAllLeavesWhatTheWatchNeverShowed() {
        connect()
        phone.list += listOf(n(1), n(2))
        session.notificationPosted(n(1))
        session.onEvent(WatchEvent.DismissAll)
        assertEquals(listOf("dismiss 1"), phone.calls)
    }

    @Test
    fun replyUsesTheListTheWatchHas() {
        connect()
        session.onEvent(WatchEvent.Reply(7, 0, 1))
        session.onEvent(WatchEvent.Reply(7, 0, 5))
        assertEquals(listOf("reply 7 0 no"), phone.calls)
    }

    @Test
    fun timeIsSentAgainWhenItMatters() {
        connect()
        session.minuteTick()
        assertTrue(sent.isEmpty())
        phone.offset = 180 // summer time
        session.minuteTick()
        assertEquals(listOf(Protocol.Cmd.TIME), commands())
        phone.now += 6 * 60 * 60
        session.minuteTick()
        session.minuteTick()
        assertEquals(2, sent.size)
    }

    @Test
    fun unchangedStatusIsNotSentAgain() {
        connect()
        session.statusChanged()
        session.mediaChanged()
        assertTrue(sent.isEmpty())
        reconnect()
        assertTrue(Protocol.Cmd.PHONE_STATUS in commands())
    }
}
