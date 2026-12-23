package net.yehudae.esp32s3notificationsreceiver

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
) {
    /** What the user reads. The same content twice is the same notification. */
    val content get() = Triple(app, title, text)
}

data class CallInfo(val id: Int, val name: String, val app: String)
data class MediaInfo(val title: String, val artist: String, val playing: Boolean)
data class PhoneStatus(val battery: Int, val charging: Boolean, val ringing: Boolean)

/** What the watch can ask of the phone. Implemented by [WatchController]. */
interface Phone {
    fun notifications(): List<WatchNotification>
    fun status(): PhoneStatus
    fun media(): MediaInfo?
    fun call(): CallInfo?
    fun cannedReplies(): List<String>
    fun epochSeconds(): Int
    fun utcOffsetMinutes(): Int

    fun dismiss(id: Int)
    fun runAction(id: Int, index: Int)
    fun reply(id: Int, index: Int, text: String)
    fun mediaKey(key: MediaKey)
    fun callAction(id: Int, action: CallAction)
    fun findPhone(on: Boolean)
}

/**
 * Decides what is sent to the watch and what its events do. It knows nothing
 * about Bluetooth or Android, and is called from one thread only.
 */
class WatchSession(private val phone: Phone, private val send: (ByteArray) -> Unit) {

    var ready = false
        private set

    /** What the watch was last told, by id. Survives a disconnection on purpose. */
    private val shown = HashMap<Int, Triple<String, String, String>>()

    /** Deleted on the watch, while the phone may still list it. */
    private val dismissed = HashMap<Int, Triple<String, String, String>>()

    private var sentReplies = emptyList<String>()
    private var sentOffset = 0
    private var sentTime = 0
    private var sentStatus: PhoneStatus? = null
    private var sentMedia: MediaInfo? = null

    fun onEvent(event: WatchEvent) {
        when (event) {
            is WatchEvent.Hello -> onHello(event)
            is WatchEvent.Dismiss -> dismiss(event.id)
            is WatchEvent.DismissAll -> shown.keys.toList().forEach(::dismiss)
            is WatchEvent.FindPhone -> phone.findPhone(event.on)
            is WatchEvent.SyncRequest -> if (ready) sync()
            is WatchEvent.Media -> phone.mediaKey(event.key)
            is WatchEvent.Action -> phone.runAction(event.id, event.index)
            is WatchEvent.Reply ->
                sentReplies.getOrNull(event.reply)?.let { phone.reply(event.id, event.index, it) }
            is WatchEvent.Call -> phone.callAction(event.id, event.action)
        }
    }

    fun onDisconnected() {
        ready = false
    }

    private fun onHello(event: WatchEvent.Hello) {
        ready = event.version == Protocol.VERSION
        if (!ready) return
        sendTime()
        sentStatus = null
        sentMedia = null
        statusChanged()
        repliesChanged()
        sync()
        mediaChanged()
        phone.call()?.let { callChanged(it) }
    }

    private fun sync() {
        val list = phone.notifications()
        val present = list.map { it.id }.toSet()
        dismissed.keys.retainAll(present)
        shown.clear()
        send(MessageBuilder(Protocol.Cmd.SYNC_BEGIN).build())
        list.filter { dismissed[it.id] != it.content }
            .sortedByDescending { it.timeSeconds }
            .take(Protocol.MAX_NOTIFICATIONS)
            .forEach { sendNotification(it.copy(silent = true)) }
        send(MessageBuilder(Protocol.Cmd.SYNC_END).build())
    }

    private fun dismiss(id: Int) {
        val current = phone.notifications().find { it.id == id }
        val seen = shown.remove(id)
        if (current == null) return
        /* It changed while the watch was away: the user deleted the old text and
         * has not read the new one, so it stays and comes back with the sync.
         */
        if (seen != null && seen != current.content) return
        dismissed[id] = current.content
        phone.dismiss(id)
    }

    fun notificationPosted(n: WatchNotification) {
        if (dismissed[n.id] == n.content) return
        dismissed.remove(n.id)
        if (ready) sendNotification(n)
    }

    fun notificationRemoved(id: Int) {
        dismissed.remove(id)
        if (shown.remove(id) != null && ready) {
            send(MessageBuilder(Protocol.Cmd.REMOVE).int(Protocol.Tag.ID, id, 4).build())
        }
    }

    /** Settings changed, so the list may be different now. */
    fun refresh() {
        if (ready) sync()
    }

    private fun sendNotification(n: WatchNotification) {
        shown[n.id] = n.content
        send(encode(n))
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
                .build()
        )
    }

    fun mediaChanged() {
        if (!ready) return
        val media = phone.media()
        if (media == sentMedia) return
        sentMedia = media
        val msg = MessageBuilder(Protocol.Cmd.MEDIA)
        if (media != null) {
            msg.text(Protocol.Tag.TITLE, media.title, Protocol.MAX_TITLE)
                .text(Protocol.Tag.ARTIST, media.artist, Protocol.MAX_ARTIST)
                .flag(Protocol.Tag.PLAYING, media.playing)
        }
        send(msg.build())
    }

    fun callChanged(call: CallInfo?) {
        if (!ready) return
        val msg = MessageBuilder(Protocol.Cmd.CALL).flag(Protocol.Tag.ON, call != null)
        if (call != null) {
            msg.int(Protocol.Tag.ID, call.id, 4)
                .text(Protocol.Tag.TITLE, call.name, Protocol.MAX_TITLE)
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
                .u8(Protocol.Tag.CATEGORY, n.category.ordinal)
                .u8(Protocol.Tag.FLAGS, flags)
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
