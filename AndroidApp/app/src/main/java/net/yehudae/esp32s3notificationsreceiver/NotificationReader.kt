package net.yehudae.esp32s3notificationsreceiver

import android.app.Notification
import android.app.PendingIntent
import android.content.Context
import android.content.pm.PackageManager
import android.os.Bundle
import android.service.notification.StatusBarNotification
import androidx.core.app.NotificationCompat
import java.util.Objects

/** Turns Android notifications into what the watch shows. */
class NotificationReader(
    private val context: Context, private val settings: AppSettings, private val icons: AppIcons,
) {

    fun id(sbn: StatusBarNotification) = sbn.key.hashCode()

    fun label(pkg: String): String = try {
        val pm = context.packageManager
        pm.getApplicationLabel(pm.getApplicationInfo(pkg, 0)).toString()
    } catch (_: PackageManager.NameNotFoundException) {
        settings.seenApps()[pkg] ?: pkg
    }

    /** Null for what has no place on the watch: background work, players, group headers. */
    fun read(sbn: StatusBarNotification, silent: Boolean): WatchNotification? {
        val n = sbn.notification
        val skip = sbn.packageName == context.packageName || sbn.isOngoing || isCall(n) ||
            n.flags and Notification.FLAG_GROUP_SUMMARY != 0 ||
            n.category in SKIPPED_CATEGORIES ||
            n.extras.containsKey(Notification.EXTRA_MEDIA_SESSION)
        if (skip) return null

        val app = label(sbn.packageName)
        settings.addSeenApp(sbn.packageName, app)
        if (settings.isBlocked(sbn.packageName)) return null

        val content = content(n)
        val (title, text) = content
        if (title.isBlank() && text.isBlank()) return null
        val hide = settings.hideContent
        return WatchNotification(
            id = id(sbn),
            timeSeconds = (sbn.postTime / 1000).toInt(),
            category = category(sbn),
            app = app,
            title = if (hide) app else title.trim(),
            text = if (hide) context.getString(R.string.hidden_content) else text.trim(),
            actions = actions(n).map {
                NotificationAction(it.title.toString(), replyInput(it) != null)
            },
            priority = settings.isPriority(sbn.packageName),
            silent = silent || content.ownLast,
            alertOnce = n.flags and Notification.FLAG_ONLY_ALERT_ONCE != 0,
            revision = Objects.hash(app, title, text, content.time),
            icon = icons.id(sbn.packageName),
        )
    }

    /** An incoming call, which is still ringing. */
    fun readCall(sbn: StatusBarNotification): CallInfo? {
        val n = sbn.notification
        if (!isCall(n)) return null
        /* CallStyle says what kind of call it is. Older apps show full screen only
         * while it is ringing.
         */
        val type = n.extras.getInt(EXTRA_CALL_TYPE, 0)
        val incoming = if (type != 0) type == CALL_TYPE_INCOMING else n.fullScreenIntent != null
        if (!incoming || settings.isBlocked(sbn.packageName)) return null
        val app = label(sbn.packageName)
        val name = if (settings.hideContent) app
        else n.extras.text(Notification.EXTRA_TITLE).ifBlank { app }
        return CallInfo(id(sbn), name.trim(), app)
    }

    /** The indexes of this list are what the watch sends back. */
    fun actions(n: Notification): List<Notification.Action> =
        n.actions.orEmpty().filter { !it.title.isNullOrBlank() && it.actionIntent != null }
            .take(Protocol.MAX_ACTIONS)

    fun replyInput(action: Notification.Action) =
        action.remoteInputs?.firstOrNull { it.allowFreeFormInput }

    fun callIntent(n: Notification, answer: Boolean): PendingIntent? {
        val key = if (answer) EXTRA_ANSWER_INTENT else EXTRA_DECLINE_INTENT
        @Suppress("DEPRECATION") // The typed variant is broken before Android 14
        return n.extras.getParcelable(key)
    }

    private fun isCall(n: Notification) = n.category == Notification.CATEGORY_CALL

    /** [ownLast]: the last one in the chat is the user's own. [time]: of the last message. */
    private data class Content(
        val title: String, val text: String, val ownLast: Boolean = false, val time: Long = 0,
    )

    private fun content(n: Notification): Content {
        val extras = n.extras
        val title = extras.text(Notification.EXTRA_TITLE)

        val chat = NotificationCompat.MessagingStyle.extractMessagingStyleFromNotification(n)
        val all = chat?.messages.orEmpty()
        /* No person means the user. Their own reply is not news to them. */
        val others = all.filter { m ->
            m.person.let { it != null && (it.key ?: it.name) != chat?.user?.run { key ?: name } }
        }
        /* The newest first: it is what the alert is about, and only the end is cut */
        val messages = others.ifEmpty { all }.takeLast(CHAT_MESSAGES).reversed()
        if (chat != null && messages.isNotEmpty()) {
            val text = messages.joinToString("\n") { m ->
                val name = m.person?.name
                if (chat.isGroupConversation && !name.isNullOrBlank()) "$name: ${m.text ?: ""}"
                else (m.text ?: "").toString()
            }
            return Content(
                chat.conversationTitle?.toString() ?: title, text,
                ownLast = others.lastOrNull() !== all.last(), time = messages.first().timestamp
            )
        }

        val lines = extras.getCharSequenceArray(Notification.EXTRA_TEXT_LINES)
        val text = extras.text(Notification.EXTRA_BIG_TEXT)
            .ifBlank { lines.orEmpty().joinToString("\n") }
            .ifBlank { extras.text(Notification.EXTRA_TEXT) }
        /* Posted again to alert again, like a doorbell: the phone rings, so the watch too */
        val again = n.flags and Notification.FLAG_ONLY_ALERT_ONCE == 0
        return Content(title, text, time = if (again) n.`when` else 0)
    }

    private fun category(sbn: StatusBarNotification): Category =
        when (sbn.notification.category) {
            Notification.CATEGORY_MESSAGE -> Category.MESSAGE
            Notification.CATEGORY_EMAIL -> Category.EMAIL
            Notification.CATEGORY_SOCIAL -> Category.SOCIAL
            Notification.CATEGORY_EVENT, Notification.CATEGORY_REMINDER -> Category.CALENDAR
            Notification.CATEGORY_MISSED_CALL -> Category.CALL
            Notification.CATEGORY_ALARM -> Category.ALARM
            else -> Category.OTHER
        }

    companion object {
        private const val CHAT_MESSAGES = 3

        private val SKIPPED_CATEGORIES = setOf(
            Notification.CATEGORY_TRANSPORT, Notification.CATEGORY_SERVICE,
            Notification.CATEGORY_PROGRESS,
        )

        /* Public only from Android 12, while the support library writes them on older ones too */
        private const val EXTRA_CALL_TYPE = "android.callType"
        private const val EXTRA_ANSWER_INTENT = "android.answerIntent"
        private const val EXTRA_DECLINE_INTENT = "android.declineIntent"
        private const val CALL_TYPE_INCOMING = 1

        /** Apps put styled text here, for which getString() returns null. */
        private fun Bundle.text(key: String) = getCharSequence(key)?.toString().orEmpty()
    }
}
