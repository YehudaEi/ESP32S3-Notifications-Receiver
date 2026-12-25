package net.yehudae.esp32s3notificationsreceiver

import android.Manifest
import android.annotation.SuppressLint
import android.app.Application
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothManager
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageManager
import android.os.BatteryManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.telecom.TelecomManager
import android.util.Log
import androidx.core.content.ContextCompat
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.update
import java.util.Locale
import java.util.TimeZone

enum class Link {
    NO_WATCH, OFF, NO_PERMISSION, BLUETOOTH_OFF,
    SEARCHING, PAIRING, CONNECTING, CONNECTED,
    /** Stopped until the user does something about it. */
    PAIRING_FAILED, WRONG_VERSION,
}

data class UiState(
    val link: Link = Link.NO_WATCH,
    val watchBattery: Int? = null,
    val listening: Boolean = false,
    val ringing: Boolean = false,
    val findingWatch: Boolean = false,
)

/**
 * Keeps the watch connected and joins it to the phone. One per process and main
 * thread only. [WatchService] exists just to keep the process alive.
 */
@SuppressLint("StaticFieldLeak") // Holds the application context
object WatchController : Phone, WatchConnection.Listener {
    private const val TAG = "WatchController"
    /** The app side of the watch's own limit. */
    private const val SETUP_TIMEOUT_MS = 60_000L
    private const val IDLE_AFTER_MS = 10_000L

    private val _state = MutableStateFlow(UiState())
    val state: StateFlow<UiState> = _state

    lateinit var settings: AppSettings
        private set
    lateinit var icons: AppIcons
        private set
    private lateinit var app: Application
    private lateinit var media: MediaMonitor
    private lateinit var ringer: PhoneRinger
    private val handler = Handler(Looper.getMainLooper())
    private val session = WatchSession(this) { message, onDelivered ->
        connection?.send(message, onDelivered)
    }
    private val calls = RingingCalls(
        silenceRinger = { listener?.silenceRinger(it) },
        onChanged = { session.callChanged(it) },
    )
    private var connection: WatchConnection? = null
    private var listener: NotificationListener? = null
    private val policy = RetryPolicy()
    private var stopped: Link? = null
    private val retry = Runnable { connect() }
    private val setupTimeout = Runnable { connection?.close() }
    private val idle = Runnable { connection?.setIdle() }

    fun init(application: Application) {
        app = application
        settings = AppSettings(app)
        icons = AppIcons(app)
        ringer = PhoneRinger(app) {
            _state.update { it.copy(ringing = ringer.ringing) }
            session.statusChanged()
        }
        media = MediaMonitor(app) { session.mediaChanged() }
        /* All of these are sent by the system only */
        val filter = IntentFilter().apply {
            addAction(BluetoothAdapter.ACTION_STATE_CHANGED)
            addAction(BluetoothDevice.ACTION_BOND_STATE_CHANGED)
            addAction(Intent.ACTION_BATTERY_CHANGED)
            addAction(Intent.ACTION_LOCALE_CHANGED)
            addAction(Intent.ACTION_TIME_CHANGED)
            addAction(Intent.ACTION_TIMEZONE_CHANGED)
            addAction(Intent.ACTION_TIME_TICK)
        }
        ContextCompat.registerReceiver(app, receiver, filter, ContextCompat.RECEIVER_EXPORTED)
        connect()
    }

    /* ---- Connection ---- */

    private fun adapter(): BluetoothAdapter? =
        (app.getSystemService(Context.BLUETOOTH_SERVICE) as BluetoothManager).adapter

    /** Does nothing when already connected or when there is nothing to connect to. */
    fun connect() {
        handler.removeCallbacks(retry)
        if (connection != null) return
        val address = settings.watchAddress
        val adapter = adapter()
        val blocked = when {
            address == null -> Link.NO_WATCH
            !settings.enabled -> Link.OFF
            !Access.BLUETOOTH.granted(app) -> Link.NO_PERMISSION
            adapter == null || !adapter.isEnabled -> Link.BLUETOOTH_OFF
            else -> stopped
        }
        if (blocked != null || address == null || adapter == null) {
            setLink(blocked ?: Link.NO_WATCH)
            return
        }
        setLink(Link.SEARCHING)
        WatchService.start(app)
        connection = WatchConnection(app, adapter.getRemoteDevice(address), this).also { it.open() }
    }

    /** The user asked, so whatever stopped it before gets another chance. */
    fun retryNow() {
        stopped = null
        policy.reset()
        connect()
    }

    fun setEnabled(on: Boolean) {
        settings.enabled = on
        if (on) retryNow() else drop(Link.OFF)
    }

    fun setWatch(address: String?) {
        settings.watchAddress = address
        drop(Link.NO_WATCH)
        if (address != null) {
            settings.enabled = true
            retryNow()
        }
    }

    private fun drop(link: Link) {
        connection?.close()
        handler.removeCallbacks(retry)
        setLink(link)
        WatchService.stop(app)
    }

    private fun setLink(link: Link) = _state.update {
        it.copy(link = link, watchBattery = it.watchBattery.takeIf { link == Link.CONNECTED },
            findingWatch = it.findingWatch && link == Link.CONNECTED)
    }

    override fun onPairing() = setLink(Link.PAIRING)

    override fun onEvent(event: WatchEvent) {
        if (event is WatchEvent.Hello) {
            handler.removeCallbacks(setupTimeout)
            policy.reset()
            if (event.version != Protocol.VERSION) {
                Log.w(TAG, "The watch speaks protocol ${event.version}")
                stopped = Link.WRONG_VERSION
                connection?.close()
                return
            }
            setLink(Link.CONNECTED)
            event.battery?.let(::onWatchBattery)
            handler.postDelayed(idle, IDLE_AFTER_MS)
        }
        session.onEvent(event)
    }

    override fun onWatchBattery(percent: Int) = _state.update { it.copy(watchBattery = percent) }

    override fun onClosed(end: WatchConnection.End) {
        val wasReady = session.ready
        connection = null
        session.onDisconnected()
        handler.removeCallbacks(idle)
        handler.removeCallbacks(setupTimeout)
        val delay = policy.onClosed(end, wasReady)
        if (stopped == null && delay == null) stopped = Link.PAIRING_FAILED
        if (stopped != null || delay == null) {
            connect() // only shows why
            return
        }
        setLink(Link.SEARCHING)
        handler.postDelayed(retry, delay)
    }

    private val receiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            when (intent.action) {
                BluetoothAdapter.ACTION_STATE_CHANGED -> {
                    if (adapter()?.isEnabled != true) connection?.close()
                    connect()
                }
                BluetoothDevice.ACTION_BOND_STATE_CHANGED -> onBond(intent)
                Intent.ACTION_BATTERY_CHANGED, Intent.ACTION_LOCALE_CHANGED -> session.statusChanged()
                Intent.ACTION_TIME_CHANGED, Intent.ACTION_TIMEZONE_CHANGED -> session.sendTime()
                Intent.ACTION_TIME_TICK -> {
                    session.minuteTick()
                    connect() // the retry timer stands still while the phone sleeps
                }
            }
        }
    }

    private fun onBond(intent: Intent) {
        @Suppress("DEPRECATION") // The typed variant is broken before Android 14
        val device = intent.getParcelableExtra<BluetoothDevice>(BluetoothDevice.EXTRA_DEVICE)
        if (device?.address != settings.watchAddress) return
        val bond = intent.getIntExtra(BluetoothDevice.EXTRA_BOND_STATE, BluetoothDevice.BOND_NONE)
        if (bond == BluetoothDevice.BOND_BONDED) setLink(Link.CONNECTING)
        connection?.onBondState(bond)
    }

    /* ---- From the notification listener ---- */

    fun onListener(l: NotificationListener?) {
        listener = l
        _state.update { it.copy(listening = l != null) }
        if (l != null) {
            media.start()
            session.refresh()
            l.currentCall()?.let(::onCall) // ringing since before the access was given
            connect()
        } else {
            media.stop()
            calls.clear()
        }
    }

    fun onCall(call: CallInfo) = calls.onRinging(call)
    fun onCallEnded(id: Int) {
        session.callEnded(id)
        calls.onEnded(id)
    }
    fun onNotificationPosted(n: WatchNotification) = session.notificationPosted(n)
    fun onNotificationRemoved(id: Int) = session.notificationRemoved(id)

    /* ---- From the app's screen ---- */

    fun settingsChanged() {
        session.repliesChanged()
        session.refresh()
    }

    fun syncNow() = session.refresh()

    fun findWatch(on: Boolean) {
        session.findWatch(on)
        _state.update { it.copy(findingWatch = on && session.ready) }
    }

    fun stopRinging() = ringer.stop()

    fun sendTest() = session.sendTest(
        WatchNotification(
            id = epochSeconds(),
            timeSeconds = epochSeconds(),
            category = Category.OTHER,
            app = app.getString(R.string.app_name),
            title = app.getString(R.string.test_title),
            text = app.getString(R.string.test_text),
            icon = icons.id(app.packageName),
        )
    )

    /* ---- Phone: what the watch asks for ---- */

    override fun notifications() = listener?.current()
    override fun isQuiet() = listener?.isQuiet() ?: false
    override fun media() = media.current()
    override fun volume() = media.volumePercent()
    override fun cannedReplies() = settings.replies
    override fun icon(id: Int) = icons.pixels(id)
    override fun epochSeconds() = (System.currentTimeMillis() / 1000).toInt()
    override fun elapsedMs() = SystemClock.elapsedRealtime()
    override fun utcOffsetMinutes() =
        TimeZone.getDefault().getOffset(System.currentTimeMillis()) / 60_000

    override fun status(): PhoneStatus {
        val battery = app.getSystemService(Context.BATTERY_SERVICE) as BatteryManager
        val percent = battery.getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY)
        return PhoneStatus(percent.coerceIn(0, 100), battery.isCharging, ringer.ringing,
            hebrew = Locale.getDefault().language in setOf("he", "iw"))
    }

    override var removedOnWatch: Map<Int, Int>
        get() = settings.removedOnWatch
        set(value) { settings.removedOnWatch = value }

    override fun dismiss(id: Int) {
        listener?.dismiss(id)
    }

    override fun runAction(id: Int, index: Int) {
        listener?.runAction(id, index)
    }

    override fun reply(id: Int, index: Int, text: String) {
        listener?.reply(id, index, text)
    }

    override fun watchFound() = _state.update { it.copy(findingWatch = false) }
    override fun mediaKey(key: MediaKey) = media.press(key)
    override fun findPhone(on: Boolean) {
        if (on) ringer.start() else ringer.stop()
        if (ringer.ringing) RingActivity.open(app)
    }

    override fun callAction(id: Int, action: CallAction): Boolean {
        val l = listener ?: return false
        /* A press that arrives after the call ended must not touch the next one */
        if (id !in calls) return false
        return when (action) {
            CallAction.SILENCE -> true.also { calls.silence(id) }
            CallAction.ANSWER -> l.answerCall(id, true) ||
                (l.isPhoneCall(id) && telecom(answer = true))
            CallAction.DECLINE -> l.answerCall(id, false) ||
                (l.isPhoneCall(id) && telecom(answer = false))
        }
    }

    @SuppressLint("MissingPermission")
    @Suppress("DEPRECATION") // Meant for dialers. There is nothing else for this.
    private fun telecom(answer: Boolean): Boolean {
        val granted = ContextCompat.checkSelfPermission(
            app, Manifest.permission.ANSWER_PHONE_CALLS
        ) == PackageManager.PERMISSION_GRANTED
        if (!granted) {
            Log.w(TAG, "No permission to answer calls")
            return false
        }
        val telecom = app.getSystemService(Context.TELECOM_SERVICE) as TelecomManager
        if (answer) {
            telecom.acceptRingingCall()
            return true
        }
        return Build.VERSION.SDK_INT >= Build.VERSION_CODES.P && telecom.endCall()
    }

    /** Called by the connection as soon as there is a radio link. */
    override fun onConnected() {
        if (_state.value.link != Link.PAIRING) setLink(Link.CONNECTING)
        handler.postDelayed(setupTimeout, SETUP_TIMEOUT_MS)
    }
}
