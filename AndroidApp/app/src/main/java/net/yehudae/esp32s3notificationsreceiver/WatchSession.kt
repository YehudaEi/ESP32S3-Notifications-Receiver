package net.yehudae.esp32s3notificationsreceiver

import java.util.Objects
import kotlin.math.abs

data class NotificationAction(val title: String, val isReply: Boolean)

data class WatchNotification(
    val id: Int,
    val timeSeconds: Int,
    val category: Category,
    val app: String,
    val title: String,
    val text: String,
    val actions: List<NotificationAction> = emptyList(),
    val priority: Boolean = false,
    val silent: Boolean = false,
    /** The app asked that only the first one alerts, and not its updates. */
    val alertOnce: Boolean = false,
    /** Changes with the content on the phone, also when that is hidden or cut here. */
    val revision: Int = Objects.hash(app, title, text),
    /** Of the app, for [Phone.icon]. */
    val icon: Int? = null,
)

data class CallInfo(val id: Int, val name: String, val app: String)
data class MediaInfo(
    val title: String, val artist: String, val playing: Boolean, val progress: Progress? = null
) {
    /** The watch goes on counting by itself, so the time that passes is not a change. */
    fun isWhatShows(sent: MediaInfo?, nowMs: Long): Boolean {
        if (sent == null || copy(progress = null) != sent.copy(progress = null)) return false
        val a = progress ?: return sent.progress == null
        val b = sent.progress ?: return false
        return a.durationMs == b.durationMs && a.speedPercent == b.speedPercent &&
            abs(a.positionAt(nowMs) - b.positionAt(nowMs)) < 1500
    }
}

/** [positionMs] was right at [atMs] of the clock of [Phone.elapsedMs]. Speed 0: it stands. */
data class Progress(
    val positionMs: Long, val durationMs: Long, val speedPercent: Int, val atMs: Long
) {
    fun positionAt(nowMs: Long) =
        (positionMs + (nowMs - atMs) * speedPercent / 100).coerceIn(0, durationMs)
}
data class PhoneStatus(
    val battery: Int, val charging: Boolean, val ringing: Boolean, val hebrew: Boolean,
)

/** What the watch can ask of the phone. Implemented by [WatchController]. */
interface Phone {
    /** Null while they cannot be read, which is not the same as having none. */
    fun notifications(): List<WatchNotification>?
    /** The user does not want alerts at this moment. */
    fun isQuiet(): Boolean
    fun status(): PhoneStatus
    fun media(): MediaInfo?
    /** Of whatever plays, in percent. Null when it cannot be read. */
    fun volume(): Int?
    fun cannedReplies(): List<String>
    /** The pixels of [WatchNotification.icon]. */
    fun icon(id: Int): ByteArray?
    fun epochSeconds(): Int
    /** Goes on evenly, also while the phone sleeps. */
    fun elapsedMs(): Long
    fun utcOffsetMinutes(): Int

    /** Id to revision of what was removed on the watch. Survives a restart of the app. */
    var removedOnWatch: Map<Int, Int>

    fun dismiss(id: Int)
    fun runAction(id: Int, index: Int)
    fun reply(id: Int, index: Int, text: String)
    fun mediaKey(key: MediaKey)
    /** False when the phone could not do it. */
    fun callAction(id: Int, action: CallAction): Boolean
    fun findPhone(on: Boolean)
    fun watchFound()
}

/**
 * Decides what is sent to the watch and what its events do. It knows nothing
 * about Bluetooth or Android, and is called from one thread only.
 */
class WatchSession(
    private val phone: Phone,
    /** Calls the second argument once the watch has the whole message, if it ever does. */
    private val sendTracked: (ByteArray, () -> Unit) -> Unit,
) {

    var ready = false
        private set

    private class Shown(
        val revision: Int, val actions: List<NotificationAction>, val timeSeconds: Int
    ) {
        /** False while it is still on the way. */
        var arrived = false
    }

    /** What the watch was last told, by id. Survives a disconnection on purpose. */
    private val shown = HashMap<Int, Shown>()

    /** Deleted or hidden on the watch, while the phone still lists it. */
    private val dismissed by lazy { HashMap(phone.removedOnWatch) }

    /** Deserves an alert that the watch has not received yet: out of range, or on the way. */
    private val missed = HashMap<Int, Int>()

    /** Arrived before the notifications could be read. */
    private val waiting = mutableListOf<WatchEvent.Dismiss>()
    private var syncFailed = false

    private var sentReplies = emptyList<String>()
    private var sentOffset = 0
    private var sentTime = 0
    private var sentStatus: PhoneStatus? = null
    private var sentMedia: MediaInfo? = null
    private var sentVolume: Int? = null
    private var call: CallInfo? = null
    private var sentCall: CallInfo? = null

    /** Answered, declined or silenced on the watch, and still ringing on the phone. */
    private val handledCalls = mutableSetOf<Int>()

    fun onEvent(event: WatchEvent) {
        when (event) {
            is WatchEvent.Hello -> onHello(event)
            is WatchEvent.Dismiss -> dismiss(event)
            is WatchEvent.DismissAll -> dismissAll(onPhone = true)
            is WatchEvent.HideAll -> dismissAll(onPhone = false)
            is WatchEvent.WatchFound -> phone.watchFound()
            is WatchEvent.Icon -> sendIcon(event.icon)
            is WatchEvent.FindPhone -> {
                /* Always answered: when it cannot ring, the watch has to know */
                sentStatus = null
                phone.findPhone(event.on)
                statusChanged()
            }
            is WatchEvent.Media -> phone.mediaKey(event.key)
            is WatchEvent.Action -> if (hasSameActions(event.id)) phone.runAction(event.id, event.index)
            is WatchEvent.Reply -> sentReplies.getOrNull(event.reply)?.let {
                if (hasSameActions(event.id)) phone.reply(event.id, event.index, it)
            }
            is WatchEvent.Call -> {
                /* When it did not work the call goes back to the watch, still ringing */
                if (phone.callAction(event.id, event.action)) handledCalls += event.id
                else sentCall = null
                if (ready) sendCall()
            }
        }
    }

    /** The index of an action means something only in the list that the watch was sent. */
    private fun hasSameActions(id: Int) = shown[id].let { sent ->
        sent != null && sent.actions == phone.notifications()?.find { it.id == id }?.actions
    }

    private fun sendIcon(id: Int) {
        val pixels = phone.icon(id) ?: return
        send(
            MessageBuilder(Protocol.Cmd.ICON).int(Protocol.Tag.ICON, id, 4)
                .bytes(Protocol.Tag.PIXELS, pixels).build()
        )
    }

    private fun send(message: ByteArray) = sendTracked(message) {}

    fun onDisconnected() {
        ready = false
    }

    private fun onHello(event: WatchEvent.Hello) {
        ready = event.version == Protocol.VERSION
        if (!ready) return
        sendTime()
        sentStatus = null
        sentMedia = null
        sentVolume = null
        statusChanged()
        repliesChanged()
        sync()
        mediaChanged()
        sentCall = null
        sendCall()
    }

    private fun sync() {
        /* An empty sync would delete everything on the watch */
        val list = phone.notifications()
        syncFailed = list == null
        if (list == null) return
        waiting.toList().also { waiting.clear() }.forEach(::dismiss)
        val quiet = phone.isQuiet()
        val present = list.map { it.id }.toSet()
        dismissed.keys.retainAll(present)
        saveDismissed()
        missed.keys.retainAll(present)
        shown.clear()
        send(MessageBuilder(Protocol.Cmd.SYNC_BEGIN).build())
        list.filter { dismissed[it.id] != it.revision }
            .sortedByDescending { it.timeSeconds }
            .take(Protocol.MAX_NOTIFICATIONS)
            .forEach {
                sendNotification(it.copy(silent = quiet || missed[it.id] != it.revision))
            }
        send(MessageBuilder(Protocol.Cmd.SYNC_END).build())
    }

    private fun saveDismissed() {
        if (dismissed != phone.removedOnWatch) phone.removedOnWatch = dismissed.toMap()
    }

    /** The watch has room for the newest only, and dropped the others by itself. */
    private fun dismissAll(onPhone: Boolean) =
        shown.entries.filter { it.value.arrived }
            .sortedByDescending { it.value.timeSeconds }
            .take(Protocol.MAX_NOTIFICATIONS)
            .forEach { (id, seen) ->
                dismiss(WatchEvent.Dismiss(id, seen.revision, onPhone))
            }

    private fun dismiss(event: WatchEvent.Dismiss) {
        val id = event.id
        val list = phone.notifications()
        if (list == null) {
            waiting += event
            return
        }
        val current = list.find { it.id == id }
        val held = shown[id]
        val seen = event.revision ?: held?.revision
        /* The watch may hold a newer text already, which is not what was deleted */
        if (held?.revision == seen) shown.remove(id)
        if (current == null) return
        /* It changed while the watch was away: the user deleted the old text and
         * has not read the new one, so it stays and comes back with the sync.
         */
        if (seen != null && seen != current.revision) return
        dismissed[id] = current.revision
        saveDismissed()
        shown.remove(id)
        /* A sync may have brought it back to the watch in the meantime */
        if (ready) sendRemoval(id)
        if (event.onPhone) phone.dismiss(id)
    }

    fun notificationPosted(n: WatchNotification) {
        if (dismissed[n.id] == n.revision) return
        if (dismissed.remove(n.id) != null) saveDismissed()
        val silent = n.silent || (n.alertOnce && n.id in shown)
        if (!silent || n.id in missed) missed[n.id] = n.revision
        if (ready) sendNotification(n.copy(silent = silent))
    }

    fun notificationRemoved(id: Int) {
        if (dismissed.remove(id) != null) saveDismissed()
        missed.remove(id)
        if (shown.remove(id) != null && ready) sendRemoval(id)
    }

    private fun sendRemoval(id: Int) =
        send(MessageBuilder(Protocol.Cmd.REMOVE).int(Protocol.Tag.ID, id, 4).build())

    /** Settings changed, so the list may be different now. */
    fun refresh() {
        if (ready) sync()
    }

    private fun sendNotification(n: WatchNotification) {
        val sent = Shown(n.revision, n.actions, n.timeSeconds)
        shown[n.id] = sent
        sendTracked(encode(n)) {
            sent.arrived = true
            missed.remove(n.id, n.revision)
        }
    }

    fun statusChanged() {
        if (!ready) return
        val status = phone.status()
        if (status == sentStatus) return
        sentStatus = status
        send(
            MessageBuilder(Protocol.Cmd.PHONE_STATUS)
                .u8(Protocol.Tag.BATTERY, status.battery)
                .flag(Protocol.Tag.CHARGING, status.charging)
                .flag(Protocol.Tag.ON, status.ringing)
                .u8(
                    Protocol.Tag.LANGUAGE,
                    if (status.hebrew) Protocol.LANGUAGE_HEBREW else Protocol.LANGUAGE_ENGLISH
                )
                .build()
        )
    }

    fun mediaChanged() {
        if (!ready) return
        val media = phone.media()
        val volume = phone.volume()
        val now = phone.elapsedMs()
        val sameMedia = media?.isWhatShows(sentMedia, now) ?: (sentMedia == null)
        if (sameMedia && volume == sentVolume) return
        sentMedia = media
        sentVolume = volume
        val msg = MessageBuilder(Protocol.Cmd.MEDIA)
        if (media != null) {
            msg.text(Protocol.Tag.TITLE, media.title, Protocol.MAX_NAME)
                .text(Protocol.Tag.ARTIST, media.artist, Protocol.MAX_ARTIST)
                .flag(Protocol.Tag.PLAYING, media.playing)
            media.progress?.let {
                msg.int(Protocol.Tag.POSITION, it.positionAt(now).toInt(), 4)
                    .int(Protocol.Tag.DURATION, it.durationMs.toInt(), 4)
                    .int(Protocol.Tag.SPEED, it.speedPercent, 2)
            }
        }
        volume?.let { msg.u8(Protocol.Tag.VOLUME, it) }
        send(msg.build())
    }

    /** Phone apps post the same ringing call again and again. */
    fun callChanged(now: CallInfo?) {
        call = now
        if (now == null) handledCalls.clear()
        if (ready) sendCall()
    }

    /** The next call may have the same id, and is a new one. */
    fun callEnded(id: Int) {
        handledCalls -= id
    }

    private fun sendCall() {
        /* Handled on the watch: it closed there, and must not pop up again */
        val call = call?.takeIf { it.id !in handledCalls }
        if (call == sentCall || (call == null && sentCall?.id in handledCalls)) return
        sentCall = call
        val msg = MessageBuilder(Protocol.Cmd.CALL).flag(Protocol.Tag.ON, call != null)
        if (call != null) {
            msg.int(Protocol.Tag.ID, call.id, 4)
                .text(Protocol.Tag.TITLE, call.name, Protocol.MAX_NAME)
                .text(Protocol.Tag.APP, call.app, Protocol.MAX_APP)
        }
        send(msg.build())
    }

    fun repliesChanged() {
        if (!ready) return
        sentReplies = phone.cannedReplies().filter { it.isNotBlank() }.take(Protocol.MAX_REPLIES)
        val msg = MessageBuilder(Protocol.Cmd.REPLIES)
        sentReplies.forEach { msg.text(Protocol.Tag.REPLY, it, Protocol.MAX_REPLY) }
        send(msg.build())
    }

    fun findWatch(on: Boolean) {
        if (ready) send(MessageBuilder(Protocol.Cmd.FIND_WATCH).flag(Protocol.Tag.ON, on).build())
    }

    /** Shows a notification that does not exist on the phone. */
    fun sendTest(n: WatchNotification) {
        if (ready) send(encode(n))
    }

    fun sendTime() {
        if (!ready) return
        sentTime = phone.epochSeconds()
        sentOffset = phone.utcOffsetMinutes()
        send(
            MessageBuilder(Protocol.Cmd.TIME)
                .int(Protocol.Tag.TIME, sentTime, 4)
                .int(Protocol.Tag.TZ, sentOffset, 2)
                .build()
        )
    }

    /** Called every minute: summer time starts without any broadcast, and the watch drifts. */
    fun minuteTick() {
        if (syncFailed) refresh()
        val late = phone.epochSeconds() - sentTime >= TIME_RESEND_SECONDS
        if (late || phone.utcOffsetMinutes() != sentOffset) sendTime()
    }

    companion object {
        private const val TIME_RESEND_SECONDS = 6 * 60 * 60

        fun encode(n: WatchNotification): ByteArray {
            var flags = 0
            if (n.priority) flags = flags or Protocol.FLAG_PRIORITY
            if (n.silent) flags = flags or Protocol.FLAG_SILENT
            val msg = MessageBuilder(Protocol.Cmd.NOTIFY)
                .int(Protocol.Tag.ID, n.id, 4)
                .int(Protocol.Tag.TIME, n.timeSeconds, 4)
                .int(Protocol.Tag.REVISION, n.revision, 4)
                .u8(Protocol.Tag.CATEGORY, n.category.ordinal)
                .u8(Protocol.Tag.FLAGS, flags)
                .apply { n.icon?.let { int(Protocol.Tag.ICON, it, 4) } }
                .text(Protocol.Tag.APP, n.app, Protocol.MAX_APP)
                .text(Protocol.Tag.TITLE, n.title, Protocol.MAX_TITLE)
                .text(Protocol.Tag.TEXT, n.text, Protocol.MAX_TEXT)
            n.actions.take(Protocol.MAX_ACTIONS).forEach {
                val type = if (it.isReply) Protocol.ACTION_REPLY else 0
                msg.bytes(
                    Protocol.Tag.ACTION,
                    byteArrayOf(type.toByte()) + Protocol.utf8(it.title, Protocol.MAX_ACTION)
                )
            }
            return msg.build()
        }
    }
}
