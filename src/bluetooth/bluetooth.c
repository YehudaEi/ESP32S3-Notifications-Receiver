/*
 * BLE peripheral. One phone at a time, LE Secure Connections with a passkey
 * shown on the watch. The reasons behind the security rules are in
 * .claude/rules/bluetooth.md.
 */
#include "bluetooth/bluetooth.h"

#include <errno.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/byteorder.h>

#include "bluetooth/signal.h"
#include "link/link.h"
#include "ui/ui_events.h"

LOG_MODULE_REGISTER(bluetooth, LOG_LEVEL_INF);

#define UUID_SERVICE BT_UUID_128_ENCODE(0x12345678, 0x1234, 0x1234, 0x1234, 0x123456789abc)
#define UUID_RX      BT_UUID_128_ENCODE(0x87654321, 0x4321, 0x4321, 0x4321, 0xcba987654321)
#define UUID_TX      BT_UUID_128_ENCODE(0x87654322, 0x4321, 0x4321, 0x4321, 0xcba987654321)

static const struct bt_uuid_128 uuid_service = BT_UUID_INIT_128(UUID_SERVICE);
static const struct bt_uuid_128 uuid_rx = BT_UUID_INIT_128(UUID_RX);
static const struct bt_uuid_128 uuid_tx = BT_UUID_INIT_128(UUID_TX);

#define ADV_FAST_TIME K_SECONDS(60)
/* A connection that does not become usable is dropped, so a stranger cannot
 * hold the only slot. Long enough to type a passkey.
 */
#define SETUP_TIMEOUT K_SECONDS(60)
/* With a phone already paired, a stranger has nothing to do here */
#define STRANGER_TIMEOUT K_SECONDS(20)
#define REJECTION_REPORT_MS 300000
#define READY_RETRY K_MSEC(500)
#define SIGNAL_PERIOD K_SECONDS(5)

static atomic_t bt_state = ATOMIC_INIT(BT_STATE_OFF);
static atomic_t passkey = ATOMIC_INIT(-1);
static atomic_t signal_weak;
static atomic_t connections; /* how many there were */
static atomic_t connection_ended; /* and on_recycled() has not run since */
static struct bt_conn *current; /* guarded by conn_lock */
static K_MUTEX_DEFINE(conn_lock);

static void adv_work_handler(struct k_work *work);
static void setup_timeout_handler(struct k_work *work);
static void forget_handler(struct k_work *work);
static void ready_handler(struct k_work *work);
static void signal_handler(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(adv_work, adv_work_handler);
static K_WORK_DELAYABLE_DEFINE(setup_timeout_work, setup_timeout_handler);
static K_WORK_DEFINE(forget_work, forget_handler);
static K_WORK_DELAYABLE_DEFINE(ready_work, ready_handler);
static K_WORK_DELAYABLE_DEFINE(signal_work, signal_handler);

/* After a long time out of range there is more to send than buffers, so that is done
 * on a queue of its own, which may wait for them. The UI thread must not: with a
 * stalled link the stack would hold it there until the watchdog resets.
 */
static K_THREAD_STACK_DEFINE(send_stack, 2048);
static struct k_work_q send_queue;

/* What the phone has not confirmed yet. One less than the buffers there are, for what
 * the stack itself has to answer.
 */
struct sending {
	struct bt_gatt_indicate_params params; /* first: on_send_end() gets only this */
	uint32_t token;
};
#define SEND_WAIT K_SECONDS(5)
K_MEM_SLAB_DEFINE_STATIC(send_slab, sizeof(struct sending), CONFIG_BT_ATT_TX_COUNT - 1,
			 __alignof__(struct sending));

static void set_state(enum bt_state s)
{
	atomic_set(&bt_state, s);
	ui_post(UI_EVT_LINK);
}

static void set_passkey(int value)
{
	atomic_set(&passkey, value);
	ui_post(UI_EVT_PAIRING);
}

static struct bt_conn *get_conn(void)
{
	struct bt_conn *conn;

	k_mutex_lock(&conn_lock, K_FOREVER);
	conn = current ? bt_conn_ref(current) : NULL;
	k_mutex_unlock(&conn_lock);
	return conn;
}

/* ---- GATT -------------------------------------------------------------- */

static ssize_t on_write(struct bt_conn *conn, const struct bt_gatt_attr *attr, const void *buf,
			uint16_t len, uint16_t offset, uint8_t flags)
{
	if (flags & BT_GATT_WRITE_FLAG_PREPARE) {
		return 0;
	}
	if (offset != 0) {
		return BT_GATT_ERR(BT_ATT_ERR_INVALID_OFFSET);
	}

	/* The phone retries on an ATT error, which cannot fix a message this
	 * version does not understand. link_receive() logs the reason.
	 */
	if (link_is_ready()) { /* not from a phone that was forgotten a moment ago */
		(void)link_receive(buf, len);
	}
	return len;
}

static void ready_handler(struct k_work *work)
{
	struct bt_conn *conn = get_conn();

	if (conn == NULL) {
		return;
	}
	bt_conn_unref(conn);
	if (link_set_ready(true) == 0) {
		k_work_cancel_delayable(&setup_timeout_work);
		set_state(BT_STATE_READY);
		k_work_reschedule_for_queue(&send_queue, &signal_work, K_NO_WAIT);
	} else {
		k_work_reschedule_for_queue(&send_queue, &ready_work, READY_RETRY);
	}

	/* Disconnected in the meantime, and on_disconnected() ran first */
	conn = get_conn();
	if (conn == NULL) {
		set_state(BT_STATE_ADVERTISING);
		link_set_ready(false);
		return;
	}
	bt_conn_unref(conn);
}

/* Every write counts, not only a change: a bonded phone finds its subscription
 * restored, and still needs a HELLO once it is really listening. The value is
 * stored only after this returns, so sending is left to the work item.
 */
static ssize_t on_ccc_write(struct bt_conn *conn, const struct bt_gatt_attr *attr, uint16_t value)
{
	if (value == BT_GATT_CCC_INDICATE) {
		k_work_reschedule_for_queue(&send_queue, &ready_work, K_NO_WAIT);
	}
	return sizeof(value);
}

static void on_ccc_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
	if (value != BT_GATT_CCC_INDICATE && bluetooth_state() == BT_STATE_READY) {
		set_state(BT_STATE_CONNECTED);
		link_set_ready(false);
	}
}

BT_GATT_SERVICE_DEFINE(notify_svc,
	BT_GATT_PRIMARY_SERVICE(&uuid_service),
	BT_GATT_CHARACTERISTIC(&uuid_rx.uuid, BT_GATT_CHRC_WRITE, BT_GATT_PERM_WRITE_AUTHEN,
			       NULL, on_write, NULL),
	BT_GATT_CHARACTERISTIC(&uuid_tx.uuid, BT_GATT_CHRC_INDICATE, BT_GATT_PERM_READ_AUTHEN,
			       NULL, NULL, NULL),
	BT_GATT_CCC_WITH_WRITE_CB(on_ccc_changed, on_ccc_write,
				  BT_GATT_PERM_READ | BT_GATT_PERM_WRITE_AUTHEN),
);

/* The phone confirmed it, or the link was lost first and there is an error */
static void on_confirmed(struct bt_conn *conn, struct bt_gatt_indicate_params *params, uint8_t err)
{
	uint32_t token = CONTAINER_OF(params, struct sending, params)->token;

	if (err == 0 && token != 0) {
		link_delivered(token);
	}
}

static void on_send_end(struct bt_gatt_indicate_params *params)
{
	k_mem_slab_free(&send_slab, CONTAINER_OF(params, struct sending, params));
}

int transport_send(const uint8_t *data, size_t len, uint32_t token)
{
	bool may_wait = k_current_get() == k_work_queue_thread_get(&send_queue);
	struct bt_conn *conn = get_conn();
	struct sending *s;
	int err;

	if (conn == NULL) {
		return -ENOTCONN;
	}
	if (k_mem_slab_alloc(&send_slab, (void **)&s, may_wait ? SEND_WAIT : K_NO_WAIT) != 0) {
		bt_conn_unref(conn);
		return -ENOBUFS;
	}
	*s = (struct sending){
		.params = {
			.uuid = &uuid_tx.uuid,
			.attr = notify_svc.attrs,
			.data = data, /* copied before it returns */
			.len = len,
			.func = on_confirmed,
			.destroy = on_send_end,
		},
		.token = token,
	};
	err = bt_gatt_indicate(conn, &s->params);
	if (err) {
		k_mem_slab_free(&send_slab, s);
	}
	bt_conn_unref(conn);
	return err;
}

/* ---- Signal ------------------------------------------------------------ */

static int read_rssi(struct bt_conn *conn, int8_t *dbm)
{
	struct bt_hci_cp_read_rssi *cp;
	struct bt_hci_rp_read_rssi *rp;
	struct net_buf *buf;
	struct net_buf *rsp;
	uint16_t handle;
	int err;

	err = bt_hci_get_conn_handle(conn, &handle);
	if (err) {
		return err;
	}
	buf = bt_hci_cmd_alloc(K_FOREVER);
	cp = net_buf_add(buf, sizeof(*cp));
	cp->handle = sys_cpu_to_le16(handle);
	err = bt_hci_cmd_send_sync(BT_HCI_OP_READ_RSSI, buf, &rsp);
	if (err) {
		return err;
	}
	rp = (void *)rsp->data;
	*dbm = rp->rssi;
	net_buf_unref(rsp);
	return 0;
}

/* Runs on send_queue, because it waits for the controller */
static void signal_handler(struct k_work *work)
{
	static struct signal signal;
	static uint32_t measured_connection;
	struct bt_conn *conn = get_conn();
	int8_t dbm = SIGNAL_UNKNOWN;
	int err;

	if (conn == NULL) {
		return;
	}
	if (measured_connection != (uint32_t)atomic_get(&connections)) {
		measured_connection = atomic_get(&connections);
		signal = (struct signal){0};
		atomic_set(&signal_weak, false);
	}
	err = read_rssi(conn, &dbm);
	bt_conn_unref(conn);
	if (err) {
		LOG_DBG("No signal reading (%d)", err);
	} else if (signal_update(&signal, dbm)) {
		LOG_INF("Signal %s, %d dBm", signal.weak ? "weak" : "good", dbm);
		atomic_set(&signal_weak, signal.weak);
		ui_post(UI_EVT_LINK);
	}
	k_work_reschedule_for_queue(&send_queue, &signal_work, SIGNAL_PERIOD);
}

bool bluetooth_signal_weak(void)
{
	return bluetooth_state() == BT_STATE_READY && atomic_get(&signal_weak);
}

/* ---- Advertising ------------------------------------------------------- */

static const struct bt_data adv_data[] = {
	BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR),
	BT_DATA_BYTES(BT_DATA_UUID128_ALL, UUID_SERVICE),
};

static const struct bt_data scan_data[] = {
	BT_DATA(BT_DATA_NAME_COMPLETE, CONFIG_BT_DEVICE_NAME, sizeof(CONFIG_BT_DEVICE_NAME) - 1),
};

static bool adv_fast;

static void adv_work_handler(struct k_work *work)
{
	/* Slow advertising saves battery when the phone is simply out of range */
	const struct bt_le_adv_param *param =
		adv_fast ? BT_LE_ADV_PARAM(BT_LE_ADV_OPT_CONN, BT_GAP_ADV_FAST_INT_MIN_2,
					   BT_GAP_ADV_FAST_INT_MAX_2, NULL)
			 : BT_LE_ADV_PARAM(BT_LE_ADV_OPT_CONN, BT_GAP_ADV_SLOW_INT_MIN,
					   BT_GAP_ADV_SLOW_INT_MAX, NULL);
	struct bt_conn *conn = get_conn();
	int err;

	if (conn != NULL) {
		bt_conn_unref(conn);
		return;
	}

	bt_le_adv_stop();
	err = bt_le_adv_start(param, adv_data, ARRAY_SIZE(adv_data), scan_data,
			      ARRAY_SIZE(scan_data));
	if (err) {
		LOG_ERR("Advertising failed (%d), retrying", err);
		k_work_schedule(&adv_work, K_SECONDS(1));
		return;
	}

	set_state(BT_STATE_ADVERTISING);
	if (adv_fast) {
		adv_fast = false;
		k_work_schedule(&adv_work, ADV_FAST_TIME);
	}
}

static void advertise(void)
{
	adv_fast = true;
	k_work_reschedule(&adv_work, K_NO_WAIT);
}

/* ---- Connection -------------------------------------------------------- */

static void setup_timeout_handler(struct k_work *work)
{
	struct bt_conn *conn = get_conn();

	if (conn != NULL) {
		LOG_WRN("Peer never finished the setup, disconnecting");
		bt_conn_disconnect(conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
		bt_conn_unref(conn);
	}
}

static void on_connected(struct bt_conn *conn, uint8_t err)
{
	if (err) {
		LOG_WRN("Connection failed (0x%02x)", err);
		atomic_set(&connection_ended, true);
		return; /* recycled() restarts advertising */
	}

	k_mutex_lock(&conn_lock, K_FOREVER);
	current = bt_conn_ref(conn);
	k_mutex_unlock(&conn_lock);
	atomic_inc(&connections);

	k_work_cancel_delayable(&adv_work);
	k_work_reschedule(&setup_timeout_work,
			  bluetooth_is_paired() &&
					  !bt_le_bond_exists(BT_ID_DEFAULT, bt_conn_get_dst(conn))
				  ? STRANGER_TIMEOUT
				  : SETUP_TIMEOUT);
	set_state(BT_STATE_CONNECTED);

	/* The known phone goes straight to encryption. A new one starts the pairing
	 * itself, so that both sides do not start it at the same moment.
	 */
	if (bt_le_bond_exists(BT_ID_DEFAULT, bt_conn_get_dst(conn))) {
		int ret = bt_conn_set_security(conn, BT_SECURITY_L4);

		/* -EALREADY: the phone was faster */
		if (ret && ret != -EALREADY) {
			LOG_WRN("Security request failed (%d)", ret);
		}
	}
}

static void on_disconnected(struct bt_conn *conn, uint8_t reason)
{
	LOG_INF("Disconnected (0x%02x)", reason);

	k_work_cancel_delayable(&setup_timeout_work);
	k_work_cancel_delayable(&ready_work);
	k_work_cancel_delayable(&signal_work);
	k_mutex_lock(&conn_lock, K_FOREVER);
	if (current != NULL) {
		bt_conn_unref(current);
		current = NULL;
	}
	k_mutex_unlock(&conn_lock);

	set_passkey(-1);
	atomic_set(&signal_weak, false);
	set_state(BT_STATE_ADVERTISING);
	link_set_ready(false);
	atomic_set(&connection_ended, true);
}

/* The connection object is free only here, not yet in disconnected(). Advertising
 * holds one too, so stopping it also ends here, and must not start it over.
 */
static void on_recycled(void)
{
	if (atomic_set(&connection_ended, false)) {
		advertise();
	}
}

static void on_security_changed(struct bt_conn *conn, bt_security_t level,
				enum bt_security_err err)
{
	if (err) {
		LOG_WRN("Security failed: level %u, err %d", level, err);
	} else {
		LOG_INF("Security level %u", level);
	}
}

BT_CONN_CB_DEFINE(conn_callbacks) = {
	.connected = on_connected,
	.disconnected = on_disconnected,
	.recycled = on_recycled,
	.security_changed = on_security_changed,
};

/* ---- Pairing ----------------------------------------------------------- */

/* Lights the screen, so a stranger who keeps trying must not repeat it */
static void report_rejection(void)
{
	static int64_t last = -REJECTION_REPORT_MS;

	if (k_uptime_get() - last >= REJECTION_REPORT_MS) {
		last = k_uptime_get();
		ui_post(UI_EVT_PAIR_REJECTED);
	}
}

static enum bt_security_err on_pairing_accept(struct bt_conn *conn,
					      const struct bt_conn_pairing_feat *const feat)
{
	if (bluetooth_is_paired()) {
		LOG_WRN("Pairing rejected: already paired");
		report_rejection();
		return BT_SECURITY_ERR_PAIR_NOT_ALLOWED;
	}
	return BT_SECURITY_ERR_SUCCESS;
}

static void on_passkey_display(struct bt_conn *conn, unsigned int value)
{
	set_passkey(value);
}

static void on_pairing_cancel(struct bt_conn *conn)
{
	set_passkey(-1);
}

static void on_pairing_complete(struct bt_conn *conn, bool bonded)
{
	LOG_INF("Paired, bonded: %d", bonded);
	set_passkey(-1);
}

static void on_pairing_failed(struct bt_conn *conn, enum bt_security_err reason)
{
	LOG_WRN("Pairing failed (%d)", reason);
	set_passkey(-1);
}

static const struct bt_conn_auth_cb auth_callbacks = {
	.pairing_accept = on_pairing_accept,
	.passkey_display = on_passkey_display,
	.cancel = on_pairing_cancel,
};

static struct bt_conn_auth_info_cb auth_info_callbacks = {
	.pairing_complete = on_pairing_complete,
	.pairing_failed = on_pairing_failed,
};

static void count_bond(const struct bt_bond_info *info, void *user_data)
{
	(*(int *)user_data)++;
}

bool bluetooth_is_paired(void)
{
	int bonds = 0;

	bt_foreach_bond(BT_ID_DEFAULT, count_bond, &bonds);
	return bonds > 0;
}

static void forget_handler(struct k_work *work)
{
	int err = bt_unpair(BT_ID_DEFAULT, BT_ADDR_LE_ANY); /* also disconnects */

	if (err) {
		LOG_ERR("Unpair failed (%d)", err);
	}
	link_forget();
}

void bluetooth_forget_phone(void)
{
	k_work_submit(&forget_work);
}

int bluetooth_passkey(void)
{
	return atomic_get(&passkey);
}

enum bt_state bluetooth_state(void)
{
	return atomic_get(&bt_state);
}

int bluetooth_init(void)
{
	int err = bt_enable(NULL);

	if (err) {
		LOG_ERR("Bluetooth init failed (%d)", err);
		return err;
	}

	k_work_queue_start(&send_queue, send_stack, K_THREAD_STACK_SIZEOF(send_stack),
			   K_PRIO_PREEMPT(8), NULL);

	err = bt_conn_auth_cb_register(&auth_callbacks);
	if (err == 0) {
		err = bt_conn_auth_info_cb_register(&auth_info_callbacks);
	}
	if (err) {
		return err;
	}

	/* Bonds and the identity address. Must follow bt_enable(). */
	err = settings_load_subtree("bt");
	if (err) {
		LOG_ERR("Loading bonds failed (%d)", err);
		return err;
	}

	advertise();
	return 0;
}
