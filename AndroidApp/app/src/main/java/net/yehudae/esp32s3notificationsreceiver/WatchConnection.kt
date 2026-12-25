package net.yehudae.esp32s3notificationsreceiver

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattDescriptor
import android.bluetooth.BluetoothProfile
import android.bluetooth.BluetoothStatusCodes
import android.content.Context
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.util.Log
import net.yehudae.esp32s3notificationsreceiver.GattQueue.Failure
import net.yehudae.esp32s3notificationsreceiver.GattQueue.Kind
import java.util.UUID

/**
 * One GATT connection, from connecting to closing. Not reusable: a new attempt is
 * a new object. Everything runs on the main thread, callbacks included.
 */
@SuppressLint("MissingPermission") // WatchController checks before it creates one
class WatchConnection(
    private val context: Context,
    private val device: BluetoothDevice,
    private val listener: Listener,
) {
    interface Listener {
        fun onConnected()
        fun onPairing()
        fun onEvent(event: WatchEvent)
        fun onWatchBattery(percent: Int)
        fun onClosed(end: End)
    }

    /**
     * How a connection ended. [connected]: it got as far as a radio link.
     * [pairingFailed]: the user has to act. [signalLost]: nothing is wrong, only far.
     */
    data class End(
        val connected: Boolean, val pairingFailed: Boolean = false, val signalLost: Boolean = false,
    )

    private val handler = Handler(Looper.getMainLooper())
    private val queue = GattQueue { failure ->
        Log.w(TAG, "Operation failed: $failure")
        close(signalLost = failure == Failure.TIMEOUT, ownFault = failure == Failure.NOT_STARTED)
    }
    private var gatt: BluetoothGatt? = null
    private var rx: BluetoothGattCharacteristic? = null
    private var maxFrame = MIN_MTU - ATT_HEADER
    private var connected = false
    private var pairing = false
    private var closed = false

    fun open() {
        /* autoConnect waits for the watch as long as it takes and costs next to no
         * battery. It only works for a device the phone already knows.
         */
        val known = device.bondState == BluetoothDevice.BOND_BONDED
        @Suppress("DEPRECATION") // The replacement exists only on the newest Android
        gatt = device.connectGatt(
            context, known, callback, BluetoothDevice.TRANSPORT_LE,
            BluetoothDevice.PHY_LE_1M_MASK, handler
        )
        if (gatt == null) handler.post { close() }
    }

    /** [ownFault]: the watch did nothing wrong, so it does not count as a refusal. */
    fun close(
        pairingFailed: Boolean = false, signalLost: Boolean = false, ownFault: Boolean = false,
    ) {
        if (closed) return
        closed = true
        queue.clear()
        gatt?.disconnect()
        gatt?.close()
        gatt = null
        listener.onClosed(End(connected && !ownFault, pairingFailed, signalLost))
    }

    /** [onDelivered] is called once the watch has confirmed the last frame. */
    fun send(message: ByteArray, onDelivered: () -> Unit) {
        val frames = Protocol.frames(message, maxFrame)
        frames.forEachIndexed { i, frame ->
            enqueue(Kind.WRITE, onDone = if (i == frames.lastIndex) onDelivered else NOTHING) { g ->
                rx?.let { write(g, it, frame) } ?: false
            }
        }
    }

    fun onBondState(state: Int) {
        if (!pairing || closed) return
        when (state) {
            BluetoothDevice.BOND_BONDED -> {
                pairing = false
                setup()
            }
            BluetoothDevice.BOND_NONE -> close(pairingFailed = true)
        }
    }

    private fun setup() {
        /* A connection interval of 7.5 to 15 ms until the first sync is over */
        gatt?.requestConnectionPriority(BluetoothGatt.CONNECTION_PRIORITY_HIGH)
        enqueue(Kind.MTU) { it.requestMtu(MTU) }
        enqueue(Kind.DISCOVER) { it.discoverServices() }
    }

    fun setIdle() {
        gatt?.requestConnectionPriority(BluetoothGatt.CONNECTION_PRIORITY_LOW_POWER)
    }

    /* ---- Queue ---- */

    private fun enqueue(
        kind: Kind, critical: Boolean = true, onDone: () -> Unit = NOTHING,
        start: (BluetoothGatt) -> Boolean,
    ) {
        if (!closed) queue.add(kind, critical, onDone) { gatt?.let(start) ?: false }
    }

    private fun write(g: BluetoothGatt, c: BluetoothGattCharacteristic, value: ByteArray): Boolean =
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            g.writeCharacteristic(c, value, BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT) ==
                BluetoothStatusCodes.SUCCESS
        } else {
            @Suppress("DEPRECATION")
            run {
                c.writeType = BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT
                c.value = value
                g.writeCharacteristic(c)
            }
        }

    private fun subscribe(c: BluetoothGattCharacteristic, value: ByteArray, critical: Boolean) {
        enqueue(Kind.SUBSCRIBE, critical) { g ->
            val ccc = c.getDescriptor(CCC)
            if (ccc == null || !g.setCharacteristicNotification(c, true)) {
                false
            } else if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                g.writeDescriptor(ccc, value) ==
                    BluetoothStatusCodes.SUCCESS
            } else {
                @Suppress("DEPRECATION")
                run {
                    ccc.value = value
                    g.writeDescriptor(ccc)
                }
            }
        }
    }

    /* ---- Callbacks ---- */

    private val callback = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(g: BluetoothGatt, status: Int, newState: Int) {
            if (closed) return
            if (newState != BluetoothProfile.STATE_CONNECTED) {
                Log.i(TAG, "Disconnected, status $status")
                close(pairingFailed = pairing, signalLost = status in SIGNAL_LOST)
                return
            }
            connected = true
            listener.onConnected()
            if (device.bondState == BluetoothDevice.BOND_BONDED) {
                setup()
            } else {
                pairing = true
                listener.onPairing()
                if (device.bondState == BluetoothDevice.BOND_NONE && !device.createBond()) close()
            }
        }

        override fun onMtuChanged(g: BluetoothGatt, mtu: Int, status: Int) {
            if (closed) return
            if (status == BluetoothGatt.GATT_SUCCESS) maxFrame = mtu - ATT_HEADER
            queue.done(Kind.MTU, success = true)
        }

        override fun onServicesDiscovered(g: BluetoothGatt, status: Int) {
            if (closed || !queue.isRunning(Kind.DISCOVER)) return
            val service = g.getService(SERVICE)
            val tx = service?.getCharacteristic(TX)
            rx = service?.getCharacteristic(RX)
            if (status != BluetoothGatt.GATT_SUCCESS || rx == null || tx == null) {
                queue.done(Kind.DISCOVER, success = false)
                return
            }
            /* Queued before done(), so that nothing gets ahead of them. The
             * subscription is what makes the watch say hello.
             */
            g.getService(BATTERY_SERVICE)?.getCharacteristic(BATTERY_LEVEL)?.let {
                subscribe(it, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE, critical = false)
            }
            /* Android confirms each one by itself, and so the watch knows what arrived */
            subscribe(tx, BluetoothGattDescriptor.ENABLE_INDICATION_VALUE, critical = true)
            queue.done(Kind.DISCOVER, success = true)
        }

        override fun onDescriptorWrite(g: BluetoothGatt, d: BluetoothGattDescriptor, status: Int) {
            if (!closed) queue.done(Kind.SUBSCRIBE, status == BluetoothGatt.GATT_SUCCESS)
        }

        override fun onCharacteristicWrite(
            g: BluetoothGatt, c: BluetoothGattCharacteristic, status: Int
        ) {
            if (!closed) queue.done(Kind.WRITE, status == BluetoothGatt.GATT_SUCCESS)
        }

        override fun onCharacteristicChanged(
            g: BluetoothGatt, c: BluetoothGattCharacteristic, value: ByteArray
        ) = onNotification(c.uuid, value)

        @Deprecated("Called instead of the one above before Android 13")
        @Suppress("DEPRECATION")
        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic) {
            if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU) {
                onNotification(c.uuid, c.value ?: return)
            }
        }
    }

    private fun onNotification(uuid: UUID, value: ByteArray) {
        if (closed) return
        when (uuid) {
            BATTERY_LEVEL -> value.firstOrNull()?.let { listener.onWatchBattery(it.toInt()) }
            TX -> {
                val event = Protocol.parseEvent(value)
                if (event == null) Log.w(TAG, "Unknown event") else listener.onEvent(event)
            }
        }
    }

    companion object {
        private const val TAG = "WatchConnection"
        private val NOTHING = {}
        private const val MTU = 247
        private const val MIN_MTU = 23
        private const val ATT_HEADER = 3

        /** Supervision timeout, LMP timeout, failed to establish, and Android's own names. */
        val SIGNAL_LOST = setOf(0x08, 0x22, 0x3e, 0x85, 0x93)

        val SERVICE: UUID = UUID.fromString("12345678-1234-1234-1234-123456789abc")
        private val RX = UUID.fromString("87654321-4321-4321-4321-cba987654321")
        private val TX = UUID.fromString("87654322-4321-4321-4321-cba987654321")
        private val CCC = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")
        private val BATTERY_SERVICE = UUID.fromString("0000180f-0000-1000-8000-00805f9b34fb")
        private val BATTERY_LEVEL = UUID.fromString("00002a19-0000-1000-8000-00805f9b34fb")
    }
}
