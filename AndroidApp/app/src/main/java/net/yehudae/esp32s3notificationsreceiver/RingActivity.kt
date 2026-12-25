package net.yehudae.esp32s3notificationsreceiver

import android.content.Context
import android.content.Intent
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.lifecycle.lifecycleScope
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import net.yehudae.esp32s3notificationsreceiver.ui.RingScreen
import net.yehudae.esp32s3notificationsreceiver.ui.theme.ESP32S3NotificationsReceiverTheme

/** Over the lock screen while the watch looks for the phone, and gone when it stops. */
class RingActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        setContent {
            ESP32S3NotificationsReceiverTheme { RingScreen(WatchController::stopRinging) }
        }
        lifecycleScope.launch {
            WatchController.state.first { !it.ringing }
            finish()
        }
    }

    companion object {
        /** Android allows it from the background to an app that has a companion device. */
        fun open(context: Context) = context.startActivity(
            Intent(context, RingActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        )
    }
}
