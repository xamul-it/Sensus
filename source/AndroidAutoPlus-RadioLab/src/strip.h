/* strip.h - the next turn over the map on the driver display: a sign, how far, and the street, on a veil along the upper
 * edge between the gauges. In place of the phone's own card, which covers the middle of the map.
 * One thread uses it, the one that draws the map. */
#pragma once
#include "unit.h"

enum { STRIP_X = 100, STRIP_Y = 50, STRIP_W = 440, STRIP_H = 84 };

int  strip_set(int sign, const char *distance, const char *road);     /* 1: it is there now; 0: nothing to say, so it is not */
void strip_row(int y, u32 *line, int from, int to);     /* lays it over row y of the 640 x 480 points, columns from to to-1 only */
