#ifndef DWL_ACTIONS_H
#define DWL_ACTIONS_H
#include "layouts/direction.h"

typedef struct {
	enum { ActionFocus, ActionSwap } kind;
	uint64_t client_id;
	DwlDirection direction;
} DirectionAction;

typedef enum { ActionChanged, ActionUnchanged, ActionInvalidTarget, ActionBlocked } ActionResult;

typedef enum {
	SettingLayout, SettingGaps, SettingFloating, SettingFullscreen, SettingResize
} SettingKind;

typedef enum {
	ValueOff, ValueOn, ValueToggle,
	ValueTile, ValueMonocle, ValueFloating, ValueCentered, ValuePrevious,
	ValueLeft, ValueRight, ValueUp, ValueDown
} SettingValue;

typedef struct {
	SettingKind kind;
	uint64_t id;
	SettingValue value;
} SettingAction;

#endif
