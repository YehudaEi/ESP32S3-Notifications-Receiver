/* A test central that behaves like the Android app */
#include <string.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/kernel.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/byteorder.h>

#include "babblekit/testcase.h"
#include "bs_pc_backchannel.h"
#include "bstests.h"
#include "protocol/protocol.h"
#include "shared.h"

#define UUID_SERVICE BT_UUID_128_ENCODE(0x12345678, 0x1234, 0x1234, 0x1234, 0x123456789abc)
#define UUID_RX      BT_UUID_128_ENCODE(0x87654321, 0x4321, 0x4321, 0x4321, 0xcba987654321)
#define UUID_TX      BT_UUID_128_ENCODE(0x87654322, 0x4321, 0x4321, 0x4321, 0xcba987654321)

static const uint8_t service_bytes[] = {UUID_SERVICE};
static const struct bt_uuid_128 uuid_rx = BT_UUID_INIT_128(UUID_RX);
static const struct bt_uuid_128 uuid_tx = BT_UUID_INIT_128(UUID_TX);

static struct bt_conn *conn;
static uint16_t rx_handle;
static uint16_t tx_handle;
static int att_result;
static bt_security_t level;
static uint32_t channel;
static bool wrong_code;

static K_SEM_DEFINE(connected_sem, 0, 1);
static K_SEM_DEFINE(disconnected_sem, 0, 1);
static K_SEM_DEFINE(att_sem, 0, 1);
static K_SEM_DEFINE(pair_ok_sem, 0, 1);
static K_SEM_DEFINE(pair_fail_sem, 0, 1);
static K_SEM_DEFINE(secure_sem, 0, 1);
K_MSGQ_DEFINE(event_q, 20, 40, 1);

#define TAKE(sem, what) TEST_ASSERT(k_sem_take(sem, K_SECONDS(15)) == 0, "timeout: " what)

static bool find_service(struct bt_data *data, void *user_data)
{
	if (data->type == BT_DATA_UUID128_ALL && data->data_len == 16 &&
	    memcmp(data->data, service_bytes, 16) == 0) {
		*(bool *)user_data = true;
		return false;
	}
	return true;
}

static void on_scan(const bt_addr_le_t *addr, int8_t rssi, uint8_t type, struct net_buf_simple *ad)
{
	bool found = false;

	if (type != BT_GAP_ADV_TYPE_ADV_IND || conn != NULL) {
		return;
	}
	bt_data_parse(ad, find_service, &found);
	if (found && bt_le_scan_stop() == 0) {
		int err = bt_conn_le_create(addr, BT_CONN_LE_CREATE_CONN, BT_LE_CONN_PARAM_DEFAULT,
					    &conn);

		TEST_ASSERT(err == 0, "create connection: %d", err);
	}
}

static void on_connected(struct bt_conn *c, uint8_t err)
{
	TEST_ASSERT(err == 0, "connection failed 0x%02x", err);
	k_sem_give(&connected_sem);
}

static void on_disconnected(struct bt_conn *c, uint8_t reason)
{
	bt_conn_unref(conn);
	conn = NULL;
	k_sem_give(&disconnected_sem);
}

static void on_security(struct bt_conn *c, bt_security_t l, enum bt_security_err err)
{
	level = err ? 0 : l;
	k_sem_give(&secure_sem);
}

BT_CONN_CB_DEFINE(conn_cb) = {
	.connected = on_connected,
	.disconnected = on_disconnected,
	.security_changed = on_security,
};

static void on_passkey_entry(struct bt_conn *c)
{
	uint32_t code = 0;

	/* Polling here is fine: the watch showed the code before asking for it */
	while (bs_bc_is_msg_received(channel) < (int)sizeof(code)) {
		k_msleep(10);
	}
	bs_bc_receive_msg(channel, (uint8_t *)&code, sizeof(code));
	if (wrong_code) {
		code = (code + 1) % 1000000;
	}
	bt_conn_auth_passkey_entry(c, code);
}

static void on_cancel(struct bt_conn *c)
{
}

static struct bt_conn_auth_cb auth_cb = {
	.passkey_entry = on_passkey_entry,
	.cancel = on_cancel,
};

static void on_pairing_complete(struct bt_conn *c, bool bonded)
{
	k_sem_give(&pair_ok_sem);
}

static void on_pairing_failed(struct bt_conn *c, enum bt_security_err reason)
{
	k_sem_give(&pair_fail_sem);
}

static struct bt_conn_auth_info_cb info_cb = {
	.pairing_complete = on_pairing_complete,
	.pairing_failed = on_pairing_failed,
};

static uint8_t on_discover(struct bt_conn *c, const struct bt_gatt_attr *attr,
			   struct bt_gatt_discover_params *params)
{
	if (attr == NULL) {
		k_sem_give(&att_sem);
		return BT_GATT_ITER_STOP;
	}

	const struct bt_gatt_chrc *chrc = attr->user_data;

	if (bt_uuid_cmp(chrc->uuid, &uuid_rx.uuid) == 0) {
		rx_handle = chrc->value_handle;
	} else if (bt_uuid_cmp(chrc->uuid, &uuid_tx.uuid) == 0) {
		tx_handle = chrc->value_handle;
	}
	return BT_GATT_ITER_CONTINUE;
}

static void on_mtu(struct bt_conn *c, uint8_t err, struct bt_gatt_exchange_params *params)
{
	att_result = err;
	k_sem_give(&att_sem);
}

static void on_written(struct bt_conn *c, uint8_t err, struct bt_gatt_write_params *params)
{
	att_result = err;
	k_sem_give(&att_sem);
}

static uint8_t on_notify(struct bt_conn *c, struct bt_gatt_subscribe_params *params,
			 const void *data, uint16_t len)
{
	uint8_t event[20] = {0};

	if (data == NULL) {
		return BT_GATT_ITER_STOP;
	}
	TEST_ASSERT(len <= sizeof(event));
	memcpy(event, data, len);
	k_msgq_put(&event_q, event, K_NO_WAIT);
	return BT_GATT_ITER_CONTINUE;
}

static void connect(void)
{
	static struct bt_gatt_discover_params discover;
	static struct bt_gatt_exchange_params mtu;

	TEST_ASSERT(bt_le_scan_start(BT_LE_SCAN_ACTIVE, on_scan) == 0);
	TAKE(&connected_sem, "connect");

	mtu.func = on_mtu;
	TEST_ASSERT(bt_gatt_exchange_mtu(conn, &mtu) == 0);
	TAKE(&att_sem, "MTU");
	TEST_ASSERT(bt_gatt_get_mtu(conn) == 247, "MTU is %u", bt_gatt_get_mtu(conn));

	discover = (struct bt_gatt_discover_params){
		.func = on_discover,
		.start_handle = BT_ATT_FIRST_ATTRIBUTE_HANDLE,
		.end_handle = BT_ATT_LAST_ATTRIBUTE_HANDLE,
		.type = BT_GATT_DISCOVER_CHARACTERISTIC,
	};
	TEST_ASSERT(bt_gatt_discover(conn, &discover) == 0);
	TAKE(&att_sem, "discovery");
	TEST_ASSERT(rx_handle != 0 && tx_handle != 0, "characteristics missing");
}

static int write(uint16_t handle, const void *data, size_t len)
{
	static struct bt_gatt_write_params params;

	params = (struct bt_gatt_write_params){
		.func = on_written, .handle = handle, .data = data, .length = len};
	TEST_ASSERT(bt_gatt_write(conn, &params) == 0);
	TAKE(&att_sem, "write");
	return att_result;
}

static void subscribe(void)
{
	static struct bt_gatt_subscribe_params params;
	static const uint8_t on[] = {2, 0};

	params = (struct bt_gatt_subscribe_params){
		.notify = on_notify,
		.value_handle = tx_handle,
		.ccc_handle = tx_handle + 1,
		.value = BT_GATT_CCC_INDICATE,
	};
	atomic_set_bit(params.flags, BT_GATT_SUBSCRIBE_FLAG_NO_RESUB);
	bt_gatt_resubscribe(BT_ID_DEFAULT, bt_conn_get_dst(conn), &params);
	/* Android writes the descriptor on every connection */
	TEST_ASSERT(write(tx_handle + 1, on, sizeof(on)) == 0);
}

static void expect_event(uint8_t type, uint8_t first_value_byte)
{
	uint8_t e[20];

	TEST_ASSERT(k_msgq_get(&event_q, e, K_SECONDS(10)) == 0, "no event 0x%02x", type);
	TEST_ASSERT(e[0] == 0xc0 && e[1] == type, "event 0x%02x instead of 0x%02x", e[1], type);
	TEST_ASSERT(e[5] == first_value_byte, "event 0x%02x value 0x%02x", type, e[5]);
}

static void add_text(uint8_t *msg, size_t *len, uint8_t tag, const char *text)
{
	msg[(*len)++] = tag;
	sys_put_le16(strlen(text), &msg[*len]);
	*len += 2;
	memcpy(&msg[*len], text, strlen(text));
	*len += strlen(text);
}

static void send_notification(void)
{
	static uint8_t msg[600];
	static uint8_t frame[244];
	size_t len = 0;
	int frames = 0;

	msg[len++] = CMD_NOTIFY;
	msg[len++] = TAG_ID;
	sys_put_le16(4, &msg[len]);
	sys_put_le32(TEST_ID, &msg[len + 2]);
	len += 6;
	add_text(msg, &len, TAG_TITLE, TEST_TITLE);
	add_text(msg, &len, TAG_TEXT, TEST_TEXT);

	for (size_t off = 0; off < len; off += sizeof(frame) - 1) {
		size_t n = MIN(len - off, sizeof(frame) - 1);

		frame[0] = (off == 0 ? 0x80 : 0) | (off + n == len ? 0x40 : 0) | frames++;
		memcpy(&frame[1], &msg[off], n);
		TEST_ASSERT(write(rx_handle, frame, n + 1) == 0);
	}
	TEST_ASSERT(frames > 1, "the text is meant to need several frames");
}

static void disconnect(void)
{
	bt_conn_disconnect(conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
	TAKE(&disconnected_sem, "disconnect");
}

static void init(void)
{
	TEST_ASSERT(bt_enable(NULL) == 0);
	settings_load();
	bt_conn_auth_cb_register(&auth_cb);
	bt_conn_auth_info_cb_register(&info_cb);
}

static void test_phone(void)
{
	uint32_t devices[] = {DEV_WATCH};
	uint32_t channels[] = {0};
	uint32_t *ids = bs_open_back_channel(DEV_PHONE, devices, channels, 1);
	const uint8_t clear[] = {0xc0, CMD_CLEAR};

	TEST_ASSERT(ids != NULL);
	channel = ids[0];
	init();

	/* Nothing works before pairing */
	connect();
	TEST_ASSERT(write(rx_handle, clear, sizeof(clear)) != 0, "unpaired write accepted");

	/* A device without a screen or keyboard would pair without any code */
	bt_conn_auth_cb_register(NULL);
	bt_conn_set_security(conn, BT_SECURITY_L2);
	TAKE(&pair_fail_sem, "pairing without a code refused");
	bt_conn_auth_cb_register(&auth_cb);
	if (conn != NULL) {
		disconnect();
	}
	k_sem_reset(&disconnected_sem);
	k_sem_reset(&secure_sem);
	connect();

	wrong_code = true;
	TEST_ASSERT(bt_conn_set_security(conn, BT_SECURITY_L4) == 0);
	TAKE(&pair_fail_sem, "wrong code rejected");
	TEST_ASSERT(write(rx_handle, clear, sizeof(clear)) != 0, "write accepted after failure");
	if (conn != NULL) {
		disconnect();
	}

	wrong_code = false;
	k_sem_reset(&disconnected_sem);
	k_sem_reset(&secure_sem);
	connect();
	TEST_ASSERT(bt_conn_set_security(conn, BT_SECURITY_L4) == 0);
	TAKE(&pair_ok_sem, "pairing");
	TEST_ASSERT(bt_conn_get_security(conn) == BT_SECURITY_L4);

	subscribe();
	expect_event(EVT_HELLO, PROTO_VERSION);
	send_notification();
	k_sleep(K_SECONDS(9)); /* until the watch knows how strong the signal is */
	disconnect();

	/* The bond is enough: the watch asks for encryption by itself */
	k_sleep(K_SECONDS(2));
	k_sem_reset(&secure_sem);
	connect();
	if (bt_conn_get_security(conn) < BT_SECURITY_L4) {
		TAKE(&secure_sem, "encryption from the bond");
	}
	TEST_ASSERT(bt_conn_get_security(conn) == BT_SECURITY_L4);
	k_msgq_purge(&event_q);
	subscribe();
	for (int i = 0; i < TEST_DISMISSED; i++) {
		expect_event(EVT_DISMISS, i);
	}
	expect_event(EVT_DISMISS, TEST_ID & 0xff);
	expect_event(EVT_HELLO, PROTO_VERSION);
	disconnect();

	TEST_PASS("phone");
}

/* Vanishes from the air in the middle of a connection, without a goodbye */
static void test_phone_lost(void)
{
	uint32_t devices[] = {DEV_WATCH};
	uint32_t channels[] = {0};
	uint32_t *ids = bs_open_back_channel(DEV_PHONE, devices, channels, 1);

	TEST_ASSERT(ids != NULL);
	channel = ids[0];
	init();
	connect();
	TEST_ASSERT(bt_conn_set_security(conn, BT_SECURITY_L4) == 0);
	TAKE(&pair_ok_sem, "pairing");
	subscribe();
	expect_event(EVT_HELLO, PROTO_VERSION);
	expect_event(EVT_REPLY, 1);
	k_msleep(300); /* the confirmation of it goes out */
	TEST_PASS("phone_lost");
	/* The radio needs its interrupts, so from here on it is silent */
	(void)irq_lock();
	while (true) {
		k_busy_wait(USEC_PER_SEC);
	}
}

static void test_stranger(void)
{
	const uint8_t clear[] = {0xc0, CMD_CLEAR};

	k_sleep(K_SECONDS(STRANGER_START_S));
	init();
	connect();
	bt_conn_set_security(conn, BT_SECURITY_L4);
	TAKE(&pair_fail_sem, "pairing refused");
	if (conn != NULL) {
		TEST_ASSERT(write(rx_handle, clear, sizeof(clear)) != 0, "stranger could write");
		disconnect();
	}
	TEST_PASS("stranger");
}

static const struct bst_test_instance tests[] = {
	{.test_id = "phone", .test_main_f = test_phone},
	{.test_id = "phone_lost", .test_main_f = test_phone_lost},
	{.test_id = "stranger", .test_main_f = test_stranger},
	BSTEST_END_MARKER,
};

static struct bst_test_list *install(struct bst_test_list *list)
{
	return bst_add_tests(list, tests);
}

bst_test_install_t test_installers[] = {install, NULL};

int main(void)
{
	bst_main();
	return 0;
}
