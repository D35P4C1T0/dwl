/*
 * Pure four-way geometric neighbor selection (A1b).
 * See LICENSE file for copyright and license details.
 *
 * Caller filters visibility, output, and fullscreen, then streams candidates
 * once without allocation via init/consider/finish.
 *
 * Ranking (forward: candidate center strictly ahead in dir):
 *   1. Orthogonal overlap (overlapping beats non-overlapping)
 *   2. Edge distance (smaller non-negative gap wins)
 *   3. Orthogonal center alignment (smaller |center diff| wins)
 *   4. Primary center distance (smaller delta wins)
 *   5. Stable ID tie-break (smaller candidate_id wins)
 *
 * Optional wrap fallback (used when no forward candidate exists; considers
 * candidates strictly behind in dir):
 *   1. Orthogonal overlap
 *   2. Farthest leading edge behind origin
 *   3. Orthogonal center alignment
 *   4. Farthest center behind origin
 *   5. Stable ID tie-break
 */
#ifndef DWL_LAYOUTS_DIRECTION_H
#define DWL_LAYOUTS_DIRECTION_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
	DWL_DIR_LEFT = 0,
	DWL_DIR_RIGHT,
	DWL_DIR_UP,
	DWL_DIR_DOWN,
} DwlDirection;

typedef struct {
	int x;
	int y;
	int width;
	int height;
} DwlRect;

typedef struct {
	bool active;
	uint64_t id;
	bool has_overlap;
	int64_t primary_score;
	int64_t align_score;
	int64_t center_score;
} DwlDirBest;

typedef struct {
	DwlDirection dir;
	uint64_t origin_id;
	DwlRect origin;
	bool wrap;
	bool valid;
	DwlDirBest forward;
	DwlDirBest fallback;
} DwlDirSearch;

bool dwl_dir_search_init(DwlDirSearch *s, DwlDirection dir,
		uint64_t origin_id, DwlRect origin, bool wrap);
void dwl_dir_search_consider(DwlDirSearch *s, uint64_t candidate_id,
		DwlRect candidate);
bool dwl_dir_search_finish(const DwlDirSearch *s, uint64_t *out_id);

#endif /* DWL_LAYOUTS_DIRECTION_H */
