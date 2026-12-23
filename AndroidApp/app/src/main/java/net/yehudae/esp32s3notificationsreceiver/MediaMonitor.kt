package net.yehudae.esp32s3notificationsreceiver

import android.content.ComponentName
import android.content.Context
import android.media.AudioManager
import android.media.MediaMetadata
import android.media.session.MediaController
import android.media.session.MediaSessionManager
import android.media.session.PlaybackState
import android.util.Log

/** Follows whatever is playing. Allowed only while notification access is granted. */
class MediaMonitor(private val context: Context, private val onChanged: () -> Unit) {
    private val manager =
        context.getSystemService(Context.MEDIA_SESSION_SERVICE) as MediaSessionManager
    private val component = ComponentName(context, NotificationListener::class.java)
    private var controllers = emptyList<MediaController>()

    private val sessionsListener =
        MediaSessionManager.OnActiveSessionsChangedListener { follow(it.orEmpty()) }

    private val callback = object : MediaController.Callback() {
        override fun onMetadataChanged(metadata: MediaMetadata?) = onChanged()
        override fun onPlaybackStateChanged(state: PlaybackState?) = onChanged()
    }

    fun start() {
        stop()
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
    }

    fun current(): MediaInfo? {
        val c = active() ?: return null
        val metadata = c.metadata ?: return null
        val title = metadata.getText(MediaMetadata.METADATA_KEY_TITLE)
            ?: metadata.getText(MediaMetadata.METADATA_KEY_DISPLAY_TITLE)
        if (title.isNullOrBlank()) return null
        val artist = metadata.getText(MediaMetadata.METADATA_KEY_ARTIST)
            ?: metadata.getText(MediaMetadata.METADATA_KEY_DISPLAY_SUBTITLE) ?: ""
        return MediaInfo(title.toString(), artist.toString(), isPlaying(c))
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
            (context.getSystemService(Context.AUDIO_SERVICE) as AudioManager)
                .adjustStreamVolume(AudioManager.STREAM_MUSIC, direction, 0)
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
    }
}
