/*
 * Standalone per-output tag state model for dwl (A0 prototype).
 * See LICENSE file for copyright and license details.
 *
 * Pure C, zero wlroots dependencies, deterministic state transitions.
 */
#ifndef DWL_TAG_STATE_H
#define DWL_TAG_STATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
	DWL_TAG_MAX_COUNT = 31,
	DWL_WORLD_MAX_OUTPUTS = 8,
	DWL_WORLD_MAX_CLIENTS = 64,
};

#define DWL_TAG_CLIENT_NONE ((DwlClientId)0)
#define DWL_TAG_OUTPUT_NONE ((DwlOutputId)0)

#define DWL_TAG_MFACT_MIN 0.1f
#define DWL_TAG_MFACT_MAX 0.9f

typedef uint64_t DwlClientId;
typedef uint64_t DwlOutputId;

typedef enum {
	DWL_TAG_OK = 0,
	DWL_TAG_NO_CHANGE,
	DWL_TAG_ERR_INVALID_ARG,
	DWL_TAG_ERR_EMPTY_MASK,
	DWL_TAG_ERR_NOT_FOUND,
	DWL_TAG_ERR_CAPACITY,
} DwlTagStatus;

typedef struct {
	uint32_t tag_count;      /* 1..DWL_TAG_MAX_COUNT */
	uint32_t layout_count;   /* >= 1 */
	uint32_t layouts[2];     /* initial primary and alternate layout indices */
	uint32_t sel_layout;     /* active slot: 0 or 1 */
	float mfact;             /* master ratio in [DWL_TAG_MFACT_MIN, DWL_TAG_MFACT_MAX] */
	int nmaster;             /* >= 0 */
	int gaps_enabled;        /* 0 or 1 */
	int gap_px;              /* >= 0 */
} DwlTagDefaults;

typedef struct {
	uint32_t layouts[2];
	uint32_t sel_layout;
	float mfact;
	int nmaster;
	int gaps_enabled;
	int gap_px;
	DwlClientId last_focus;
} DwlTagProfile;

typedef struct {
	uint32_t mask;           /* non-zero, normalized to tag_mask */
	uint32_t primary_tag;    /* 0-based index in [0, tag_count - 1]; 0 while is_all_tags */
	bool is_all_tags;        /* true iff tag_count > 1 && mask == tag_mask */
} DwlViewState;

typedef struct {
	DwlOutputId output_id;
	uint32_t tag_count;
	uint32_t tag_mask;
	uint32_t layout_count;
	DwlViewState cur;
	DwlViewState prev;
	DwlTagProfile all_profile;
	DwlTagProfile tags[DWL_TAG_MAX_COUNT];
} DwlOutputTags;

typedef struct {
	DwlClientId id;
	DwlOutputId output_id;   /* DWL_TAG_OUTPUT_NONE if detached */
	uint32_t tags;           /* non-zero normalized tag mask */
	DwlClientId parent_id;   /* DWL_TAG_CLIENT_NONE if no transient parent */
	bool is_floating;
	bool is_fullscreen;
	bool active;
} DwlTagClient;

typedef struct {
	DwlOutputTags outputs[DWL_WORLD_MAX_OUTPUTS];
	bool output_active[DWL_WORLD_MAX_OUTPUTS];
	DwlOutputId selected_output;

	DwlTagClient clients[DWL_WORLD_MAX_CLIENTS];
	DwlClientId tiling_order[DWL_WORLD_MAX_CLIENTS];
	size_t tiling_count;
	DwlClientId focus_order[DWL_WORLD_MAX_CLIENTS];
	size_t focus_count;

	DwlClientId focused_client;
} DwlTagWorld;

/* Pure mask helpers (no negative or >= 32 shifts) */
uint32_t dwl_tag_mask_all(uint32_t tag_count);
uint32_t dwl_tag_bit(uint32_t tag_index);
uint32_t dwl_tag_normalize_mask(uint32_t raw_mask, uint32_t tag_count);
bool dwl_tag_lowest_bit(uint32_t mask, uint32_t tag_count, uint32_t *out_index);
const char *dwl_tag_status_str(DwlTagStatus status);

/* Per-output tag state operations */
DwlTagStatus dwl_output_tags_init(DwlOutputTags *ot, DwlOutputId output_id,
		const DwlTagDefaults *defaults);
const DwlTagProfile *dwl_output_tags_active_profile(const DwlOutputTags *ot);
DwlTagProfile *dwl_output_tags_active_profile_mut(DwlOutputTags *ot);
const DwlTagProfile *dwl_output_tags_profile_for_tag(const DwlOutputTags *ot,
		uint32_t tag_index);

DwlTagStatus dwl_output_tags_view(DwlOutputTags *ot, uint32_t raw_mask);
DwlTagStatus dwl_output_tags_view_previous(DwlOutputTags *ot);
DwlTagStatus dwl_output_tags_view_arg(DwlOutputTags *ot, uint32_t raw_arg_ui);
DwlTagStatus dwl_output_tags_toggleview(DwlOutputTags *ot, uint32_t raw_mask);

DwlTagStatus dwl_output_tags_set_layout(DwlOutputTags *ot, uint32_t layout_id);
DwlTagStatus dwl_output_tags_toggle_layout(DwlOutputTags *ot);
DwlTagStatus dwl_output_tags_set_mfact(DwlOutputTags *ot, float value);
DwlTagStatus dwl_output_tags_adjust_mfact(DwlOutputTags *ot, float delta);
DwlTagStatus dwl_output_tags_inc_nmaster(DwlOutputTags *ot, int delta);
DwlTagStatus dwl_output_tags_set_gaps(DwlOutputTags *ot, int enabled, int gap_px);
DwlTagStatus dwl_output_tags_toggle_gaps(DwlOutputTags *ot);
DwlTagStatus dwl_output_tags_adjust_gaps(DwlOutputTags *ot, int delta);

void dwl_output_tags_record_focus(DwlOutputTags *ot, DwlClientId client_id);
void dwl_output_tags_forget_client(DwlOutputTags *ot, DwlClientId client_id);

/* Multi-output / client world model (exercises focus, tag, setmon, closemon) */
void dwl_world_init(DwlTagWorld *w);
DwlTagStatus dwl_world_add_output(DwlTagWorld *w, DwlOutputId output_id,
		const DwlTagDefaults *defaults);
DwlTagStatus dwl_world_remove_output(DwlTagWorld *w, DwlOutputId output_id);
DwlTagStatus dwl_world_select_output(DwlTagWorld *w, DwlOutputId output_id);
const DwlOutputTags *dwl_world_get_output(const DwlTagWorld *w,
		DwlOutputId output_id);
DwlOutputTags *dwl_world_get_output_mut(DwlTagWorld *w, DwlOutputId output_id);

DwlTagStatus dwl_world_map_client(DwlTagWorld *w, DwlClientId client_id,
		DwlOutputId output_id, uint32_t raw_tags, DwlClientId parent_id,
		bool is_floating, bool is_fullscreen);
DwlTagStatus dwl_world_unmap_client(DwlTagWorld *w, DwlClientId client_id);
const DwlTagClient *dwl_world_get_client(const DwlTagWorld *w,
		DwlClientId client_id);

DwlTagStatus dwl_world_focus_client(DwlTagWorld *w, DwlClientId client_id);
DwlTagStatus dwl_world_tag_client(DwlTagWorld *w, DwlClientId client_id,
		uint32_t raw_mask);
DwlTagStatus dwl_world_toggletag_client(DwlTagWorld *w, DwlClientId client_id,
		uint32_t raw_mask);
DwlTagStatus dwl_world_move_client_output(DwlTagWorld *w, DwlClientId client_id,
		DwlOutputId dst_output_id, uint32_t raw_newtags);

DwlTagStatus dwl_world_view(DwlTagWorld *w, DwlOutputId output_id,
		uint32_t raw_mask);
DwlTagStatus dwl_world_view_previous(DwlTagWorld *w, DwlOutputId output_id);
DwlTagStatus dwl_world_toggleview(DwlTagWorld *w, DwlOutputId output_id,
		uint32_t raw_mask);

DwlClientId dwl_world_resolve_focus(DwlTagWorld *w, DwlOutputId output_id);
size_t dwl_world_collect_visible(const DwlTagWorld *w, DwlOutputId output_id,
		DwlClientId *out_ids, size_t cap);
bool dwl_world_check_invariants(const DwlTagWorld *w, char *err_buf,
		size_t err_cap);

#endif /* DWL_TAG_STATE_H */
