/* Strict C11 tests for src/config/device_match.c (B2k). See LICENSE. */
#include "devices.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "test_device_match:%d: %s failed\n", __LINE__, #expr); \
	exit(EXIT_FAILURE); \
} } while (0)

static struct device_profile
make_profile(const char *name, const char *layout, int rate, int delay,
		int tap, int natural, int left, int line)
{
	struct device_profile p;

	memset(&p, 0, sizeof(p));
	if (name)
		snprintf(p.name, sizeof(p.name), "%s", name);
	if (layout)
		snprintf(p.layout, sizeof(p.layout), "%s", layout);
	p.repeat_rate = rate;
	p.repeat_delay = delay;
	p.tap = tap;
	p.natural_scroll = natural;
	p.left_handed = left;
	p.line = line;
	return p;
}

static void
test_device_match(void)
{
	struct device_profiles ps;
	size_t i;

	/* NULL, empty (ignoring garbage items), and oversized counts return NULL. */
	memset(&ps, 0xAA, sizeof(ps));
	ps.count = 0;
	CHECK(device_match(NULL, "kbd") == NULL);
	CHECK(device_match(NULL, NULL) == NULL);
	CHECK(device_match(&ps, "kbd") == NULL);
	CHECK(device_match(&ps, NULL) == NULL);
	CHECK(device_match(&ps, "") == NULL);
	ps.count = CONFIG_DEVICES_MAX + 1;
	CHECK(device_match(&ps, "kbd") == NULL);
	CHECK(device_match(&ps, NULL) == NULL);

	/* Exact-only profiles: strict case-sensitive match, absent name fails. */
	memset(&ps, 0, sizeof(ps));
	ps.count = 2;
	ps.items[0] = make_profile("AT Translated Set 2 keyboard", "us", 35, 300, -1, -1, -1, 2);
	ps.items[1] = make_profile("Touchpad caf\xc3\xa9", NULL, -1, -1, 1, 1, 0, 8);
	CHECK(device_match(&ps, "AT Translated Set 2 keyboard") == &ps.items[0]);
	CHECK(device_match(&ps, "Touchpad caf\xc3\xa9") == &ps.items[1]);
	CHECK(device_match(&ps, "at translated set 2 keyboard") == NULL);
	CHECK(device_match(&ps, "AT Translated") == NULL);
	CHECK(device_match(&ps, "AT Translated Set 2 keyboard ") == NULL);
	CHECK(device_match(&ps, NULL) == NULL);
	CHECK(device_match(&ps, "") == NULL);
	CHECK(device_match(&ps, "*") == NULL);

	/* Fallback "*" before exact: exact still wins; absent/unmatched use fallback. */
	memset(&ps, 0, sizeof(ps));
	ps.count = 2;
	ps.items[0] = make_profile("*", "de", 25, 600, 0, 0, 0, 1);
	ps.items[1] = make_profile("TrackPoint", NULL, -1, -1, -1, 1, 1, 5);
	CHECK(device_match(&ps, "TrackPoint") == &ps.items[1]);
	CHECK(device_match(&ps, "trackpoint") == &ps.items[0]);
	CHECK(device_match(&ps, "Other Device") == &ps.items[0]);
	CHECK(device_match(&ps, NULL) == &ps.items[0]);
	CHECK(device_match(&ps, "") == &ps.items[0]);
	CHECK(device_match(&ps, "*") == &ps.items[0]);

	/* Exact before fallback "*": same precedence. */
	ps.items[0] = make_profile("TrackPoint", NULL, -1, -1, -1, 1, 1, 5);
	ps.items[1] = make_profile("*", "de", 25, 600, 0, 0, 0, 10);
	CHECK(device_match(&ps, "TrackPoint") == &ps.items[0]);
	CHECK(device_match(&ps, "Other Device") == &ps.items[1]);
	CHECK(device_match(&ps, NULL) == &ps.items[1]);
	CHECK(device_match(&ps, "") == &ps.items[1]);

	/* Synthetic empty-name entry never matches empty or NULL name. */
	memset(&ps, 0, sizeof(ps));
	ps.count = 1;
	ps.items[0] = make_profile("", "us", -1, -1, -1, -1, -1, 1);
	CHECK(device_match(&ps, "") == NULL);
	CHECK(device_match(&ps, NULL) == NULL);

	/* Full capacity CONFIG_DEVICES_MAX: fallback at 0, exact at last slot (15). */
	memset(&ps, 0, sizeof(ps));
	ps.count = CONFIG_DEVICES_MAX;
	ps.items[0] = make_profile("*", "us", 25, 600, -1, -1, -1, 1);
	for (i = 1; i < CONFIG_DEVICES_MAX; i++) {
		char nm[32];
		snprintf(nm, sizeof(nm), "dev-%zu", i);
		ps.items[i] = make_profile(nm, "fr", (int)i, 200, -1, -1, -1, (int)(i + 1));
	}
	CHECK(device_match(&ps, "dev-15") == &ps.items[CONFIG_DEVICES_MAX - 1]);
	CHECK(device_match(&ps, "dev-1") == &ps.items[1]);
	CHECK(device_match(&ps, "unknown") == &ps.items[0]);
	CHECK(device_match(&ps, NULL) == &ps.items[0]);
}

static void
test_devices_equal(void)
{
	struct device_profiles a, b;
	size_t i;

	/* NULL, empty (ignoring garbage tail), and oversized counts. */
	memset(&a, 0xAA, sizeof(a));
	memset(&b, 0x55, sizeof(b));
	a.count = 0;
	b.count = 0;
	CHECK(devices_equal(NULL, &b) == 0);
	CHECK(devices_equal(&a, NULL) == 0);
	CHECK(devices_equal(NULL, NULL) == 0);
	CHECK(devices_equal(&a, &b) == 1);
	a.count = CONFIG_DEVICES_MAX + 1;
	b.count = CONFIG_DEVICES_MAX + 1;
	CHECK(devices_equal(&a, &b) == 0);

	/* Order-independent equality ignoring line, trailing NUL padding, and tail slots. */
	a.count = 3;
	b.count = 3;
	a.items[0] = make_profile("*", "us", 25, 600, 1, 0, -1, 1);
	a.items[1] = make_profile("kbd", "de", 0, 0, -1, -1, -1, 10);
	a.items[2] = make_profile("mouse", NULL, -1, -1, 0, 1, 1, 20);
	b.items[0] = make_profile("mouse", NULL, -1, -1, 0, 1, 1, 99);
	b.items[1] = make_profile("*", "us", 25, 600, 1, 0, -1, 105);
	b.items[2] = make_profile("kbd", "de", 0, 0, -1, -1, -1, 200);
	b.items[1].name[5] = 'Z';
	b.items[0].layout[3] = 'Q';
	b.items[3] = make_profile("unused", "jp", 50, 500, 1, 1, 1, 300);
	CHECK(devices_equal(&a, &b) == 1);

	/* Count mismatch. */
	b.count = 2;
	CHECK(devices_equal(&a, &b) == 0);
	b.count = 3;

	/* Every semantic field difference is detected even across reordered items. */
	b = a; snprintf(b.items[1].name, sizeof(b.items[1].name), "kbd2");
	CHECK(devices_equal(&a, &b) == 0);
	b = a; snprintf(b.items[1].layout, sizeof(b.items[1].layout), "fr");
	CHECK(devices_equal(&a, &b) == 0);
	b = a; b.items[1].layout[0] = '\0';
	CHECK(devices_equal(&a, &b) == 0);
	b = a; b.items[1].repeat_rate = -1;
	CHECK(devices_equal(&a, &b) == 0);
	b = a; b.items[1].repeat_rate = 10;
	CHECK(devices_equal(&a, &b) == 0);
	b = a; b.items[1].repeat_delay = -1;
	CHECK(devices_equal(&a, &b) == 0);
	b = a; b.items[1].repeat_delay = 100;
	CHECK(devices_equal(&a, &b) == 0);
	b = a; b.items[0].tap = 0;
	CHECK(devices_equal(&a, &b) == 0);
	b = a; b.items[0].tap = -1;
	CHECK(devices_equal(&a, &b) == 0);
	b = a; b.items[0].natural_scroll = 1;
	CHECK(devices_equal(&a, &b) == 0);
	b = a; b.items[0].natural_scroll = -1;
	CHECK(devices_equal(&a, &b) == 0);
	b = a; b.items[2].left_handed = 0;
	CHECK(devices_equal(&a, &b) == 0);
	b = a; b.items[2].left_handed = -1;
	CHECK(devices_equal(&a, &b) == 0);

	/* Bijection check for synthetic duplicate entries ([X,X] != [X,Y]). */
	memset(&a, 0, sizeof(a));
	memset(&b, 0, sizeof(b));
	a.count = 2;
	b.count = 2;
	a.items[0] = make_profile("dup", "us", -1, -1, -1, -1, -1, 1);
	a.items[1] = make_profile("dup", "us", -1, -1, -1, -1, -1, 2);
	b.items[0] = make_profile("dup", "us", -1, -1, -1, -1, -1, 3);
	b.items[1] = make_profile("other", "us", -1, -1, -1, -1, -1, 4);
	CHECK(devices_equal(&a, &b) == 0);
	CHECK(devices_equal(&b, &a) == 0);
	b.items[1] = make_profile("dup", "us", -1, -1, -1, -1, -1, 5);
	CHECK(devices_equal(&a, &b) == 1);

	/* Full capacity CONFIG_DEVICES_MAX reversed order with differing lines. */
	memset(&a, 0, sizeof(a));
	memset(&b, 0, sizeof(b));
	a.count = CONFIG_DEVICES_MAX;
	b.count = CONFIG_DEVICES_MAX;
	for (i = 0; i < CONFIG_DEVICES_MAX; i++) {
		char nm[32];
		snprintf(nm, sizeof(nm), "dev-%zu", i);
		a.items[i] = make_profile(nm, "us", (int)i, (int)(i * 100),
				(int)(i % 3) - 1, (int)((i + 1) % 3) - 1, (int)((i + 2) % 3) - 1, (int)i);
		b.items[CONFIG_DEVICES_MAX - 1 - i] = make_profile(nm, "us", (int)i, (int)(i * 100),
				(int)(i % 3) - 1, (int)((i + 1) % 3) - 1, (int)((i + 2) % 3) - 1, (int)(i + 50));
	}
	CHECK(devices_equal(&a, &b) == 1);
	b.items[0].left_handed = (b.items[0].left_handed == 1) ? 0 : 1;
	CHECK(devices_equal(&a, &b) == 0);
}

int
main(void)
{
	test_device_match();
	test_devices_equal();
	puts("PASS device profile matching and order-independent equality");
	return 0;
}
