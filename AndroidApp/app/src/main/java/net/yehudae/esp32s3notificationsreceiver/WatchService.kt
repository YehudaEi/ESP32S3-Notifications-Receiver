package net.yehudae.esp32s3notificationsreceiver

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder
import android.util.Log
import androidx.core.app.NotificationCompat
import androidx.core.app.ServiceCompat
import androidx.core.content.ContextCompat
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.launch

/** Tells Android that the connection matters, so the process is not killed. No logic here. */
class WatchService : Service() {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)

    override fun onCreate() {
        super.onCreate()
        val channel = NotificationChannel(
            CHANNEL, getString(R.string.channel_connection), NotificationManager.IMPORTANCE_LOW
        ).apply { setShowBadge(false) }
        val manager = getSystemService(NOTIFICATION_SERVICE) as NotificationManager
        manager.createNotificationChannel(channel)
        scope.launch {
            WatchController.state
                .map { it.copy(watchBattery = it.watchBattery?.let { b -> b / 5 * 5 }) }
                .distinctUntilChanged()
                .collect { manager.notify(ID, build(it)) }
        }
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        val type = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE
        } else {
            0
        }
        try {
            ServiceCompat.startForeground(this, ID, build(WatchController.state.value), type)
        } catch (e: RuntimeException) {
            /* Not allowed from the background, or the Bluetooth permission was taken away */
            Log.w(TAG, "Cannot run in the foreground", e)
            stopSelf()
            return START_NOT_STICKY
        }
        if (intent?.action == ACTION_STOP_RINGING) WatchController.stopRinging()
        return START_STICKY
    }

    override fun onDestroy() {
        scope.cancel()
        super.onDestroy()
    }

    override fun onBind(intent: Intent?): IBinder? = null

    private fun build(state: UiState): Notification {
        val open = PendingIntent.getActivity(
            this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE
        )
        val builder = NotificationCompat.Builder(this, CHANNEL)
            .setSmallIcon(R.drawable.ic_watch)
            .setContentTitle(getString(state.link.label))
            .setContentIntent(open)
            .setOngoing(true)
            .setSilent(true)
            .setForegroundServiceBehavior(NotificationCompat.FOREGROUND_SERVICE_IMMEDIATE)
        state.watchBattery?.let {
            builder.setContentText(getString(R.string.watch_battery, it))
        }
        if (state.ringing) {
            val stop = PendingIntent.getService(
                this, 1,
                Intent(this, WatchService::class.java).setAction(ACTION_STOP_RINGING),
                PendingIntent.FLAG_IMMUTABLE
            )
            builder.setContentTitle(getString(R.string.ringing))
                .addAction(0, getString(R.string.stop_ringing), stop)
        }
        return builder.build()
    }

    companion object {
        private const val TAG = "WatchService"
        private const val CHANNEL = "connection"
        private const val ID = 1
        private const val ACTION_STOP_RINGING = "stop_ringing"

        fun start(context: Context) {
            try {
                ContextCompat.startForegroundService(
                    context, Intent(context, WatchService::class.java)
                )
            } catch (e: IllegalStateException) {
                /* Not allowed from the background. The notification listener keeps the
                 * process alive meanwhile, and opening the app starts it again.
                 */
                Log.w(TAG, "Not started", e)
            }
        }

        fun stop(context: Context) {
            context.stopService(Intent(context, WatchService::class.java))
        }
    }
}
