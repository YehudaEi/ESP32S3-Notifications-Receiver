package net.yehudae.esp32s3notificationsreceiver

import android.content.Context
import android.media.AudioAttributes
import android.media.AudioManager
import android.media.MediaPlayer
import android.media.RingtoneManager
import android.net.Uri
import android.os.Handler
import android.os.Looper
import android.util.Log

/** Makes the phone easy to find: the alarm sound at full volume, also when it is on silent. */
class PhoneRinger(private val context: Context, private val onChanged: () -> Unit) {
    private val audio = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager
    private val handler = Handler(Looper.getMainLooper())
    private val timeout = Runnable { stop() }
    private var player: MediaPlayer? = null
    private val settings = AppSettings(context)

    val ringing get() = player != null

    init {
        restoreVolume() // the app was killed while it rang
    }

    fun start() {
        if (ringing) return
        val p = sounds().firstNotNullOfOrNull(::open)
        if (p == null) {
            Log.e(TAG, "The phone has no sound that can be played")
            onChanged()
            return
        }
        settings.alarmVolume = audio.getStreamVolume(AudioManager.STREAM_ALARM)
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
        restoreVolume()
        onChanged()
    }

    /** The alarm sound first. The setting may name a file that is gone, so there are others. */
    private fun sounds(): Sequence<Uri> = sequence {
        yield(RingtoneManager.getDefaultUri(RingtoneManager.TYPE_ALARM))
        yield(RingtoneManager.getDefaultUri(RingtoneManager.TYPE_RINGTONE))
        yield(RingtoneManager.getDefaultUri(RingtoneManager.TYPE_NOTIFICATION))
        RingtoneManager.getValidRingtoneUri(context)?.let { yield(it) }
    }

    private fun open(sound: Uri): MediaPlayer? {
        val p = MediaPlayer()
        return try {
            p.setAudioAttributes(
                AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_ALARM)
                    .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION).build()
            )
            p.setDataSource(context, sound)
            p.isLooping = true
            p.prepare()
            p
        } catch (e: Exception) { // IOException, SecurityException or IllegalArgumentException
            Log.w(TAG, "Cannot play $sound", e)
            p.release()
            null
        }
    }

    private fun restoreVolume() {
        settings.alarmVolume?.let(::setVolume)
        settings.alarmVolume = null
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
