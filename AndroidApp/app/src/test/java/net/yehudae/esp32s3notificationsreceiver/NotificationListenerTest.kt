package net.yehudae.esp32s3notificationsreceiver

import android.app.Application
import android.app.Notification
import android.app.PendingIntent
import android.app.Person
import android.app.RemoteInput
import android.content.Context
import android.content.Intent
import android.content.pm.ApplicationInfo
import android.content.pm.PackageInfo
import android.os.Process
import android.service.notification.NotificationListenerService
import android.service.notification.StatusBarNotification
import android.text.SpannableString
import android.text.style.StyleSpan
import androidx.test.core.app.ApplicationProvider
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.annotation.Implementation
import org.robolectric.annotation.Implements
import org.robolectric.shadows.ShadowNotificationListenerService

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [36])
class NotificationListenerTest {
    private val app = ApplicationProvider.getApplicationContext<Application>()
    private val settings = AppSettings(app)
    private val reader = NotificationReader(app, settings)

    @Before
    fun clean() {
        app.getSharedPreferences("watch_settings", Context.MODE_PRIVATE).edit().clear().commit()
    }

    private fun builder() = Notification.Builder(app, "channel")
        .setSmallIcon(R.drawable.ic_watch).setContentTitle("Title").setContentText("Text")

    @Suppress("DEPRECATION")
    private fun sbn(n: Notification, id: Int = 1, pkg: String = "com.chat") = StatusBarNotification(
        pkg, pkg, id, null, 10_000, 0, 0, n, Process.myUserHandle(), 5_000L
    )

    private fun read(n: Notification) = reader.read(sbn(n), silent = false)

    private fun broadcast(action: String) = PendingIntent.getBroadcast(
        app, 0, Intent(action).setPackage(app.packageName), PendingIntent.FLAG_MUTABLE
    )

    /** Android reports most of its failures this way */
    @Implements(NotificationListenerService::class)
    class NoAnswer {
        @Implementation
        fun getActiveNotifications(): Array<StatusBarNotification>? = null
    }

    @Test
    @Config(shadows = [NoAnswer::class])
    fun whatAndroidCannotReadIsNotAnEmptyList() {
        assertNull(Robolectric.setupService(NotificationListener::class.java).current())
    }

    @Test
    fun styledTextIsRead() {
        val text = SpannableString("שלום עולם").apply { setSpan(StyleSpan(1), 0, 4, 0) }
        val n = read(builder().setContentText(text).build())!!
        assertEquals("שלום עולם", n.text)
        assertEquals("Title", n.title)
        assertEquals(5, n.timeSeconds)
    }

    @Test
    fun longTextIsPreferred() {
        val style = Notification.BigTextStyle().bigText("The whole text")
        assertEquals("The whole text", read(builder().setStyle(style).build())!!.text)
    }

    @Test
    fun groupChatNamesTheSenders() {
        val me = Person.Builder().setName("Me").build()
        val dana = Person.Builder().setName("Dana").build()
        val style = Notification.MessagingStyle(me)
            .setConversationTitle("Family").setGroupConversation(true)
        (1..4).forEach { style.addMessage("m$it", it.toLong(), dana) }
        val n = read(builder().setStyle(style).setCategory(Notification.CATEGORY_MESSAGE).build())!!
        assertEquals("Family", n.title)
        assertEquals("Dana: m4\nDana: m3\nDana: m2", n.text)
        assertEquals(Category.MESSAGE, n.category)
    }

    private val dana = Person.Builder().setName("Dana").build()

    private fun chat(vararg messages: Pair<String, Person?>): Notification {
        val style = Notification.MessagingStyle(Person.Builder().setName("Me").build())
        messages.forEachIndexed { i, (text, from) -> style.addMessage(text, i.toLong(), from) }
        return builder().setStyle(style).build()
    }

    @Test
    fun theNewestMessageSurvivesTheCut() {
        val long = "א".repeat(300)
        val text = read(chat(long to dana, long to dana, "news" to dana))!!.text
        assertTrue(Protocol.utf8(text, Protocol.MAX_TEXT).toString(Charsets.UTF_8).startsWith("news"))
    }

    @Test
    fun ownReplyIsNotNews() {
        val before = read(chat("hi" to dana))!!
        val after = read(chat("hi" to dana, "my answer" to null))!!
        assertFalse(before.silent)
        assertTrue(after.silent)
        assertEquals("the watch already has it", before.revision, after.revision)
        assertEquals("hi", after.text)
        assertFalse(read(chat("hi" to dana, "my answer" to null, "ok" to dana))!!.silent)
    }

    @Test
    fun hiddenMessagesAreStillDifferent() {
        settings.hideContent = true
        val one = read(chat("ok" to dana))!!
        val two = read(chat("ok" to dana, "ok" to dana))!!
        assertEquals(one.text, two.text)
        assertNotEquals(one.revision, two.revision)
        assertEquals(one.revision, read(chat("ok" to dana))!!.revision)
    }

    @Test
    fun aDoorbellThatRingsAgainIsNews() {
        fun ring(at: Long, once: Boolean) =
            read(builder().setWhen(at).setOnlyAlertOnce(once).build())!!.revision
        assertNotEquals(ring(1, once = false), ring(2, once = false))
        assertEquals(ring(1, once = false), ring(1, once = false))
        assertEquals(ring(1, once = true), ring(2, once = true))
    }

    @Test
    fun onlyASystemAppRingsForThePhoneItself() {
        val listener = Robolectric.buildService(NotificationListener::class.java).create().get()
        val shadow = shadowOf(listener) as ShadowNotificationListenerService
        fun install(pkg: String, system: Boolean): Int {
            val info = PackageInfo().apply {
                packageName = pkg
                applicationInfo = ApplicationInfo().apply {
                    packageName = pkg
                    flags = if (system) ApplicationInfo.FLAG_SYSTEM else 0
                }
            }
            shadowOf(app.packageManager).installPackage(info)
            val n = sbn(builder().build(), pkg = pkg)
            shadow.addActiveNotification(n)
            return reader.id(n)
        }
        assertTrue(listener.isPhoneCall(install("com.vendor.incallui", system = true)))
        assertFalse(listener.isPhoneCall(install("com.voip", system = false)))
        assertFalse(listener.isPhoneCall(12345))
    }

    @Test
    fun alertOnceIsRead() {
        assertTrue(read(builder().setOnlyAlertOnce(true).build())!!.alertOnce)
        assertFalse(read(builder().build())!!.alertOnce)
    }

    @Test
    fun noiseIsSkipped() {
        assertNull(read(builder().setOngoing(true).build()))
        assertNull(read(builder().setGroup("g").setGroupSummary(true).build()))
        assertNull(read(builder().setCategory(Notification.CATEGORY_PROGRESS).build()))
        assertNull(read(builder().setContentTitle("").setContentText(" ").build()))
        assertNull(reader.read(sbn(builder().build(), pkg = app.packageName), silent = false))
    }

    @Test
    fun blockedAppIsSkippedButListed() {
        settings.setBlocked("com.chat", true)
        assertNull(read(builder().build()))
        assertTrue("com.chat" in settings.seenApps())
    }

    @Test
    fun hiddenContentDoesNotLeak() {
        settings.hideContent = true
        val n = read(builder().build())!!
        assertFalse("Title" in n.title || "Text" in n.text)
    }

    @Test
    fun onlyARingingCallIsACall() {
        val person = Person.Builder().setName("Dana").build()
        val i = broadcast("x")
        fun call(style: Notification.CallStyle) = sbn(
            builder().setContentTitle("Dana").setCategory(Notification.CATEGORY_CALL)
                .setStyle(style).setFullScreenIntent(i, true).build()
        )
        val incoming = call(Notification.CallStyle.forIncomingCall(person, i, i))
        assertEquals("Dana", reader.readCall(incoming)?.name)
        settings.hideContent = true
        assertFalse("Dana" in reader.readCall(incoming)!!.name)
        assertNotNull(reader.callIntent(incoming.notification, answer = true))
        assertNotNull(reader.callIntent(incoming.notification, answer = false))
        assertNull(reader.readCall(call(Notification.CallStyle.forOngoingCall(person, i))))
        assertNull(reader.readCall(sbn(builder().build())))
    }

    @Test
    fun replyReachesTheApp() {
        val input = RemoteInput.Builder("answer").setLabel("Reply").build()
        val n = builder()
            .addAction(Notification.Action.Builder(null, "Mark read", broadcast("read")).build())
            .addAction(
                Notification.Action.Builder(null, "Reply", broadcast("reply"))
                    .addRemoteInput(input).build()
            ).build()
        val listener = Robolectric.buildService(NotificationListener::class.java).create().get()
        val shadow = shadowOf(listener) as ShadowNotificationListenerService
        shadow.addActiveNotification(sbn(n))

        val shown = listener.current()!!.single()
        assertEquals(
            listOf(NotificationAction("Mark read", false), NotificationAction("Reply", true)),
            shown.actions
        )

        listener.reply(shown.id, 1, "כן")
        shadowOf(app.mainLooper).idle()
        val sent = shadowOf(app).broadcastIntents.last()
        assertEquals("reply", sent.action)
        assertEquals("כן", RemoteInput.getResultsFromIntent(sent).getCharSequence("answer"))

        /* A reply to an action that takes none does nothing */
        val before = shadowOf(app).broadcastIntents.size
        listener.reply(shown.id, 0, "x")
        shadowOf(app.mainLooper).idle()
        assertEquals(before, shadowOf(app).broadcastIntents.size)

        listener.runAction(shown.id, 0)
        shadowOf(app.mainLooper).idle()
        assertEquals("read", shadowOf(app).broadcastIntents.last().action)

        listener.dismiss(shown.id)
        assertTrue(listener.current()!!.isEmpty())
    }
}
