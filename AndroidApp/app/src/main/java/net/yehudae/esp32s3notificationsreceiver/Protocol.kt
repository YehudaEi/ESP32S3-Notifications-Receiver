package net.yehudae.esp32s3notificationsreceiver

import java.io.ByteArrayOutputStream

/*
 * The wire protocol. The specification is docs/protocol.md, and the watch side is
 * src/protocol/protocol.h. No Android dependency, so it runs in unit tests.
 */
object Protocol {
    const val VERSION = 2

    private const val FRAME_FIRST = 0x80
    private const val FRAME_LAST = 0x40
    private const val SEQ_MASK = 0x3f

    object Cmd {
        const val NOTIFY = 0x01
        const val REMOVE = 0x02
        const val CLEAR = 0x03
        const val TIME = 0x04
        const val SYNC_BEGIN = 0x05
        const val SYNC_END = 0x06
        const val FIND_WATCH = 0x07
        const val PHONE_STATUS = 0x08
        const val MEDIA = 0x09
        const val CALL = 0x0a
        const val REPLIES = 0x0b
        const val ICON = 0x0c
    }

    object Evt {
        const val HELLO = 0x81
        const val DISMISS = 0x82
        const val DISMISS_ALL = 0x83
        const val FIND_PHONE = 0x84
        const val WATCH_FOUND = 0x85
        const val MEDIA_KEY = 0x86
        const val ACTION = 0x87
        const val REPLY = 0x88
        const val CALL_ACTION = 0x89
        const val HIDE = 0x8a
        const val HIDE_ALL = 0x8b
        const val ICON = 0x8c
    }

    object Tag {
        const val ID = 1
        const val TIME = 2
        const val CATEGORY = 3
        const val FLAGS = 4
        const val APP = 5
        const val TITLE = 6
        const val TEXT = 7
        const val ACTION = 8
        const val TZ = 9
        const val BATTERY = 10
        const val CHARGING = 11
        const val ARTIST = 12
        const val PLAYING = 13
        const val ON = 14
        const val REPLY = 15
        const val INDEX = 16
        const val KEY = 17
        const val VERSION = 18
        const val REVISION = 19
        const val LANGUAGE = 20
        const val VOLUME = 21
        const val POSITION = 22
        const val DURATION = 23
        const val SPEED = 24
        const val ICON = 25
        const val PIXELS = 26
    }

    const val FLAG_PRIORITY = 1
    const val FLAG_SILENT = 2
    const val ACTION_REPLY = 1
    const val LANGUAGE_ENGLISH = 1
    const val LANGUAGE_HEBREW = 2

    /* What the watch has room for, in UTF-8 bytes */
    const val MAX_APP = 31
    const val MAX_TITLE = 191
    const val MAX_NAME = 63 // the title of a call or of media
    const val MAX_TEXT = 383
    const val MAX_ACTION = 23
    const val MAX_ARTIST = 47
    const val MAX_REPLY = 31
    const val MAX_ACTIONS = 3
    const val MAX_REPLIES = 6
    const val MAX_NOTIFICATIONS = 30

    /** Splits a message into writes of at most [maxFrame] bytes. */
    fun frames(message: ByteArray, maxFrame: Int): List<ByteArray> {
        require(message.isNotEmpty() && maxFrame >= 2)
        val chunks = message.toList().chunked(maxFrame - 1)
        return chunks.mapIndexed { i, chunk ->
            var header = i and SEQ_MASK
            if (i == 0) header = header or FRAME_FIRST
            if (i == chunks.lastIndex) header = header or FRAME_LAST
            byteArrayOf(header.toByte()) + chunk.toByteArray()
        }
    }

    /** Events always fit one frame. Null when this app version does not know them. */
    fun parseEvent(frame: ByteArray): WatchEvent? {
        if (frame.size < 2 || frame[0].toInt() and 0xff != FRAME_FIRST or FRAME_LAST) return null
        val fields = parseFields(frame, 2) ?: return null
        val id = fields[Tag.ID]
        val index = fields[Tag.INDEX]
        val key = fields[Tag.KEY]
        return when (frame[1].toInt() and 0xff) {
            Evt.HELLO -> WatchEvent.Hello(fields[Tag.VERSION] ?: return null, fields[Tag.BATTERY])
            Evt.DISMISS -> WatchEvent.Dismiss(id ?: return null, fields[Tag.REVISION])
            Evt.DISMISS_ALL -> WatchEvent.DismissAll
            Evt.HIDE -> WatchEvent.Dismiss(id ?: return null, fields[Tag.REVISION], onPhone = false)
            Evt.HIDE_ALL -> WatchEvent.HideAll
            Evt.WATCH_FOUND -> WatchEvent.WatchFound
            Evt.ICON -> WatchEvent.Icon(fields[Tag.ICON] ?: return null)
            Evt.FIND_PHONE -> WatchEvent.FindPhone(fields[Tag.ON] == 1)
            Evt.MEDIA_KEY -> WatchEvent.Media(MediaKey.entries.getOrNull(key ?: -1) ?: return null)
            Evt.ACTION -> WatchEvent.Action(id ?: return null, index ?: return null)
            Evt.REPLY -> WatchEvent.Reply(id ?: return null, index ?: return null, key ?: return null)
            Evt.CALL_ACTION ->
                WatchEvent.Call(id ?: return null, CallAction.entries.getOrNull(key ?: -1) ?: return null)
            else -> null
        }
    }

    private fun parseFields(data: ByteArray, start: Int): Map<Int, Int>? {
        val fields = mutableMapOf<Int, Int>()
        var pos = start
        while (pos < data.size) {
            if (pos + 3 > data.size) return null
            val tag = data[pos].toInt() and 0xff
            val len = (data[pos + 1].toInt() and 0xff) or ((data[pos + 2].toInt() and 0xff) shl 8)
            pos += 3
            if (pos + len > data.size) return null
            if (len in 1..4) {
                fields[tag] = (0 until len).fold(0) { acc, i ->
                    acc or ((data[pos + i].toInt() and 0xff) shl (8 * i))
                }
            }
            pos += len
        }
        return fields
    }

    /** Cuts to [maxBytes] of UTF-8 without splitting a character. */
    fun utf8(text: String, maxBytes: Int): ByteArray {
        val bytes = text.toByteArray(Charsets.UTF_8)
        if (bytes.size <= maxBytes) return bytes
        var end = maxBytes
        while (end > 0 && bytes[end].toInt() and 0xc0 == 0x80) end--
        return bytes.copyOf(end)
    }
}

enum class MediaKey { PLAY_PAUSE, NEXT, PREVIOUS, VOLUME_UP, VOLUME_DOWN }
enum class CallAction { ANSWER, DECLINE, SILENCE }

/** The order is the wire value. */
enum class Category { OTHER, MESSAGE, EMAIL, SOCIAL, CALENDAR, CALL, ALARM }

sealed interface WatchEvent {
    data class Hello(val version: Int, val battery: Int?) : WatchEvent
    /** [revision] is what the user saw when deleting. Without [onPhone] it only leaves the watch. */
    data class Dismiss(val id: Int, val revision: Int?, val onPhone: Boolean = true) : WatchEvent
    data object DismissAll : WatchEvent
    data object HideAll : WatchEvent
    data object WatchFound : WatchEvent
    data class FindPhone(val on: Boolean) : WatchEvent
    /** Shows a notification whose [icon] it does not have. */
    data class Icon(val icon: Int) : WatchEvent
    data class Media(val key: MediaKey) : WatchEvent
    data class Action(val id: Int, val index: Int) : WatchEvent
    data class Reply(val id: Int, val index: Int, val reply: Int) : WatchEvent
    data class Call(val id: Int, val action: CallAction) : WatchEvent
}

/** Builds one message: a command byte followed by tagged fields. */
class MessageBuilder(cmd: Int) {
    private val out = ByteArrayOutputStream().apply { write(cmd) }

    fun bytes(tag: Int, value: ByteArray) = apply {
        out.write(tag)
        out.write(value.size and 0xff)
        out.write(value.size shr 8)
        out.write(value, 0, value.size)
    }

    fun int(tag: Int, value: Int, size: Int) =
        bytes(tag, ByteArray(size) { (value shr (8 * it)).toByte() })

    fun u8(tag: Int, value: Int) = int(tag, value, 1)
    fun flag(tag: Int, value: Boolean) = u8(tag, if (value) 1 else 0)
    fun text(tag: Int, value: String, max: Int) = bytes(tag, Protocol.utf8(value, max))
    fun build(): ByteArray = out.toByteArray()
}
