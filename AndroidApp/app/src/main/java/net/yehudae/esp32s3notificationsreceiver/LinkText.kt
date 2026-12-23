package net.yehudae.esp32s3notificationsreceiver

import androidx.annotation.StringRes

@get:StringRes
val Link.label: Int
    get() = when (this) {
        Link.NO_WATCH -> R.string.link_no_watch
        Link.OFF -> R.string.link_off
        Link.NO_PERMISSION -> R.string.link_no_permission
        Link.BLUETOOTH_OFF -> R.string.link_bluetooth_off
        Link.SEARCHING -> R.string.link_searching
        Link.PAIRING -> R.string.link_pairing
        Link.CONNECTING -> R.string.link_connecting
        Link.CONNECTED -> R.string.link_connected
        Link.PAIRING_FAILED -> R.string.link_pairing_failed
        Link.WRONG_VERSION -> R.string.link_wrong_version
    }

/** What the user can do about it, when there is something to do. */
@get:StringRes
val Link.help: Int?
    get() = when (this) {
        Link.NO_WATCH -> R.string.help_no_watch
        Link.PAIRING -> R.string.help_pairing
        Link.PAIRING_FAILED -> R.string.help_pairing_failed
        Link.WRONG_VERSION -> R.string.help_wrong_version
        else -> null
    }
