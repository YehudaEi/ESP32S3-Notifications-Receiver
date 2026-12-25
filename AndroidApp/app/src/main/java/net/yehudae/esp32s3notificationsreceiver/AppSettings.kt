package net.yehudae.esp32s3notificationsreceiver

import android.content.Context
import android.content.SharedPreferences
import androidx.core.content.edit
import java.time.LocalTime

/** Apps are identified by package name everywhere. The label is only for display. */
class AppSettings(context: Context) {
    private val prefs: SharedPreferences =
        context.getSharedPreferences("watch_settings", Context.MODE_PRIVATE)
    private val defaultReplies = context.resources.getStringArray(R.array.default_replies).toList()

    /** MAC address of the watch, null before one was chosen. */
    var watchAddress: String?
        get() = prefs.getString("watch_address", null)
        set(value) = prefs.edit { putString("watch_address", value) }

    /** The user's switch: stay connected or not. */
    var enabled: Boolean
        get() = prefs.getBoolean("enabled", true)
        set(value) = prefs.edit { putBoolean("enabled", value) }

    /** Do not alert on the watch while the phone itself is in use. */
    var silentWhenUnlocked: Boolean
        get() = prefs.getBoolean("silent_when_unlocked", false)
        set(value) = prefs.edit { putBoolean("silent_when_unlocked", value) }

    /** Send only that something arrived, not what it says. */
    var hideContent: Boolean
        get() = prefs.getBoolean("hide_content", false)
        set(value) = prefs.edit { putBoolean("hide_content", value) }

    var quietHours: Boolean
        get() = prefs.getBoolean("quiet_hours", false)
        set(value) = prefs.edit { putBoolean("quiet_hours", value) }

    var quietStart: Int
        get() = prefs.getInt("quiet_start", 22)
        set(value) = prefs.edit { putInt("quiet_start", value) }

    var quietEnd: Int
        get() = prefs.getInt("quiet_end", 7)
        set(value) = prefs.edit { putInt("quiet_end", value) }

    var replies: List<String>
        get() = prefs.getString("replies", null)?.split('\n') ?: defaultReplies
        set(value) = prefs.edit { putString("replies", value.joinToString("\n") { it.replace('\n', ' ') }) }

    /** The alarm volume to go back to, while the phone rings to be found. */
    var alarmVolume: Int?
        get() = prefs.getInt("alarm_volume", -1).takeIf { it >= 0 }
        set(value) = prefs.edit(commit = true) { putInt("alarm_volume", value ?: -1) }

    /** Notification id to revision, and nothing of what it says. */
    var removedOnWatch: Map<Int, Int>
        get() = set("removed_on_watch").associate {
            val (id, revision) = it.split(' ')
            id.toInt() to revision.toInt()
        }
        set(value) = prefs.edit {
            putStringSet("removed_on_watch", value.map { (id, revision) -> "$id $revision" }.toSet())
        }

    fun isBlocked(pkg: String) = pkg in set("blocked")
    fun setBlocked(pkg: String, value: Boolean) = setMember("blocked", pkg, value)
    fun isPriority(pkg: String) = pkg in set("priority")
    fun setPriority(pkg: String, value: Boolean) = setMember("priority", pkg, value)

    /** Apps that ever sent a notification, package to label. The list the user picks from. */
    fun seenApps(): Map<String, String> =
        set("seen").associateWith { prefs.getString("label_$it", null) ?: it }

    fun addSeenApp(pkg: String, label: String) {
        if (pkg in set("seen") && prefs.getString("label_$pkg", null) == label) return
        prefs.edit {
            putStringSet("seen", set("seen") + pkg)
            putString("label_$pkg", label)
        }
    }

    fun isQuietNow(now: LocalTime = LocalTime.now()) =
        quietHours && inQuietHours(now.hour, quietStart, quietEnd)

    /* The set that getStringSet() returns must never be modified, hence the copies */
    private fun set(key: String): Set<String> = prefs.getStringSet(key, null)?.toSet().orEmpty()

    private fun setMember(key: String, item: String, present: Boolean) =
        prefs.edit { putStringSet(key, if (present) set(key) + item else set(key) - item) }

    companion object {
        /** From [start] up to, not including, [end]. Equal hours mean the whole day. */
        fun inQuietHours(hour: Int, start: Int, end: Int): Boolean =
            if (start < end) hour in start until end else hour >= start || hour < end
    }
}
