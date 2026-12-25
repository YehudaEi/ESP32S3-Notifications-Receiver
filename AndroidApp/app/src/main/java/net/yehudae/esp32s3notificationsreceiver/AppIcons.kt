package net.yehudae.esp32s3notificationsreceiver

import android.content.Context
import android.content.pm.PackageManager
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import androidx.core.graphics.createBitmap
import androidx.core.graphics.scale
import java.util.zip.CRC32

/** The icons of the phone's apps, drawn the way the watch shows them. */
class AppIcons(private val context: Context) {
    private class Drawn(val id: Int, val updated: Long)

    private val drawn = HashMap<String, Drawn>()
    private val pixels = HashMap<Int, ByteArray>()

    /**
     * Of the picture itself, so that an icon that changed has another one. It is drawn
     * again only after an update of the app. Null: no icon.
     */
    fun id(pkg: String): Int? {
        val updated = try {
            context.packageManager.getPackageInfo(pkg, 0).lastUpdateTime
        } catch (_: PackageManager.NameNotFoundException) {
            return null
        }
        drawn[pkg]?.let { if (it.updated == updated) return it.id }
        val picture = draw(pkg)
        val id = CRC32().apply { update(picture) }.value.toInt()
        if (id == 0) return null // which means none
        drawn[pkg] = Drawn(id, updated)
        pixels[id] = picture
        return id
    }

    /** Null for an icon that was not asked about since the app started. */
    fun pixels(id: Int): ByteArray? = pixels[id]

    private fun draw(pkg: String): ByteArray {
        val icon = context.packageManager.getApplicationIcon(pkg)
        /* Large first and then halved: straight to this size, thin lines disappear */
        var bitmap = createBitmap(SIZE * 4, SIZE * 4)
        bitmap.eraseColor(Color.BLACK) // the background of the watch, which gets no opacity
        icon.setBounds(0, 0, bitmap.width, bitmap.height)
        icon.draw(Canvas(bitmap))
        while (bitmap.width > SIZE) bitmap = bitmap.scale(bitmap.width / 2, bitmap.height / 2)
        return rgb565(bitmap)
    }

    companion object {
        const val SIZE = 20

        /** Row by row, two bytes for each pixel, the low one first. */
        fun rgb565(bitmap: Bitmap): ByteArray {
            val colors = IntArray(bitmap.width * bitmap.height)
            bitmap.getPixels(colors, 0, bitmap.width, 0, 0, bitmap.width, bitmap.height)
            val out = ByteArray(colors.size * 2)
            colors.forEachIndexed { i, c ->
                val v = (Color.red(c) shr 3 shl 11) or (Color.green(c) shr 2 shl 5) or
                    (Color.blue(c) shr 3)
                out[2 * i] = v.toByte()
                out[2 * i + 1] = (v shr 8).toByte()
            }
            return out
        }
    }
}
