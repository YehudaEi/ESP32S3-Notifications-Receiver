package net.yehudae.esp32s3notificationsreceiver

import android.content.Context
import android.media.AudioAttributes
import android.media.AudioManager
import android.media.MediaPlayer
import android.media.RingtoneManager
import android.os.Handler
import android.os.Looper
import android.util.Log
import java.io.IOException

/** Makes the phone easy to find: the alarm sound at full volume, also when it is on silent. */
class PhoneRinger(private val context: Context, private val onChanged: () -> Unit) {
    private val audio = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager
    private val handler = Handler(Looper.getMainLooper())
    private val timeout = Runnable { stop() }
    private var player: MediaPlayer? = null
    private var savedVolume = 0

    val ringing get() = player != null

    fun start() {
        if (ringing) return
        val sound = RingtoneManager.getActualDefaultRingtoneUri(context, RingtoneManager.TYPE_ALARM)
            ?: RingtoneManager.getActualDefaultRingtoneUri(context, RingtoneManager.TYPE_RINGTONE)
        val p = MediaPlayer()
        try {
            p.setAudioAttributes(
                AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_ALARM)
                    .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION).build()
            )
            if (sound == null) throw IOException("The phone has no alarm sound")
            p.setDataSource(context, sound)
            p.isLooping = true
            p.prepare()
        } catch (e: Exception) { // IOException, SecurityException or IllegalArgumentException
            Log.e(TAG, "Cannot ring", e)
            p.release()
            onChanged()
            return
        }
        savedVolume = audio.getStreamVolume(AudioManager.STREAM_ALARM)
        setVolume(audio.getStreamMaxVolume(AudioManager.STREAM_ALARM))
        p.start()
        player = p
        handler.postDelayed(timeout, MAX_TIME_MS)
        onChanged()
    }

    fun stop() {
        val p = player ?: return
        player = null
        handler.removeCallbacks(timeout)
        p.stop()
        p.release()
        setVolume(savedVolume)
        onChanged()
    }

    private fun setVolume(level: Int) = try {
        audio.setStreamVolume(AudioManager.STREAM_ALARM, level, 0)
    } catch (e: SecurityException) {
        Log.w(TAG, "Do not disturb does not let the volume change", e)
    }

    companion object {
        private const val TAG = "PhoneRinger"
        private const val MAX_TIME_MS = 60_000L
    }
}
