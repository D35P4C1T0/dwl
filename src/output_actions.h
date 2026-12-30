/* Shared output layout and gap actions (A2g). Included by dwl.c before queries.h. */
#ifndef DWL_OUTPUT_ACTIONS_H
#define DWL_OUTPUT_ACTIONS_H

static const Layout *
findlayout(SettingValue value)
{
	void (*fn)(Monitor *);
	size_t i;

	if (value == ValueCentered)
		return &centered;
	if (value == ValueTile)
		fn = tile;
	else if (value == ValueMonocle)
		fn = monocle;
	else if (value == ValueFloating)
		fn = NULL;
	else
		return NULL;

	for (i = 0; i < LENGTH(layouts); i++)
		if (layouts[i].arrange == fn)
			return &layouts[i];
	return NULL;
}

static ActionResult
applylayout(const Layout *next)
{
	TagProfile *p;
	const Layout *cur;

	if (!selmon || !selmon->wlr_output->enabled)
		return ActionInvalidTarget;
	p = profile(selmon);
	cur = p->lt[p->sellt];
	if (next) {
		if (next == cur)
			return ActionUnchanged;
		p->sellt ^= 1;
		p->lt[p->sellt] = next;
	} else {
		if (!p->lt[p->sellt ^ 1] || p->lt[p->sellt ^ 1] == cur)
			return ActionUnchanged;
		p->sellt ^= 1;
	}
	snprintf(selmon->ltsymbol, LENGTH(selmon->ltsymbol), "%s", layout(selmon)->symbol);
	arrange(selmon);
	printstatus();
	return ActionChanged;
}

static ActionResult
dispatchoutput(SettingAction a)
{
	if (!a.id || !selmon || !selmon->wlr_output->enabled || selmon->id != a.id)
		return ActionInvalidTarget;

	if (a.kind == SettingLayout) {
		const Layout *next;

		if (a.value == ValuePrevious)
			return applylayout(NULL);
		if (a.value != ValueTile && a.value != ValueMonocle
				&& a.value != ValueFloating && a.value != ValueCentered)
			return ActionInvalidTarget;
		next = findlayout(a.value);
		return next ? applylayout(next) : ActionBlocked;
	}

	if (a.kind == SettingGaps) {
		TagProfile *p = profile(selmon);
		int cur = p->gaps_disabled ? 1 : 0;
		int disabled;

		if (a.value == ValueOn)
			disabled = 0;
		else if (a.value == ValueOff)
			disabled = 1;
		else if (a.value == ValueToggle)
			disabled = !cur;
		else
			return ActionInvalidTarget;
		if (disabled == cur)
			return ActionUnchanged;
		p->gaps_disabled = disabled;
		arrange(selmon);
		schedulestatus();
		return ActionChanged;
	}

	return ActionInvalidTarget;
}

#endif
