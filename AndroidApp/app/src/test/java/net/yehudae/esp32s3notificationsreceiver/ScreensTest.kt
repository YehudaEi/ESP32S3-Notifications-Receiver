package net.yehudae.esp32s3notificationsreceiver

import android.graphics.Bitmap
import android.graphics.Canvas
import androidx.compose.runtime.Composable
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import net.yehudae.esp32s3notificationsreceiver.ui.AppsTab
import net.yehudae.esp32s3notificationsreceiver.ui.MainScreen
import net.yehudae.esp32s3notificationsreceiver.ui.RingScreen
import net.yehudae.esp32s3notificationsreceiver.ui.SettingsTab
import net.yehudae.esp32s3notificationsreceiver.ui.theme.ESP32S3NotificationsReceiverTheme
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import java.io.File
import java.time.Duration

/** Draws every screen, into build/outputs/screens. Looking at them is up to a person. */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [36], qualifiers = "iw-ldrtl-w390dp-h800dp-xhdpi")
class ScreensTest {
    @Test
    fun watch() = draw("watch") { MainScreen(setOf(Access.CALLS, Access.BATTERY), {}, {}, {}) }

    @Test
    fun ring() = draw("ring") { RingScreen {} }

    @Test
    fun apps() {
        val settings = WatchController.settings
        settings.addSeenApp("com.whatsapp", "WhatsApp")
        settings.addSeenApp("com.google.android.gm", "Gmail")
        settings.setPriority("com.whatsapp", true)
        settings.setBlocked("com.google.android.gm", true)
        draw("apps") { AppsTab(settings) }
    }

    @Test
    fun settings() {
        WatchController.settings.quietHours = true
        draw("settings") { SettingsTab(WatchController.settings, setOf(Access.CALLS), {}) }
    }

    private fun draw(name: String, content: @Composable () -> Unit) {
        val activity = Robolectric.buildActivity(ComponentActivity::class.java).setup().get()
        activity.setContent { ESP32S3NotificationsReceiverTheme(content = content) }
        shadowOf(activity.mainLooper).idleFor(Duration.ofSeconds(1))
        val view = activity.window.decorView
        val bitmap = Bitmap.createBitmap(view.width, view.height, Bitmap.Config.ARGB_8888)
        view.draw(Canvas(bitmap))
        val pixels = IntArray(bitmap.width * bitmap.height)
        bitmap.getPixels(pixels, 0, bitmap.width, 0, 0, bitmap.width, bitmap.height)
        assertTrue("$name is empty", pixels.toSet().size > 2)
        val file = File("build/outputs/screens/$name.png").apply { parentFile?.mkdirs() }
        file.outputStream().use { bitmap.compress(Bitmap.CompressFormat.PNG, 100, it) }
    }
}
