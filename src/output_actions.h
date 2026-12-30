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
stagelayout(TagProfile *p, const Layout *next)
{
	const Layout *cur = p->lt[p->sellt];

	if (!next)
		next = p->lt[p->sellt ^ 1];
	if (!next || next == cur)
		return ActionUnchanged;
	p->sellt ^= 1;
	p->lt[p->sellt] = next;
	return ActionChanged;
}

static ActionResult
stageoutput(TagProfile *p, SettingAction a)
{
	if (!a.id || !selmon || !selmon->wlr_output->enabled || selmon->id != a.id)
		return ActionInvalidTarget;

	if (a.kind == SettingLayout) {
		const Layout *next;

		if (a.value == ValuePrevious)
			return stagelayout(p, NULL);
		if (a.value != ValueTile && a.value != ValueMonocle
				&& a.value != ValueFloating && a.value != ValueCentered)
			return ActionInvalidTarget;
		next = findlayout(a.value);
		return next ? stagelayout(p, next) : ActionBlocked;
	}

	if (a.kind == SettingGaps) {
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
		return ActionChanged;
	}

	return ActionInvalidTarget;
}

#endif
