package net.yehudae.esp32s3notificationsreceiver

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
import android.os.PowerManager
import androidx.annotation.StringRes
import androidx.core.app.NotificationManagerCompat
import androidx.core.content.ContextCompat

/** What the user has to allow, and what is lost without it. */
enum class Access(@param:StringRes val label: Int, @param:StringRes val help: Int) {
    BLUETOOTH(R.string.access_bluetooth, R.string.access_bluetooth_help),
    NOTIFICATIONS(R.string.access_notifications, R.string.access_notifications_help),
    CALLS(R.string.access_calls, R.string.access_calls_help),
    SHOW(R.string.access_show, R.string.access_show_help),
    BATTERY(R.string.access_battery, R.string.access_battery_help);

    /** Null for what is allowed in the system settings, or needs no asking in this version. */
    val permission: String?
        get() = when (this) {
            BLUETOOTH -> if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                Manifest.permission.BLUETOOTH_CONNECT
            } else {
                null
            }
            SHOW -> if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                Manifest.permission.POST_NOTIFICATIONS
            } else {
                null
            }
            CALLS -> Manifest.permission.ANSWER_PHONE_CALLS
            NOTIFICATIONS, BATTERY -> null
        }

    fun granted(context: Context): Boolean = when (this) {
        NOTIFICATIONS -> context.packageName in
            NotificationManagerCompat.getEnabledListenerPackages(context)
        BATTERY -> (context.getSystemService(Context.POWER_SERVICE) as PowerManager)
            .isIgnoringBatteryOptimizations(context.packageName)
        else -> permission.let {
            it == null || ContextCompat.checkSelfPermission(context, it) ==
                PackageManager.PERMISSION_GRANTED
        }
    }

    companion object {
        fun missing(context: Context) = entries.filterNot { it.granted(context) }.toSet()
    }
}
