package net.yehudae.esp32s3notificationsreceiver

import android.content.BroadcastReceiver
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.media.AudioManager
import android.media.MediaMetadata
import android.media.session.MediaController
import android.media.session.MediaSessionManager
import android.media.session.PlaybackState
import android.os.SystemClock
import android.util.Log
import androidx.core.content.ContextCompat
import kotlin.math.roundToInt

/** Follows whatever is playing. Allowed only while notification access is granted. */
class MediaMonitor(private val context: Context, private val onChanged: () -> Unit) {
    private val manager =
        context.getSystemService(Context.MEDIA_SESSION_SERVICE) as MediaSessionManager
    private val audio = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager
    private val component = ComponentName(context, NotificationListener::class.java)
    private var controllers = emptyList<MediaController>()

    private val sessionsListener =
        MediaSessionManager.OnActiveSessionsChangedListener { follow(it.orEmpty()) }

    private val callback = object : MediaController.Callback() {
        override fun onMetadataChanged(metadata: MediaMetadata?) = onChanged()
        override fun onPlaybackStateChanged(state: PlaybackState?) = onChanged()
        /* Reports the volume only when casting. The phone's own is in volumeReceiver. */
        override fun onAudioInfoChanged(info: MediaController.PlaybackInfo) = onChanged()
    }

    private val volumeReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) = onChanged()
    }
    private var receiving = false

    fun start() {
        stop()
        ContextCompat.registerReceiver(
            context, volumeReceiver, IntentFilter(VOLUME_CHANGED), ContextCompat.RECEIVER_EXPORTED
        )
        receiving = true
        try {
            manager.addOnActiveSessionsChangedListener(sessionsListener, component)
            follow(manager.getActiveSessions(component))
        } catch (e: SecurityException) {
            Log.w(TAG, "No notification access, so no media control", e)
        }
    }

    fun stop() {
        manager.removeOnActiveSessionsChangedListener(sessionsListener)
        controllers.forEach { it.unregisterCallback(callback) }
        controllers = emptyList()
        if (receiving) context.unregisterReceiver(volumeReceiver)
        receiving = false
    }

    /** The volume that [press] changes. */
    fun volumePercent(): Int? {
        val remote = active()?.playbackInfo
            ?.takeIf { it.playbackType == MediaController.PlaybackInfo.PLAYBACK_TYPE_REMOTE }
        val max = remote?.maxVolume ?: audio.getStreamMaxVolume(AudioManager.STREAM_MUSIC)
        val now = remote?.currentVolume ?: audio.getStreamVolume(AudioManager.STREAM_MUSIC)
        return if (max > 0) (now * 100f / max).roundToInt().coerceIn(0, 100) else null
    }

    fun current(): MediaInfo? {
        val c = active() ?: return null
        val metadata = c.metadata ?: return null
        val title = metadata.getText(MediaMetadata.METADATA_KEY_TITLE)
            ?: metadata.getText(MediaMetadata.METADATA_KEY_DISPLAY_TITLE)
        if (title.isNullOrBlank()) return null
        val artist = metadata.getText(MediaMetadata.METADATA_KEY_ARTIST)
            ?: metadata.getText(MediaMetadata.METADATA_KEY_DISPLAY_SUBTITLE) ?: ""
        return MediaInfo(title.toString(), artist.toString(), isPlaying(c), progress(c, metadata))
    }

    /** Null for a live stream, and for an app that does not tell. */
    private fun progress(c: MediaController, metadata: MediaMetadata): Progress? {
        val state = c.playbackState ?: return null
        val duration = metadata.getLong(MediaMetadata.METADATA_KEY_DURATION)
        if (state.position < 0 || duration !in 1..Int.MAX_VALUE) return null
        val moving = state.state == PlaybackState.STATE_PLAYING // it stands while buffering
        return Progress(
            state.position, duration,
            if (moving) (state.playbackSpeed * 100).roundToInt().coerceIn(0, 0xffff) else 0,
            state.lastPositionUpdateTime.takeIf { it > 0 } ?: SystemClock.elapsedRealtime()
        )
    }

    fun press(key: MediaKey) {
        val c = active()
        when (key) {
            MediaKey.PLAY_PAUSE -> c?.transportControls?.run { if (isPlaying(c)) pause() else play() }
            MediaKey.NEXT -> c?.transportControls?.skipToNext()
            MediaKey.PREVIOUS -> c?.transportControls?.skipToPrevious()
            MediaKey.VOLUME_UP -> volume(c, AudioManager.ADJUST_RAISE)
            MediaKey.VOLUME_DOWN -> volume(c, AudioManager.ADJUST_LOWER)
        }
    }

    private fun volume(c: MediaController?, direction: Int) {
        /* Through the session, so that it also works when casting to a speaker */
        if (c != null) {
            c.adjustVolume(direction, 0)
        } else {
            audio.adjustStreamVolume(AudioManager.STREAM_MUSIC, direction, 0)
        }
    }

    private fun follow(list: List<MediaController>) {
        controllers.forEach { it.unregisterCallback(callback) }
        controllers = list
        controllers.forEach { it.registerCallback(callback) }
        onChanged()
    }

    /* Android sorts them by last use, but a paused one may come before the one playing */
    private fun active() = controllers.firstOrNull(::isPlaying) ?: controllers.firstOrNull()

    private fun isPlaying(c: MediaController) = when (c.playbackState?.state) {
        PlaybackState.STATE_PLAYING, PlaybackState.STATE_BUFFERING -> true
        else -> false
    }

    companion object {
        private const val TAG = "MediaMonitor"

        /** Not in the SDK, but sent by every Android version, and by the system only. */
        private const val VOLUME_CHANGED = "android.media.VOLUME_CHANGED_ACTION"
    }
}
