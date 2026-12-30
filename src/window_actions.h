/* Compositor-side window setting actions. Included by dwl.c before queries.h. */
#ifndef DWL_WINDOW_ACTIONS_H
#define DWL_WINDOW_ACTIONS_H

static ActionResult
applyresizestep(Client *c, const ResizeStep *step)
{
	Monitor *m = c ? c->mon : NULL;
	TagProfile *p;
	struct resize_state cur, next;

	if (!m || !step || !m->wlr_output->enabled)
		return ActionInvalidTarget;
	if (c->isfullscreen || c->isfloating
			|| (layout(m)->arrange != tile && layout(m)->arrange != centeredmaster))
		return ActionBlocked;

	p = profile(m);
	cur = (struct resize_state){ p->mfact, c->weight };
	next = resize_step(cur, step->horizontal, step->vertical, step->fine);
	if (next.ratio == cur.ratio && next.weight == cur.weight)
		return ActionUnchanged;

	p->mfact = next.ratio;
	c->weight = next.weight;
	layout(m)->arrange(m);
	transactionschedule();
	return ActionChanged;
}

static ActionResult
dispatchwindow(SettingAction a)
{
	Client *c = focused_client;
	ResizeStep step = { 0, 0, 0 };
	int want = 0;

	if (controlblocked())
		return ActionBlocked;

	switch (a.kind) {
	case SettingFloating:
	case SettingFullscreen:
		if (a.value != ValueOff && a.value != ValueOn && a.value != ValueToggle)
			return ActionInvalidTarget;
		break;
	case SettingResize:
		if (a.value == ValueLeft)
			step.horizontal = -1;
		else if (a.value == ValueRight)
			step.horizontal = 1;
		else if (a.value == ValueUp)
			step.vertical = 1;
		else if (a.value == ValueDown)
			step.vertical = -1;
		else
			return ActionInvalidTarget;
		break;
	default:
		return ActionInvalidTarget;
	}

	if (!a.id || !c || c->id != a.id || !selmon || !selmon->wlr_output->enabled
			|| !VISIBLEON(c, selmon) || !client_surface(c) || !client_surface(c)->mapped)
		return ActionInvalidTarget;
	if (seat->keyboard_state.focused_surface != client_surface(c) || !windowaction(c))
		return ActionBlocked;

	if (a.kind == SettingResize)
		return applyresizestep(c, &step);

	if (a.kind == SettingFloating) {
		if (c->isfullscreen || c->maximized || c->ontop)
			return ActionBlocked;
		want = a.value == ValueToggle ? !c->isfloating : a.value == ValueOn;
		if ((c->isfloating != 0) == want)
			return ActionUnchanged;
		setfloating(c, want);
		return ActionChanged;
	}

	want = a.value == ValueToggle ? !c->isfullscreen : a.value == ValueOn;
	if ((c->isfullscreen != 0) == want)
		return ActionUnchanged;
	setfullscreen(c, want);
	return ActionChanged;
}

#endif
