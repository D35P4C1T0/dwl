#include <math.h>
#include "master.h"

int
master_width(int width, int count, int nmaster, float mfact)
{
	if (count <= nmaster)
		return width;
	return nmaster ? (int)roundf(width * mfact) : 0;
}

/* Drop gaps on a crowded axis before sacrificing the last usable pixels.
 * The caller reserves one content pixel and both borders per tile. */
int
tile_gap(int span, int slots, int minimum, int requested, int outer)
{
	long long spare;
	int spaces;

	if (slots < 1 || requested <= 0 || (!outer && slots == 1))
		return 0;
	spare = span - (long long)slots * minimum;
	if (spare <= 0)
		return 0;
	spaces = outer ? 2 : slots - 1;
	return spare / spaces < requested ? (int)(spare / spaces) : requested;
}
