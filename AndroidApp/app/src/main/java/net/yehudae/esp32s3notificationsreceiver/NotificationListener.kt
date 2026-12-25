package net.yehudae.esp32s3notificationsreceiver

import android.app.ActivityOptions
import android.app.KeyguardManager
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.RemoteInput
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.pm.ApplicationInfo
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import android.os.PowerManager
import android.service.notification.NotificationListenerService
import android.service.notification.StatusBarNotification
import android.telecom.TelecomManager
import android.util.Log

/** The only access to the phone's notifications. Android runs its callbacks on the main thread. */
class NotificationListener : NotificationListenerService() {
    private lateinit var settings: AppSettings
    private lateinit var reader: NotificationReader

    override fun onCreate() {
        super.onCreate()
        settings = AppSettings(this)
        reader = NotificationReader(this, settings, WatchController.icons)
    }

    override fun onListenerConnected() {
        /* Android starts this service after a boot too, and the connection with it */
        WatchController.onListener(this)
    }

    override fun onListenerDisconnected() {
        WatchController.onListener(null)
        requestRebind(ComponentName(this, NotificationListener::class.java))
    }

    override fun onDestroy() {
        WatchController.onListener(null)
        super.onDestroy()
    }

    override fun onNotificationPosted(sbn: StatusBarNotification, rankings: RankingMap) {
        val call = reader.readCall(sbn)
        if (call != null) {
            WatchController.onCall(call)
            return
        }
        /* The same notification turned from ringing to an ongoing call */
        WatchController.onCallEnded(reader.id(sbn))

        val n = reader.read(sbn, isSilent(sbn, rankings))
        if (n == null) {
            WatchController.onNotificationRemoved(reader.id(sbn))
        } else {
            WatchController.onNotificationPosted(n)
        }
    }

    override fun onNotificationRemoved(sbn: StatusBarNotification) {
        WatchController.onCallEnded(reader.id(sbn))
        WatchController.onNotificationRemoved(reader.id(sbn))
    }

    /** Null when Android does not answer. */
    fun current(): List<WatchNotification>? =
        active()?.mapNotNull { reader.read(it, silent = true) }

    fun currentCall(): CallInfo? = active()?.firstNotNullOfOrNull(reader::readCall)

    fun dismiss(id: Int) {
        find(id)?.let { cancelNotification(it.key) }
    }

    fun runAction(id: Int, index: Int) {
        val action = find(id)?.let { reader.actions(it.notification).getOrNull(index) } ?: return
        if (reader.replyInput(action) == null) fire(action.actionIntent)
    }

    fun reply(id: Int, index: Int, text: String) {
        val action = find(id)?.let { reader.actions(it.notification).getOrNull(index) } ?: return
        val input = reader.replyInput(action) ?: return
        val intent = Intent()
        val results = Bundle().apply { putCharSequence(input.resultKey, text) }
        RemoteInput.addResultsToIntent(action.remoteInputs, intent, results)
        fire(action.actionIntent, intent)
    }

    /** False when the app did not say how, and the phone itself has to be asked. */
    fun answerCall(id: Int, answer: Boolean): Boolean {
        val intent = find(id)?.let { reader.callIntent(it.notification, answer) } ?: return false
        return fire(intent)
    }

    /**
     * Whether this is a call of the phone itself, which is all that [TelecomManager] can
     * answer or end. For another app it would hang up a phone call in the background.
     * The screen of an incoming call is not always from the dialer app, but it is always
     * a part of the system.
     */
    fun isPhoneCall(id: Int): Boolean {
        val pkg = find(id)?.packageName ?: return false
        val telecom = getSystemService(Context.TELECOM_SERVICE) as TelecomManager
        return pkg == telecom.defaultDialerPackage || try {
            packageManager.getApplicationInfo(pkg, 0).flags and ApplicationInfo.FLAG_SYSTEM != 0
        } catch (_: PackageManager.NameNotFoundException) {
            false
        }
    }

    /** What a paired watch is meant to use to stop the ringing. */
    fun silenceRinger(on: Boolean) =
        requestListenerHints(if (on) HINT_HOST_DISABLE_CALL_EFFECTS else 0)

    private fun active(): List<StatusBarNotification>? = try {
        /* Android reports most failures as null, and not as an exception */
        activeNotifications?.toList()
    } catch (e: RuntimeException) {
        /* A SecurityException while access is being revoked, or a too large transaction */
        Log.w(TAG, "Cannot read the notifications", e)
        null
    }

    private fun find(id: Int) = active()?.find { reader.id(it) == id }

    private fun fire(intent: PendingIntent, fill: Intent? = null): Boolean = try {
        intent.send(this, 0, fill, null, null, null, openingScreens())
        true
    } catch (e: PendingIntent.CanceledException) {
        Log.w(TAG, "The app cancelled the action", e)
        false
    }

    /** Since Android 14 an action that opens a screen does nothing without this, silently. */
    private fun openingScreens(): Bundle? {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.UPSIDE_DOWN_CAKE) return null
        @Suppress("DEPRECATION") // The replacement exists only from Android 16
        val mode = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.BAKLAVA) {
            ActivityOptions.MODE_BACKGROUND_ACTIVITY_START_ALLOW_ALWAYS
        } else {
            ActivityOptions.MODE_BACKGROUND_ACTIVITY_START_ALLOWED
        }
        return ActivityOptions.makeBasic().setPendingIntentBackgroundActivityStartMode(mode).toBundle()
    }

    private fun isSilent(sbn: StatusBarNotification, rankings: RankingMap): Boolean {
        val ranking = Ranking()
        val quietOnPhone = rankings.getRanking(sbn.key, ranking) &&
            (ranking.importance <= NotificationManager.IMPORTANCE_LOW ||
                !ranking.matchesInterruptionFilter())
        return quietOnPhone || isQuiet()
    }

    fun isQuiet() =
        settings.isQuietNow() || (settings.silentWhenUnlocked && isPhoneInUse())

    private fun isPhoneInUse(): Boolean {
        val power = getSystemService(Context.POWER_SERVICE) as PowerManager
        val keyguard = getSystemService(Context.KEYGUARD_SERVICE) as KeyguardManager
        return power.isInteractive && !keyguard.isKeyguardLocked
    }

    companion object {
        private const val TAG = "NotificationListener"
    }
}
