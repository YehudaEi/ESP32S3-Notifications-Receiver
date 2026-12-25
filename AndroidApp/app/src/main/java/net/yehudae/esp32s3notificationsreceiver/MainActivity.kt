package net.yehudae.esp32s3notificationsreceiver

import android.app.Activity
import android.bluetooth.le.ScanFilter
import android.bluetooth.le.ScanResult
import android.companion.AssociationInfo
import android.companion.AssociationRequest
import android.companion.BluetoothLeDeviceFilter
import android.companion.CompanionDeviceManager
import android.content.ActivityNotFoundException
import android.content.ComponentName
import android.content.Intent
import android.content.IntentSender
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.ParcelUuid
import android.provider.Settings
import android.util.Log
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.IntentSenderRequest
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import net.yehudae.esp32s3notificationsreceiver.ui.MainScreen
import net.yehudae.esp32s3notificationsreceiver.ui.theme.ESP32S3NotificationsReceiverTheme
import java.util.Locale

class MainActivity : ComponentActivity() {
    private var missing by mutableStateOf(emptySet<Access>())
    private var asked: String? = null

    private val permissions =
        registerForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
            missing = Access.missing(this)
            WatchController.connect()
            /* After two refusals Android does not ask any more, and only the settings are left */
            if (!granted && asked?.let(::shouldShowRequestPermissionRationale) == false) {
                open(Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                    Uri.fromParts("package", packageName, null)))
            }
        }

    private val chooser =
        registerForActivityResult(ActivityResultContracts.StartIntentSenderForResult()) { result ->
            if (result.resultCode == Activity.RESULT_OK) {
                val address = result.data?.let(::chosenAddress)
                if (address == null) showError(null) else WatchController.setWatch(address)
            }
        }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        setContent {
            ESP32S3NotificationsReceiverTheme {
                MainScreen(
                    missing = missing,
                    onGrant = ::grant,
                    onChooseWatch = ::chooseWatch,
                    onOpenBluetooth = { open(Intent(Settings.ACTION_BLUETOOTH_SETTINGS)) },
                )
            }
        }
    }

    override fun onResume() {
        super.onResume()
        /* A permission may have been granted, and the service may start from here */
        missing = Access.missing(this)
        WatchController.connect()
    }

    private fun grant(access: Access) {
        asked = access.permission
        when (access) {
            Access.NOTIFICATIONS -> openNotificationAccess()
            Access.BATTERY -> open(Intent(Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS))
            else -> access.permission?.let(permissions::launch)
        }
    }

    private fun openNotificationAccess() {
        val component = ComponentName(this, NotificationListener::class.java).flattenToString()
        val opened = Build.VERSION.SDK_INT >= Build.VERSION_CODES.R && open(
            Intent(Settings.ACTION_NOTIFICATION_LISTENER_DETAIL_SETTINGS)
                .putExtra(Settings.EXTRA_NOTIFICATION_LISTENER_COMPONENT_NAME, component)
        )
        if (!opened) open(Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS))
    }

    private fun open(intent: Intent): Boolean = try {
        startActivity(intent)
        true
    } catch (_: ActivityNotFoundException) {
        false
    }

    /**
     * Android's own dialog does the scanning, so the app needs neither the scan nor
     * the location permission. A companion app may also run in the background.
     */
    private fun chooseWatch() {
        val manager = getSystemService(COMPANION_DEVICE_SERVICE) as? CompanionDeviceManager
        if (manager == null) {
            showError(null)
            return
        }
        val filter = BluetoothLeDeviceFilter.Builder()
            .setScanFilter(
                ScanFilter.Builder().setServiceUuid(ParcelUuid(WatchConnection.SERVICE)).build()
            )
            .build()
        val callback = object : CompanionDeviceManager.Callback() {
            @Deprecated("Newer versions of Android call it too")
            override fun onDeviceFound(intentSender: IntentSender) {
                chooser.launch(IntentSenderRequest.Builder(intentSender).build())
            }

            override fun onFailure(error: CharSequence?) = showError(error)
        }
        manager.associate(
            AssociationRequest.Builder().addDeviceFilter(filter).build(), callback, null
        )
    }

    @Suppress("DEPRECATION")
    private fun chosenAddress(data: Intent): String? {
        val address = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            data.getParcelableExtra<AssociationInfo>(CompanionDeviceManager.EXTRA_ASSOCIATION)
                ?.deviceMacAddress?.toString()
        } else {
            data.getParcelableExtra<ScanResult>(CompanionDeviceManager.EXTRA_DEVICE)
                ?.device?.address
        }
        return address?.uppercase(Locale.ROOT) // the form BluetoothAdapter insists on
    }

    private fun showError(error: CharSequence?) {
        Log.w("MainActivity", "Choosing a watch failed: $error")
        Toast.makeText(this, R.string.choose_failed, Toast.LENGTH_LONG).show()
    }
}
