/*
 * Standalone strict C11 tests for src/input_pointers.h (C2k).
 * See LICENSE file for copyright and license details.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config/devices.h"

/* Fake libinput and wlroots logging types/symbols for standalone unit tests. */
enum libinput_config_status {
	LIBINPUT_CONFIG_STATUS_SUCCESS = 0,
	LIBINPUT_CONFIG_STATUS_UNSUPPORTED,
	LIBINPUT_CONFIG_STATUS_INVALID,
};

enum libinput_config_tap_state {
	LIBINPUT_CONFIG_TAP_DISABLED = 0,
	LIBINPUT_CONFIG_TAP_ENABLED = 1,
};

enum fake_wlr_log_importance {
	WLR_SILENT = 0,
	WLR_ERROR = 1,
};

struct libinput_device {
	const char *name;
	int tap_fingers;
	int has_natural_scroll;
	int has_left_handed;

	enum libinput_config_status tap_status;
	enum libinput_config_status nat_status;
	enum libinput_config_status lh_status;

	int tap_calls;
	int nat_calls;
	int lh_calls;

	enum libinput_config_tap_state tap_val;
	int nat_val;
	int lh_val;
};

static int tap_to_click = 1;
static int natural_scrolling = 0;
static int left_handed = 0;

static int g_log_count = 0;
static int g_last_log_level = -1;
static char g_log_buf[4][256];

static void
fake_wlr_log(int level, const char *fmt, ...)
{
	va_list ap;

	g_last_log_level = level;
	if (g_log_count < 4) {
		va_start(ap, fmt);
		vsnprintf(g_log_buf[g_log_count], sizeof(g_log_buf[0]), fmt, ap);
		va_end(ap);
	}
	g_log_count++;
}

#define wlr_log(verb, ...) fake_wlr_log((verb), __VA_ARGS__)

static const char *
libinput_device_get_name(struct libinput_device *device)
{
	return device ? device->name : NULL;
}

static const char *
libinput_config_status_to_str(enum libinput_config_status status)
{
	switch (status) {
	case LIBINPUT_CONFIG_STATUS_SUCCESS:
		return "success";
	case LIBINPUT_CONFIG_STATUS_UNSUPPORTED:
		return "unsupported";
	case LIBINPUT_CONFIG_STATUS_INVALID:
		return "invalid";
	}
	return "unknown";
}

static int
libinput_device_config_tap_get_finger_count(struct libinput_device *device)
{
	return device->tap_fingers;
}

static enum libinput_config_status
libinput_device_config_tap_set_enabled(struct libinput_device *device,
		enum libinput_config_tap_state enable)
{
	device->tap_calls++;
	device->tap_val = enable;
	return device->tap_status;
}

static int
libinput_device_config_scroll_has_natural_scroll(struct libinput_device *device)
{
	return device->has_natural_scroll;
}

static enum libinput_config_status
libinput_device_config_scroll_set_natural_scroll_enabled(
		struct libinput_device *device, int enable)
{
	device->nat_calls++;
	device->nat_val = enable;
	return device->nat_status;
}

static int
libinput_device_config_left_handed_is_available(struct libinput_device *device)
{
	return device->has_left_handed;
}

static enum libinput_config_status
libinput_device_config_left_handed_set(struct libinput_device *device, int lh)
{
	device->lh_calls++;
	device->lh_val = lh;
	return device->lh_status;
}

#include "input_pointers.h"

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond, ...) do { \
	g_checks++; \
	if (!(cond)) { \
		g_failures++; \
		fprintf(stderr, "FAIL [%s:%d]: ", __FILE__, __LINE__); \
		fprintf(stderr, __VA_ARGS__); \
		fprintf(stderr, "\n"); \
	} \
} while (0)

static void
reset_logs(void)
{
	g_log_count = 0;
	g_last_log_level = -1;
	memset(g_log_buf, 0, sizeof(g_log_buf));
}

static struct libinput_device
make_device(const char *name, int tap_fingers, int nat, int lh)
{
	struct libinput_device d;

	memset(&d, 0, sizeof(d));
	d.name = name;
	d.tap_fingers = tap_fingers;
	d.has_natural_scroll = nat;
	d.has_left_handed = lh;
	d.tap_status = LIBINPUT_CONFIG_STATUS_SUCCESS;
	d.nat_status = LIBINPUT_CONFIG_STATUS_SUCCESS;
	d.lh_status = LIBINPUT_CONFIG_STATUS_SUCCESS;
	d.tap_val = (enum libinput_config_tap_state)-1;
	d.nat_val = -1;
	d.lh_val = -1;
	return d;
}

static struct device_profile
make_omitted_profile(void)
{
	struct device_profile p;

	memset(&p, 0, sizeof(p));
	p.repeat_rate = -1;
	p.repeat_delay = -1;
	p.tap = -1;
	p.natural_scroll = -1;
	p.left_handed = -1;
	return p;
}

static void
test_null_and_defaults(void)
{
	struct libinput_device dev;
	struct device_profile p;

	/* NULL device must be a safe no-op */
	reset_logs();
	p = make_omitted_profile();
	profilepointer(NULL, NULL);
	profilepointer(NULL, &p);
	CHECK(g_log_count == 0, "NULL device produced %d logs", g_log_count);

	/* NULL profile uses compiled defaults (1, 0, 0) */
	tap_to_click = 1;
	natural_scrolling = 0;
	left_handed = 0;
	dev = make_device("Test Touchpad", 3, 1, 1);
	reset_logs();
	profilepointer(&dev, NULL);
	CHECK(dev.tap_calls == 1 && dev.tap_val == LIBINPUT_CONFIG_TAP_ENABLED,
			"NULL profile tap default");
	CHECK(dev.nat_calls == 1 && dev.nat_val == 0,
			"NULL profile natural_scroll default");
	CHECK(dev.lh_calls == 1 && dev.lh_val == 0,
			"NULL profile left_handed default");
	CHECK(g_log_count == 0, "NULL profile logged unexpected errors");

	/* Alternate compiled defaults (0, 1, 1) with all-omitted profile */
	tap_to_click = 0;
	natural_scrolling = 1;
	left_handed = 1;
	dev = make_device("Test Touchpad", 2, 1, 1);
	p = make_omitted_profile();
	reset_logs();
	profilepointer(&dev, &p);
	CHECK(dev.tap_calls == 1 && dev.tap_val == LIBINPUT_CONFIG_TAP_DISABLED,
			"omitted profile tap default 0");
	CHECK(dev.nat_calls == 1 && dev.nat_val == 1,
			"omitted profile natural_scroll default 1");
	CHECK(dev.lh_calls == 1 && dev.lh_val == 1,
			"omitted profile left_handed default 1");
	CHECK(g_log_count == 0, "omitted profile logged unexpected errors");
}

static void
test_overrides_and_reload(void)
{
	struct libinput_device dev;
	struct device_profile p;

	tap_to_click = 1;
	natural_scrolling = 0;
	left_handed = 0;

	/* Full override flips every compiled default */
	dev = make_device("USB Mouse", 2, 1, 1);
	p = make_omitted_profile();
	p.tap = 0;
	p.natural_scroll = 1;
	p.left_handed = 1;
	reset_logs();
	profilepointer(&dev, &p);
	CHECK(dev.tap_calls == 1 && dev.tap_val == LIBINPUT_CONFIG_TAP_DISABLED,
			"override tap=0");
	CHECK(dev.nat_calls == 1 && dev.nat_val == 1,
			"override natural_scroll=1");
	CHECK(dev.lh_calls == 1 && dev.lh_val == 1,
			"override left_handed=1");
	CHECK(g_log_count == 0, "override logged unexpected errors");

	/* Reload back to NULL restores compiled defaults */
	profilepointer(&dev, NULL);
	CHECK(dev.tap_calls == 2 && dev.tap_val == LIBINPUT_CONFIG_TAP_ENABLED,
			"reload NULL restores tap");
	CHECK(dev.nat_calls == 2 && dev.nat_val == 0,
			"reload NULL restores natural_scroll");
	CHECK(dev.lh_calls == 2 && dev.lh_val == 0,
			"reload NULL restores left_handed");

	/* Partial overrides: only one field set, other two inherit defaults */
	dev = make_device("Touchpad", 3, 1, 1);
	p = make_omitted_profile();
	p.natural_scroll = 1;
	profilepointer(&dev, &p);
	CHECK(dev.tap_val == LIBINPUT_CONFIG_TAP_ENABLED
			&& dev.nat_val == 1 && dev.lh_val == 0,
			"partial override natural_scroll only");

	dev = make_device("Touchpad", 3, 1, 1);
	p = make_omitted_profile();
	p.left_handed = 1;
	profilepointer(&dev, &p);
	CHECK(dev.tap_val == LIBINPUT_CONFIG_TAP_ENABLED
			&& dev.nat_val == 0 && dev.lh_val == 1,
			"partial override left_handed only");

	dev = make_device("Touchpad", 3, 1, 1);
	p = make_omitted_profile();
	p.tap = 0;
	profilepointer(&dev, &p);
	CHECK(dev.tap_val == LIBINPUT_CONFIG_TAP_DISABLED
			&& dev.nat_val == 0 && dev.lh_val == 0,
			"partial override tap only");

	/* Non-zero values normalize to LIBINPUT_CONFIG_TAP_ENABLED and 1 */
	tap_to_click = 2;
	natural_scrolling = 3;
	left_handed = 4;
	dev = make_device("Touchpad", 2, 1, 1);
	profilepointer(&dev, NULL);
	CHECK(dev.tap_val == LIBINPUT_CONFIG_TAP_ENABLED
			&& dev.nat_val == 1 && dev.lh_val == 1,
			"non-zero defaults normalized");
}

static void
test_capabilities(void)
{
	struct libinput_device dev;
	struct device_profile p;

	tap_to_click = 1;
	natural_scrolling = 0;
	left_handed = 0;
	p = make_omitted_profile();
	p.tap = 0;
	p.natural_scroll = 1;
	p.left_handed = 1;

	/* Mouse without tap support skips tap setter */
	dev = make_device("Plain Mouse", 0, 1, 1);
	reset_logs();
	profilepointer(&dev, &p);
	CHECK(dev.tap_calls == 0 && dev.nat_calls == 1 && dev.lh_calls == 1,
			"no-tap device skipped tap setter");
	CHECK(dev.nat_val == 1 && dev.lh_val == 1 && g_log_count == 0,
			"no-tap device applied remaining settings");

	/* Device with only tap skips natural_scroll and left_handed */
	dev = make_device("Tap Only", 2, 0, 0);
	reset_logs();
	profilepointer(&dev, &p);
	CHECK(dev.tap_calls == 1 && dev.nat_calls == 0 && dev.lh_calls == 0,
			"tap-only device skipped unsupported setters");
	CHECK(dev.tap_val == LIBINPUT_CONFIG_TAP_DISABLED && g_log_count == 0,
			"tap-only device applied tap");

	/* Device supporting none skips all setters */
	dev = make_device("Virtual Pointer", 0, 0, 0);
	reset_logs();
	profilepointer(&dev, &p);
	CHECK(dev.tap_calls == 0 && dev.nat_calls == 0 && dev.lh_calls == 0
			&& g_log_count == 0,
			"unsupported device made zero setter calls");
}

static void
test_setter_failures(void)
{
	struct libinput_device dev;
	struct device_profile p;

	tap_to_click = 1;
	natural_scrolling = 0;
	left_handed = 0;
	p = make_omitted_profile();
	p.tap = 1;
	p.natural_scroll = 1;
	p.left_handed = 1;

	/* One failing setter logs error and does not block subsequent setters */
	dev = make_device("Flaky Pad", 3, 1, 1);
	dev.tap_status = LIBINPUT_CONFIG_STATUS_INVALID;
	reset_logs();
	profilepointer(&dev, &p);
	CHECK(dev.tap_calls == 1 && dev.nat_calls == 1 && dev.lh_calls == 1,
			"all supported setters still called after tap failure");
	CHECK(g_log_count == 1 && g_last_log_level == WLR_ERROR,
			"expected 1 WLR_ERROR log, got count=%d level=%d",
			g_log_count, g_last_log_level);
	CHECK(strstr(g_log_buf[0], "Flaky Pad") != NULL
			&& strstr(g_log_buf[0], "tap") != NULL
			&& strstr(g_log_buf[0], "invalid") != NULL,
			"unexpected tap error log: '%s'", g_log_buf[0]);

	/* All three failing log three distinct errors; NULL device name handled safely */
	dev = make_device(NULL, 2, 1, 1);
	dev.tap_status = LIBINPUT_CONFIG_STATUS_UNSUPPORTED;
	dev.nat_status = LIBINPUT_CONFIG_STATUS_INVALID;
	dev.lh_status = LIBINPUT_CONFIG_STATUS_UNSUPPORTED;
	reset_logs();
	profilepointer(&dev, &p);
	CHECK(dev.tap_calls == 1 && dev.nat_calls == 1 && dev.lh_calls == 1,
			"all 3 setters attempted on failure");
	CHECK(g_log_count == 3 && g_last_log_level == WLR_ERROR,
			"expected 3 WLR_ERROR logs, got %d", g_log_count);
	CHECK(strstr(g_log_buf[0], "unknown") != NULL && strstr(g_log_buf[0], "tap") != NULL,
			"log[0]='%s'", g_log_buf[0]);
	CHECK(strstr(g_log_buf[1], "natural_scroll") != NULL
			&& strstr(g_log_buf[1], "invalid") != NULL,
			"log[1]='%s'", g_log_buf[1]);
	CHECK(strstr(g_log_buf[2], "left_handed") != NULL
			&& strstr(g_log_buf[2], "unsupported") != NULL,
			"log[2]='%s'", g_log_buf[2]);
}

int
main(void)
{
	test_null_and_defaults();
	test_overrides_and_reload();
	test_capabilities();
	test_setter_failures();

	printf("input pointer profile tests: %d checks, %d failures\n", g_checks, g_failures);
	return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
