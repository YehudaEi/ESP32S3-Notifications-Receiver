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
import java.util.UUID

/**
 * One GATT connection, from connecting to closing. Not reusable: a new attempt is
 * a new object. Everything runs on the main thread, callbacks included.
 *
 * Android drops a GATT operation that starts before the previous one ended, without
 * an error, so all of them go through [queue].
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

    private class Op(
        val critical: Boolean, val onDone: () -> Unit, val start: (BluetoothGatt) -> Boolean,
    )

    private val handler = Handler(Looper.getMainLooper())
    private val queue = ArrayDeque<Op>()
    private var running: Op? = null
    private var gatt: BluetoothGatt? = null
    private var rx: BluetoothGattCharacteristic? = null
    private var maxFrame = MIN_MTU - ATT_HEADER
    private var connected = false
    private var pairing = false
    private var closed = false
    private val timeout = Runnable {
        Log.w(TAG, "Operation timed out")
        close(signalLost = true)
    }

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

    fun close(pairingFailed: Boolean = false, signalLost: Boolean = false) {
        if (closed) return
        closed = true
        handler.removeCallbacks(timeout)
        queue.clear()
        running = null
        gatt?.disconnect()
        gatt?.close()
        gatt = null
        listener.onClosed(End(connected, pairingFailed, signalLost))
    }

    /** [onDelivered] is called once the watch has confirmed the last frame. */
    fun send(message: ByteArray, onDelivered: () -> Unit) {
        val frames = Protocol.frames(message, maxFrame)
        frames.forEachIndexed { i, frame ->
            enqueue(critical = true, if (i == frames.lastIndex) onDelivered else NOTHING) { g -> rx?.let { write(g, it, frame) } ?: false }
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
        enqueue(critical = true) { it.requestMtu(MTU) }
        enqueue(critical = true) { it.discoverServices() }
    }

    fun setIdle() {
        gatt?.requestConnectionPriority(BluetoothGatt.CONNECTION_PRIORITY_LOW_POWER)
    }

    /* ---- Queue ---- */

    private fun enqueue(
        critical: Boolean, onDone: () -> Unit = NOTHING, start: (BluetoothGatt) -> Boolean,
    ) {
        if (closed) return
        queue.addLast(Op(critical, onDone, start))
        next()
    }

    private fun next() {
        while (running == null) {
            val g = gatt ?: return
            val op = queue.removeFirstOrNull() ?: return
            running = op
            if (op.start(g)) {
                handler.postDelayed(timeout, OP_TIMEOUT_MS)
            } else {
                done(success = false)
            }
        }
    }

    private fun done(success: Boolean) {
        val op = running ?: return
        handler.removeCallbacks(timeout)
        running = null
        if (!success && op.critical) {
            Log.w(TAG, "Operation failed")
            close()
            return
        }
        if (success) op.onDone()
        next()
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

    private fun subscribe(c: BluetoothGattCharacteristic, critical: Boolean) {
        enqueue(critical) { g ->
            val ccc = c.getDescriptor(CCC)
            if (ccc == null || !g.setCharacteristicNotification(c, true)) {
                false
            } else if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                g.writeDescriptor(ccc, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE) ==
                    BluetoothStatusCodes.SUCCESS
            } else {
                @Suppress("DEPRECATION")
                run {
                    ccc.value = BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE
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
            done(success = true)
        }

        override fun onServicesDiscovered(g: BluetoothGatt, status: Int) {
            if (closed) return
            val service = g.getService(SERVICE)
            val tx = service?.getCharacteristic(TX)
            rx = service?.getCharacteristic(RX)
            if (status != BluetoothGatt.GATT_SUCCESS || rx == null || tx == null) {
                done(success = false)
                return
            }
            /* Queued before done(), so that nothing gets ahead of them. The
             * subscription is what makes the watch say hello.
             */
            g.getService(BATTERY_SERVICE)?.getCharacteristic(BATTERY_LEVEL)?.let {
                subscribe(it, critical = false)
            }
            subscribe(tx, critical = true)
            done(success = true)
        }

        override fun onDescriptorWrite(g: BluetoothGatt, d: BluetoothGattDescriptor, status: Int) {
            if (!closed) done(status == BluetoothGatt.GATT_SUCCESS)
        }

        override fun onCharacteristicWrite(
            g: BluetoothGatt, c: BluetoothGattCharacteristic, status: Int
        ) {
            if (!closed) done(status == BluetoothGatt.GATT_SUCCESS)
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
        private const val OP_TIMEOUT_MS = 15_000L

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
