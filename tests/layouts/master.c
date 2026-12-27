#include <stdio.h>
#include "src/layouts/master.h"

int
main(void)
{
	static const struct {
		int width, count, masters;
		float ratio;
		int expected;
	} cases[] = {
		{ 101, 2, 1, 0.5f, 51 },
		{ 101, 2, 1, 0.4f, 40 },
		{ 800, 2, 0, 0.5f, 0 },
		{ 800, 2, 2, 0.5f, 800 },
		{ 800, 2, 3, 0.5f, 800 },
		{ 800, 3, 2, 0.55f, 440 },
	};
	size_t i;

	for (i = 0; i < sizeof(cases) / sizeof(*cases); i++) {
		if (master_width(cases[i].width, cases[i].count, cases[i].masters,
				cases[i].ratio) != cases[i].expected) {
			fprintf(stderr, "master_width case %zu failed\n", i);
			return 1;
		}
	}
	return 0;
}
