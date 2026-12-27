# Per-Window Vertical Stack Weights (Task B1c)

Pure C per-window integer weights (`25..400`, default `100`, step `25`) and vertical row-height planning (`src/layouts/weights.[ch]`). No wlroots includes or horizontal geometry.

## Running Tests

```sh
make -C tests/weights test
make -C tests/weights test-sanitizers
make -C tests/weights clean
```

## Usage Example with Client Constraints Feedback

```c
#include "src/layouts/weights.h"

/* 1. Sum effective weights for each column before the resize loop: */
int64_t rem_weight[2] = {0, 0};
wl_list_for_each(c, &clients, link) {
	if (!VISIBLEON(c, m) || c->isfloating || c->isfullscreen)
		continue;
	rem_weight[col_of(c)] += layout_weight_effective(c->weight);
}

/* 2. Inside the column resize loop, feed accepted c->geom.height back into used[]: */
int w = layout_weight_effective(c->weight);
int h = layout_weight_row_height(area.height - used[col], remaining_rows,
		ygap, minimum, w, rem_weight[col]);
resize(c, (struct wlr_box){
	.x = col_x, .y = area.y + used[col], .width = col_w, .height = h,
}, 0);
used[col] += c->geom.height + ygap;
rem_weight[col] -= w;

/* 3. Adjusting a focused client's weight (e.g. +25 / -25): */
c->weight = layout_weight_adjust(c->weight, +LAYOUT_WEIGHT_STEP);
```

Feeding `c->geom.height` (after `applybounds()` enforces client min/max size hints) back into `used[col]` automatically redistributes any surplus or deficit across the remaining weighted rows in the column.
