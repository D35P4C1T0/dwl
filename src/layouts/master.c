#include <math.h>
#include "master.h"

int
master_width(int width, int count, int nmaster, float mfact)
{
	if (count <= nmaster)
		return width;
	return nmaster ? (int)roundf(width * mfact) : 0;
}
