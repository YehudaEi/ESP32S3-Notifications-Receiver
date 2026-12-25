package net.yehudae.esp32s3notificationsreceiver

import android.content.Context
import android.media.RingtoneManager
import androidx.test.core.app.ApplicationProvider
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.shadows.ShadowMediaPlayer
import org.robolectric.shadows.util.DataSource

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [36])
class PhoneRingerTest {
    private val context = ApplicationProvider.getApplicationContext<Context>()
    private var changes = 0
    private val ringer = PhoneRinger(context) { changes++ }

    /** Every other sound fails to open, as one whose file is gone does */
    private fun playable(type: Int) = ShadowMediaPlayer.addMediaInfo(
        DataSource.toDataSource(context, RingtoneManager.getDefaultUri(type)),
        ShadowMediaPlayer.MediaInfo()
    )

    @Test
    fun ringsWithTheRingtoneWhenTheAlarmSoundIsGone() {
        playable(RingtoneManager.TYPE_RINGTONE)
        ringer.start()
        assertTrue(ringer.ringing)
        ringer.stop()
        assertFalse(ringer.ringing)
    }

    @Test
    fun theWatchIsToldWhenNothingCanBePlayed() {
        ringer.start()
        assertFalse(ringer.ringing)
        assertEquals(1, changes)
    }
}
