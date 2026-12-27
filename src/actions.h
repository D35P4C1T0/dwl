#ifndef DWL_ACTIONS_H
#define DWL_ACTIONS_H
#include "layouts/direction.h"

typedef struct {
	enum { ActionFocus, ActionSwap } kind;
	uint64_t client_id;
	DwlDirection direction;
} DirectionAction;

typedef enum { ActionChanged, ActionUnchanged, ActionInvalidTarget, ActionBlocked } ActionResult;

#endif
