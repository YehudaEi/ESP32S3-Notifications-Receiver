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

        var readable = true
        var quiet = false
        var canCall = true

        override fun notifications() = list.toList().takeIf { readable }
        override fun isQuiet() = quiet
        override fun status() = PhoneStatus(80, false, false, false)
        var volume: Int? = 40
        var media: MediaInfo? = null
        var elapsed = 5000L
        override fun media() = media
        override fun elapsedMs() = elapsed
        override fun volume() = volume
        override fun cannedReplies() = listOf("yes", "", "no")
        override fun icon(id: Int) = ByteArray(800) { 9 }.takeIf { id == 0x11223344 }
        override fun epochSeconds() = now
        override fun utcOffsetMinutes() = offset
        override var removedOnWatch = emptyMap<Int, Int>()
        override fun dismiss(id: Int) { calls += "dismiss $id" }
        override fun runAction(id: Int, index: Int) { calls += "action $id $index" }
        override fun reply(id: Int, index: Int, text: String) { calls += "reply $id $index $text" }
        override fun mediaKey(key: MediaKey) { calls += "media $key" }
        override fun callAction(id: Int, action: CallAction) = canCall.also { calls += "call $id $action" }
        override fun findPhone(on: Boolean) { calls += "find $on" }
        override fun watchFound() { calls += "found" }
    }

    private val phone = FakePhone()
    private val sent = mutableListOf<ByteArray>()
    private var linkWorks = true
    private val session = WatchSession(phone) { message, onDelivered ->
        sent += message
        if (linkWorks) onDelivered()
    }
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
        session.onEvent(WatchEvent.Dismiss(1, null)) // the watch sends these ahead of HELLO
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
    fun hiddenOnTheWatchStaysOnThePhoneAndDoesNotComeBack() {
        phone.list += listOf(n(1), n(2))
        connect()
        session.onEvent(WatchEvent.Dismiss(1, n(1).revision, onPhone = false))
        assertTrue(phone.calls.isEmpty())
        reconnect()
        assertEquals(listOf(2), ids(Protocol.Cmd.NOTIFY))

        /* The app was stopped and started */
        sent.clear()
        val restarted = WatchSession(phone) { message, _ -> sent += message }
        restarted.onEvent(hello)
        assertEquals(listOf(2), ids(Protocol.Cmd.NOTIFY))

        /* A new message in the same chat */
        sent.clear()
        phone.list[0] = n(1, "new")
        restarted.notificationPosted(n(1, "new"))
        assertEquals(listOf(1), ids(Protocol.Cmd.NOTIFY))
        assertTrue(phone.removedOnWatch.isEmpty())
    }

    @Test
    fun hideAllKeepsEverythingOnThePhone() {
        phone.list += listOf(n(1), n(2))
        connect()
        session.onEvent(WatchEvent.HideAll)
        assertTrue(phone.calls.isEmpty())
        reconnect()
        assertTrue(ids(Protocol.Cmd.NOTIFY).isEmpty())
    }

    @Test
    fun dismissingOldTextKeepsTheNewOne() {
        connect()
        phone.list += n(1)
        session.notificationPosted(n(1))
        session.onDisconnected()
        phone.list[0] = n(1, "never seen")
        session.notificationPosted(phone.list[0])
        session.onEvent(WatchEvent.Dismiss(1, null))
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
    fun dismissAllLeavesWhatTheWatchHadNoRoomFor() {
        connect()
        (1..40).forEach {
            phone.list += n(it)
            session.notificationPosted(n(it))
        }
        session.onEvent(WatchEvent.DismissAll)
        assertEquals((11..40).map { "dismiss $it" }.toSet(), phone.calls.toSet())
    }

    @Test
    fun dismissAllLeavesWhatIsStillOnTheWay() {
        connect()
        phone.list += listOf(n(1), n(2))
        session.notificationPosted(n(1))
        linkWorks = false
        session.notificationPosted(n(2))
        session.onEvent(WatchEvent.DismissAll)
        assertEquals(listOf("dismiss 1"), phone.calls)
    }

    @Test
    fun aSilencedCallDoesNotComeBackAfterAnotherOne() {
        val first = CallInfo(7, "Dana", "Phone")
        fun shown() = sent.count { it[0].toInt() == Protocol.Cmd.CALL && it.size > 5 && it[8].toInt() == 7 }
        connect()
        session.callChanged(first)
        assertEquals(1, shown())
        session.onEvent(WatchEvent.Call(7, CallAction.SILENCE))
        session.callChanged(CallInfo(8, "Avi", "WhatsApp"))
        session.callChanged(first)
        assertEquals("it still rings, and was silenced", 1, shown())
        session.callChanged(CallInfo(8, "Avi", "WhatsApp"))
        session.callEnded(7)
        session.callChanged(first)
        assertEquals("a new call with the same id", 2, shown())
    }

    @Test
    fun theIconIsSentWhenTheWatchAsks() {
        connect()
        session.notificationPosted(n(1).copy(icon = 0x11223344))
        assertEquals("not by itself", listOf(Protocol.Cmd.NOTIFY), commands())
        sent.clear()
        session.onEvent(Protocol.parseEvent(byteArrayOf(-64, -116, 25, 4, 0, 0x44, 0x33, 0x22, 0x11))!!)
        val head = byteArrayOf(0x0c, 25, 4, 0, 0x44, 0x33, 0x22, 0x11, 26, 0x20, 3)
        assertTrue(sent.single().contentEquals(head + ByteArray(800) { 9 }))
        session.onEvent(WatchEvent.Icon(5)) // of an app that is gone
        assertEquals(1, sent.size)
    }

    @Test
    fun replyUsesTheListTheWatchHas() {
        phone.list += n(7)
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
    fun volumeIsSentWhenItReallyChanged() {
        connect()
        session.onEvent(WatchEvent.Media(MediaKey.VOLUME_UP))
        session.mediaChanged() // already at the limit, for example
        assertTrue(sent.isEmpty())
        phone.volume = 47
        session.mediaChanged()
        assertEquals(1, sent.size)
        /* Also when nothing plays: the command, then only the volume */
        assertEquals(
            listOf<Byte>(Protocol.Cmd.MEDIA.toByte(), Protocol.Tag.VOLUME.toByte(), 1, 0, 47),
            sent[0].toList()
        )
    }

    private fun play(positionMs: Long, speed: Int = 100) {
        phone.media = MediaInfo("t", "a", speed > 0, Progress(positionMs, 200_000, speed, phone.elapsed))
        session.mediaChanged()
    }

    @Test
    fun aSongThatJustGoesOnIsNotSentAgain() {
        connect()
        play(10_000)
        assertEquals(1, sent.size)
        phone.elapsed += 30_000
        session.mediaChanged()
        play(40_300) // the app reports where it is
        assertEquals(1, sent.size)
        play(90_000) // moved by the user
        assertEquals(2, sent.size)
        play(90_000, speed = 0) // paused
        assertEquals(3, sent.size)
    }

    @Test
    fun thePositionIsAsOfTheSending() {
        connect()
        phone.media = MediaInfo("t", "a", true, Progress(10_000, 200_000, 150, phone.elapsed))
        phone.elapsed += 2000
        session.mediaChanged()
        val expected = MessageBuilder(Protocol.Cmd.MEDIA).text(Protocol.Tag.TITLE, "t", 9)
            .text(Protocol.Tag.ARTIST, "a", 9).flag(Protocol.Tag.PLAYING, true)
            .int(Protocol.Tag.POSITION, 13_000, 4).int(Protocol.Tag.DURATION, 200_000, 4)
            .int(Protocol.Tag.SPEED, 150, 2).u8(Protocol.Tag.VOLUME, 40).build()
        assertEquals(expected.toList(), sent[0].toList())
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

    private fun alerts() = sent.filter { it[0].toInt() == Protocol.Cmd.NOTIFY }.filter { m ->
        /* ID, TIME and REVISION take 7 bytes each and CATEGORY 4, then the value of FLAGS */
        m[1 + 7 * 3 + 4 + 3].toInt() and Protocol.FLAG_SILENT == 0
    }.map { it[4].toInt() }

    @Test
    fun whatWasMissedOutOfRangeAlertsOnReturn() {
        connect()
        phone.list += n(1)
        session.notificationPosted(n(1))
        session.onDisconnected()
        phone.list += listOf(n(2), n(3), n(4))
        session.notificationPosted(n(2))
        session.notificationPosted(n(3).copy(silent = true))
        session.notificationPosted(n(4))
        phone.list.removeLast()
        session.notificationRemoved(4) // read on the phone meanwhile
        sent.clear()
        session.onEvent(hello)
        assertEquals(listOf(3, 2, 1), ids(Protocol.Cmd.NOTIFY))
        assertEquals(listOf(2), alerts())
        sent.clear()
        session.refresh()
        assertTrue("only once", alerts().isEmpty())
    }

    @Test
    fun returningInQuietTimeIsQuiet() {
        connect()
        session.onDisconnected()
        phone.list += n(1)
        session.notificationPosted(n(1))
        phone.quiet = true
        session.onEvent(hello)
        assertEquals(listOf(1), ids(Protocol.Cmd.NOTIFY))
        assertTrue(alerts().isEmpty())
    }

    @Test
    fun updateOfAnAlertOnceNotificationIsSilent() {
        connect()
        session.notificationPosted(n(1, "10%").copy(alertOnce = true))
        assertEquals(listOf(1), alerts())
        session.notificationPosted(n(1, "20%").copy(alertOnce = true))
        assertEquals(listOf(1, 1), ids(Protocol.Cmd.NOTIFY))
        assertEquals(listOf(1), alerts())
    }

    @Test
    fun unreadableNotificationsAreNotAnEmptyList() {
        phone.list += listOf(n(1), n(2))
        phone.readable = false // the phone has just started
        session.onEvent(WatchEvent.Dismiss(1, n(1).revision))
        session.onEvent(hello)
        assertFalse("would clear the watch", Protocol.Cmd.SYNC_BEGIN in commands())
        phone.readable = true
        session.refresh()
        assertEquals(listOf("dismiss 1"), phone.calls)
        assertEquals(listOf(2), ids(Protocol.Cmd.NOTIFY))
    }

    @Test
    fun dismissAfterARestartOfTheAppKeepsUnseenText() {
        phone.list += n(1, "never seen")
        session.onEvent(WatchEvent.Dismiss(1, n(1, "old").revision))
        assertTrue(phone.calls.isEmpty())
        session.onEvent(WatchEvent.Dismiss(1, n(1, "never seen").revision))
        assertEquals(listOf("dismiss 1"), phone.calls)
    }

    @Test
    fun aLateDismissOfTheOldTextKeepsTheNewOneAlive() {
        phone.list += n(1, "old")
        connect()
        phone.list[0] = n(1, "new")
        session.notificationPosted(phone.list[0])
        session.onEvent(WatchEvent.Dismiss(1, n(1, "old").revision))
        assertTrue(phone.calls.isEmpty())
        session.onEvent(WatchEvent.Reply(1, 0, 0))
        assertEquals("a reply to it still works", listOf("reply 1 0 yes"), phone.calls)
        session.notificationRemoved(1)
        assertEquals("and so does removing it", listOf(1), ids(Protocol.Cmd.REMOVE))
    }

    @Test
    fun whatWasDeletedWhileItIsSentAgainLeavesTheWatch() {
        phone.list += n(1)
        connect()
        session.refresh()
        session.onEvent(WatchEvent.Dismiss(1, n(1).revision, onPhone = false))
        assertEquals(listOf(1), ids(Protocol.Cmd.REMOVE))
    }

    @Test
    fun aSyncThatCouldNotReadIsTriedAgain() {
        phone.list += n(1)
        phone.readable = false
        connect()
        session.minuteTick()
        assertTrue(ids(Protocol.Cmd.NOTIFY).isEmpty())
        phone.readable = true
        session.minuteTick()
        session.minuteTick()
        assertEquals("once is enough", listOf(1), ids(Protocol.Cmd.NOTIFY))
    }

    @Test
    fun aSecondCallThatEndedLeavesTheWatch() {
        val silenced = CallInfo(7, "Dana", "Phone")
        connect()
        session.callChanged(silenced)
        session.onEvent(WatchEvent.Call(7, CallAction.SILENCE))
        session.callChanged(CallInfo(8, "Avi", "WhatsApp"))
        sent.clear()
        session.callEnded(8)
        session.callChanged(silenced)
        val off = MessageBuilder(Protocol.Cmd.CALL).flag(Protocol.Tag.ON, false).build()
        assertEquals(1, sent.size)
        assertTrue(sent[0].contentEquals(off))
    }

    @Test
    fun aRingingCallIsShownOnce() {
        val call = CallInfo(7, "Dana", "Phone")
        fun calls() = commands().count { it == Protocol.Cmd.CALL }
        connect()
        session.callChanged(call)
        session.callChanged(call)
        assertEquals(1, calls())
        session.onEvent(WatchEvent.Call(7, CallAction.SILENCE))
        session.callChanged(call.copy(name = "Dana Levi"))
        assertEquals("silenced, so it does not come back", 1, calls())
        reconnect()
        assertEquals(1, calls())
        session.callChanged(null)
        session.callChanged(call)
        assertEquals("the next call is a new one", 2, calls())
    }

    @Test
    fun aCallThatRingsWhileConnectingIsShown() {
        session.callChanged(CallInfo(7, "Dana", "Phone"))
        session.onEvent(hello)
        assertTrue(Protocol.Cmd.CALL in commands())
        session.callChanged(null)
        assertEquals(2, commands().count { it == Protocol.Cmd.CALL })
    }

    @Test
    fun findPhoneIsAlwaysAnswered() {
        connect()
        session.onEvent(WatchEvent.FindPhone(true)) // and it cannot ring: status stays the same
        assertEquals(listOf(Protocol.Cmd.PHONE_STATUS), commands())
    }

    @Test
    fun anAlertCutOffByTheEndOfTheRangeComesBack() {
        connect()
        phone.list += n(1)
        linkWorks = false // gone, and the phone does not know it yet
        session.notificationPosted(n(1))
        sent.clear()
        reconnect() // and it is lost again in the middle of the sync
        assertEquals(listOf(1), alerts())
        linkWorks = true
        sent.clear()
        reconnect()
        assertEquals(listOf(1), alerts())
        sent.clear()
        reconnect()
        assertTrue(alerts().isEmpty())
    }

    @Test
    fun aCallActionThatFailedBringsTheCallBack() {
        connect()
        session.callChanged(CallInfo(7, "Dana", "Phone"))
        phone.canCall = false
        session.onEvent(WatchEvent.Call(7, CallAction.DECLINE))
        assertEquals(2, commands().count { it == Protocol.Cmd.CALL })
    }

    @Test
    fun anActionThatChangedMeanwhileIsNotPressed() {
        val before = n(1).copy(actions = listOf(NotificationAction("Archive", false)))
        phone.list += before
        connect()
        session.onEvent(WatchEvent.Action(1, 0))
        assertEquals(listOf("action 1 0"), phone.calls)
        phone.list[0] = before.copy(actions = listOf(NotificationAction("Delete", false)))
        session.onEvent(WatchEvent.Action(1, 0))
        session.onEvent(WatchEvent.Reply(1, 0, 0))
        assertEquals(1, phone.calls.size)
    }

    @Test
    fun stoppingTheSearchOnTheWatchReachesTheApp() {
        connect()
        session.onEvent(Protocol.parseEvent(byteArrayOf(0xc0.toByte(), 0x85.toByte()))!!)
        assertEquals(listOf("found"), phone.calls)
    }
}
