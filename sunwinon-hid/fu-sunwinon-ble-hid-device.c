/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */

#include "config.h"

#include <fwupdplugin.h>

#include "fu-dump.h"
#include "fu-sunwinon-ble-hid-device.h"
/* External DFU master interface (will be provided by user) */
#include "fu-sunwinon-util-dfu-master.h"
#include "glib.h"

#define FU_LOG_DOMAIN "SunwinonHid"

struct _FuSunwinonBleHidDevice {
	FuHidrawDevice parent_instance;
};

G_DEFINE_TYPE(FuSunwinonBleHidDevice, fu_sunwinon_ble_hid_device, FU_TYPE_HIDRAW_DEVICE)

/* ================= HID transport & DFU integration ================= */
/* HIDPP framing used by reference host tool */
enum { HIDPP_DATA_LEN = 480, HIDPP_HDR_LEN = 5, HIDPP_REPORT_ID = 0x61 };

/*
HIDPP header (packed):
	uint8  report_id;   // 0x61
	uint8  device_id;   // 0x00
	uint8  sub_id;      // 0x01
	uint16 data_len;    // little-endian length of payload
	... payload follows
*/

/* The image info tail size in bytes (from reference) */
#ifndef DFU_IMAGE_INFO_LEN
#define DFU_IMAGE_INFO_LEN 48
#endif

typedef struct {
	FuDevice *device;
	FuProgress *progress;
	/* firmware blob */
	const guint8 *fw;
	gsize fw_sz;
	FuDfuMaster *master;
	/* parsed image info */
	dfu_img_info_t img_info;
	/* flash base used to translate addr->offset (provided by dfu master policy) */
	uint32_t fw_save_addr;
	/* control flags from dfu events */
	gboolean done;
	gboolean failed;
	char *fail_reason;
} SwDfuCtx;

/* Exposed for dfu master if it resolves DFU_FW_SAVE_MASTER_ADDR via function */
/* get_fw_save_addr no longer required; DFU master reads load_addr from image info */

/* one-shot HID send; receive handled in main loop */
static void sw_hid_send(SwDfuCtx *self, const guint8 *payload, guint16 len)
{
	/* build OUT report: [id, dev, sub, addr=len] + payload */
	guint8 out[HIDPP_HDR_LEN + HIDPP_DATA_LEN] = {0};
	/* clamp to device buffer; dfu master should not exceed once_send_size */
	if (len > HIDPP_DATA_LEN)
		len = HIDPP_DATA_LEN;
	out[0] = HIDPP_REPORT_ID;
	out[1] = 0x00; /* device_id */
	out[2] = 0x01; /* sub_id matches reference tool */
	/* data len is 2 bytes, LE */
	out[3] = (guint8)(len & 0xFF);
	out[4] = (guint8)((len >> 8) & 0xFF);
	{
		GError *error = NULL;
		if (!fu_memcpy_safe(out,
				   sizeof(out),
				   HIDPP_HDR_LEN,
				   payload,
				   len,
				   0,
				   len,
				   &error)) {
			g_warning("hid: copy out payload failed: %s", error != NULL ? error->message : "unknown");
			g_clear_error(&error);
			return;
		}
	}

	/* transmit exactly 4+len bytes (reference program does variable length) */
	(void)fu_hidraw_device_set_report(FU_HIDRAW_DEVICE(self->device),
					   out,
					   (gsize)(HIDPP_HDR_LEN + len),
					   FU_IO_CHANNEL_FLAG_SINGLE_SHOT,
					   NULL);

}

/* dfu master callbacks */
static void sw_dfu_send_data(void *user_data, uint8_t *data, uint16_t len)
{
	SwDfuCtx *self = (SwDfuCtx *)user_data;
	sw_hid_send(self, data, len);
}

static void sw_dfu_get_img_info(void *user_data, dfu_img_info_t *img_info)
{
	SwDfuCtx *self = (SwDfuCtx *)user_data;
	{
		GError *error = NULL;
		if (!fu_memcpy_safe((guint8 *)img_info,
				   sizeof(dfu_img_info_t),
				   0,
				   (const guint8 *)&self->img_info,
				   sizeof(self->img_info),
				   0,
				   sizeof(dfu_img_info_t),
				   &error)) {
			g_warning("dfu: copy img info failed: %s", error != NULL ? error->message : "unknown");
			g_clear_error(&error);
			return;
		}
	}
}

static void sw_dfu_get_img_data(void *user_data, uint32_t addr, uint8_t *data, uint16_t len)
{
	SwDfuCtx *self = (SwDfuCtx *)user_data;
	/* translate to offset from chosen base */
	uint32_t off = 0;
	if (addr >= self->fw_save_addr)
		off = addr - self->fw_save_addr;
	/* bounds check */
	if ((guint64)off + len > self->fw_sz)
		len = (uint16_t)MAX((gint)0, (gint)(self->fw_sz > off ? self->fw_sz - off : 0));
	{
		GError *error = NULL;
		gsize avail = (self->fw_sz > off) ? (self->fw_sz - off) : 0;
		if (!fu_memcpy_safe(data,
				   len,
				   0,
				   (const guint8 *)(self->fw + off),
				   avail,
				   0,
				   len,
				   &error)) {
			g_warning("dfu: copy img data failed: %s", error != NULL ? error->message : "unknown");
			g_clear_error(&error);
			return;
		}
	}
}

static uint32_t sw_dfu_get_time(void *user_data)
{
	/* monotonic, in ms */
	return (uint32_t)(g_get_monotonic_time() / 1000);
}

static void sw_dfu_event_handler(void *user_data, dfu_m_event_t event, uint8_t progress)
{
	SwDfuCtx *self = (SwDfuCtx *)user_data;
	switch (event) {
	case PRO_START_SUCCESS:
		break;
	case PRO_FLASH_SUCCESS:
	case FAST_DFU_PRO_FLASH_SUCCESS:
		if (self->progress != NULL)
			fu_progress_set_percentage(self->progress, progress);
		break;
	case PRO_END_SUCCESS:
		if (self->progress != NULL)
			fu_progress_set_percentage(self->progress, 100);
		self->done = TRUE;
		break;
	case DFU_ACK_TIMEOUT:
		g_clear_pointer(&self->fail_reason, g_free);
		self->fail_reason = g_strdup("dfu ack timeout");
		self->failed = TRUE;
		self->done = TRUE;
		break;
	case PRO_END_FAIL:
		g_clear_pointer(&self->fail_reason, g_free);
		self->fail_reason = g_strdup("program end failed");
		self->failed = TRUE;
		self->done = TRUE;
		break;
	default:
		break;
	}
}

/* assemble callback table once per write */
static void sw_dfu_setup_callbacks(dfu_m_func_cfg_t *cfg)
{
	cfg->dfu_m_send_data = sw_dfu_send_data;
	cfg->dfu_m_get_img_info = sw_dfu_get_img_info;
	cfg->dfu_m_get_img_data = sw_dfu_get_img_data;
	cfg->dfu_m_get_time = sw_dfu_get_time;
	cfg->dfu_m_event_handler = sw_dfu_event_handler;
}

static void
fu_sunwinon_ble_hid_device_set_progress(FuDevice *device, FuProgress *progress)
{
	/* Declare phases so that 100% is within the WRITE phase */
	fu_progress_set_id(progress, G_STRLOC);
	fu_progress_add_step(progress, FWUPD_STATUS_DECOMPRESSING, 0, "prepare-firmware");
	fu_progress_add_step(progress, FWUPD_STATUS_DEVICE_RESTART, 0, "detach");
	fu_progress_add_step(progress, FWUPD_STATUS_DEVICE_WRITE, 100, "write");
	fu_progress_add_step(progress, FWUPD_STATUS_DEVICE_RESTART, 0, "attach");
	fu_progress_add_step(progress, FWUPD_STATUS_DEVICE_BUSY, 0, "reload");
}

static gboolean
fu_sunwinon_ble_hid_device_probe(FuDevice *device, GError **error)
{
	/* For development, accept any hidraw; replace with tighter matching later */
	fu_device_add_instance_id(device, "SUNWINON_HID");
	return TRUE;
}

static gboolean
fu_sunwinon_ble_hid_device_setup(FuDevice *device, GError **error)
{
	g_autoptr(FuHidDescriptor) descriptor = NULL;

	/* Try to parse descriptor, but accept device even if it fails */
	descriptor = fu_hidraw_device_parse_descriptor(FU_HIDRAW_DEVICE(device), NULL);
	if (descriptor == NULL) {
		g_debug("SunwinonHid: accepting hidraw without HID descriptor");
	}

	/* ensure the device is visible and considered updatable */
	fu_device_add_instance_id(device, "SUNWINON_HID");
	fu_device_add_flag(device, FWUPD_DEVICE_FLAG_UPDATABLE);

	/* Attempt to open once during setup (like nordic-hid), tolerating errors */
	if (!fu_device_open(device, NULL))
		g_debug("SunwinonHid: open during setup not ready, will retry later");

	return TRUE;
}

static void
fu_sunwinon_ble_hid_device_init(FuSunwinonBleHidDevice *self)
{
	/* Defaults for visibility during development */
	fu_device_add_icon(FU_DEVICE(self), FU_DEVICE_ICON_INPUT_MOUSE);
	fu_device_set_id(FU_DEVICE(self), "SunwinonHidTest");
	fu_device_set_name(FU_DEVICE(self), "LN01 HID (TEST)");
	fu_device_set_vendor(FU_DEVICE(self), "Sunwinon");
	fu_device_add_protocol(FU_DEVICE(self), "com.sunwinon.hid");
	fu_device_set_version_format(FU_DEVICE(self), FWUPD_VERSION_FORMAT_PLAIN);
	fu_device_set_version(FU_DEVICE(self), "0.0");
	/* declare payloads as unsigned to satisfy engine */
	fu_device_add_flag(FU_DEVICE(self), FWUPD_DEVICE_FLAG_UNSIGNED_PAYLOAD);
	fu_device_add_private_flag(FU_DEVICE(self), FU_DEVICE_PRIVATE_FLAG_RETRY_OPEN);

	/* Require read/write access for hidraw I/O */
	fu_udev_device_add_open_flag(FU_UDEV_DEVICE(self), FU_IO_CHANNEL_OPEN_FLAG_READ);
	fu_udev_device_add_open_flag(FU_UDEV_DEVICE(self), FU_IO_CHANNEL_OPEN_FLAG_WRITE);
}

static gboolean
fu_sunwinon_ble_hid_device_write_firmware(FuDevice *device,
					  FuFirmware *firmware,
					  FuProgress *progress,
					  FwupdInstallFlags flags,
					  GError **error)
{
	SwDfuCtx ctx = {0}; /* stack-managed DFU context */
	g_autoptr(FuDeviceLocker) locker = NULL;
	g_autoptr(GBytes) blob = NULL;
	dfu_m_func_cfg_t cfg = {0};
	g_autoptr(FuDfuMaster) master = NULL;
	gboolean success = FALSE;
	/* bind user_data for callbacks */

	/* Ensure the hidraw is opened for I/O during this operation */
	locker = fu_device_locker_new(device, error);
	if (locker == NULL) {
		return FALSE;
	}

	/* obtain firmware payload */
	blob = fu_firmware_get_bytes(firmware, error);
	if (blob == NULL) {
		return FALSE;
	}
	ctx.fw = g_bytes_get_data(blob, &ctx.fw_sz);
	if (ctx.fw_sz < DFU_IMAGE_INFO_LEN) {
		g_set_error_literal(error, FWUPD_ERROR, FWUPD_ERROR_INVALID_FILE, "firmware too small");
		return FALSE;
	}

	/* parse image info tail */
	{
		gsize off = ctx.fw_sz - DFU_IMAGE_INFO_LEN;
		gsize avail = (ctx.fw_sz > off) ? (ctx.fw_sz - off) : 0;
		if (!fu_memcpy_safe((guint8 *)&ctx.img_info,
				   sizeof(ctx.img_info),
				   0,
				   (const guint8 *)(ctx.fw + off),
				   avail,
				   0,
				   sizeof(dfu_img_info_t),
				   error)) {
			return FALSE;
		}
	}

	/* attach runtime ctx */
	ctx.device = device;
	ctx.progress = progress;
	ctx.done = FALSE;
	ctx.failed = FALSE;
	g_clear_pointer(&ctx.fail_reason, g_free);

	/* choose save base; follow reference by using image load_addr as base */
	ctx.fw_save_addr = ctx.img_info.boot_info.load_addr;

	/* provide callbacks to dfu master */
	sw_dfu_setup_callbacks(&cfg);
	cfg.user_data = &ctx;
	/* init and start, disable fast mode to match reference */
	master = dfu_m_new(&cfg, HIDPP_DATA_LEN);
	ctx.master = master;
	dfu_m_fast_dfu_mode_set(master, FAST_DFU_MODE_DISABLE);
	/* enter write phase for UI */
	fu_progress_set_status(progress, FWUPD_STATUS_DEVICE_WRITE);
	/* kick off DFU */
	dfu_m_start(master);

	/* poll schedule until end event; receive ACKs after scheduling */
	while (true) {
		guint8 in[HIDPP_HDR_LEN + HIDPP_DATA_LEN] = {0};
		guint16 inlen;
		gboolean get_ret = FALSE;

		dfu_m_schedule(master, NULL);

		if (ctx.done || ctx.failed) break;

		/* attempt to read input report and feed parser */
		get_ret = fu_hidraw_device_get_report(FU_HIDRAW_DEVICE(device),
						in,
						sizeof(in),
						FU_IO_CHANNEL_FLAG_SINGLE_SHOT,
						NULL);
		fu_dump_raw(FU_LOG_DOMAIN, "HIDPP Input Report", in, sizeof(in));
		// as long as id is correct, consider it valid
		if (in[0] == HIDPP_REPORT_ID || get_ret) {
			inlen = in[3];
			if (inlen > HIDPP_DATA_LEN)
				inlen = HIDPP_DATA_LEN;
			if (ctx.master != NULL)
				dfu_m_cmd_parse(ctx.master, &in[HIDPP_HDR_LEN], inlen);
		} else {
			g_debug("SunwinonHid: failed to get input report during dfu");
			break;
		}
	}

	if (!ctx.done) {
		g_set_error_literal(error, FWUPD_ERROR, FWUPD_ERROR_INTERNAL, "dfu did not complete");
		return FALSE;
	}
	if (ctx.failed) {
		g_set_error_literal(error, FWUPD_ERROR, FWUPD_ERROR_INTERNAL,
				ctx.fail_reason != NULL ? ctx.fail_reason : "dfu failed");
		return FALSE;
	}
	success = TRUE;
	return success;
}

static void
fu_sunwinon_ble_hid_device_class_init(FuSunwinonBleHidDeviceClass *klass)
{
	FuDeviceClass *device_class = FU_DEVICE_CLASS(klass);
	/* always probe successfully */
	device_class->probe = fu_sunwinon_ble_hid_device_probe;
	device_class->setup = fu_sunwinon_ble_hid_device_setup;
	/* implement HID-based update for install-blob path */
	device_class->write_firmware = fu_sunwinon_ble_hid_device_write_firmware;
	/* set progress model so UI shows 'writing' during data phase */
	device_class->set_progress = fu_sunwinon_ble_hid_device_set_progress;
}
