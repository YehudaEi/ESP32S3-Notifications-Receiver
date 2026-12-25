package net.yehudae.esp32s3notificationsreceiver

import android.Manifest
import android.app.Application
import android.content.ComponentName
import android.os.PowerManager
import android.provider.Settings
import androidx.test.core.app.ApplicationProvider
import org.junit.Assert.assertEquals
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
class AccessTest {
    private val app = ApplicationProvider.getApplicationContext<Application>()

    @Test
    @Config(sdk = [36])
    fun onlyWhatIsNotAllowedIsMissing() {
        assertEquals(Access.entries.toSet(), Access.missing(app))
        shadowOf(app).grantPermissions(Manifest.permission.ANSWER_PHONE_CALLS)
        Settings.Secure.putString(app.contentResolver, "enabled_notification_listeners",
            ComponentName(app, NotificationListener::class.java).flattenToString())
        assertEquals(setOf(Access.BLUETOOTH, Access.SHOW, Access.BATTERY), Access.missing(app))
        shadowOf(app).grantPermissions(
            Manifest.permission.BLUETOOTH_CONNECT, Manifest.permission.POST_NOTIFICATIONS)
        shadowOf(app.getSystemService(PowerManager::class.java))
            .setIgnoringBatteryOptimizations(app.packageName, true)
        assertEquals(emptySet<Access>(), Access.missing(app))
    }

    @Test
    @Config(sdk = [30])
    fun anOldAndroidHasNoPermissionForBluetoothAndForShowing() {
        assertEquals(setOf(Access.NOTIFICATIONS, Access.CALLS, Access.BATTERY), Access.missing(app))
    }
}
