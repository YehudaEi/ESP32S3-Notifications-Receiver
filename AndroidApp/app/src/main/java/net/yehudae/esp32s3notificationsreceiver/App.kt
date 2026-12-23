package net.yehudae.esp32s3notificationsreceiver

import android.app.Application

class App : Application() {
    override fun onCreate() {
        super.onCreate()
        WatchController.init(this)
    }
}
