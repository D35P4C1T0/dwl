/* Compositor-side window setting actions. Included by dwl.c before queries.h. */
#ifndef DWL_WINDOW_ACTIONS_H
#define DWL_WINDOW_ACTIONS_H

/* Owned by the current dispatch only. No live client mutations during validation. */
typedef struct {
	TagProfile profile;
	int floating, fullscreen, weight;
} Settings;

static ActionResult
stageresize(Settings *s, const ResizeStep *step)
{
	const Layout *lt = s->profile.lt[s->profile.sellt];
	struct resize_state cur = { s->profile.mfact, s->weight }, next;

	if (s->fullscreen || s->floating || (lt->arrange != tile && lt->arrange != centeredmaster))
		return ActionBlocked;
	next = resize_step(cur, step->horizontal, step->vertical, step->fine);
	if (next.ratio == cur.ratio && next.weight == cur.weight)
		return ActionUnchanged;
	s->profile.mfact = next.ratio;
	s->weight = next.weight;
	return ActionChanged;
}

static ActionResult
stagewindow(Settings *s, Client *c, SettingAction a)
{
	ResizeStep step = {0};
	int want;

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
		return stageresize(s, &step);

	if (a.kind == SettingFloating) {
		if (s->fullscreen || c->maximized || c->ontop)
			return ActionBlocked;
		want = a.value == ValueToggle ? !s->floating : a.value == ValueOn;
		if ((s->floating != 0) == want)
			return ActionUnchanged;
		s->floating = want;
		return ActionChanged;
	}

	want = a.value == ValueToggle ? !s->fullscreen : a.value == ValueOn;
	if ((s->fullscreen != 0) == want)
		return ActionUnchanged;
	s->fullscreen = want;
	return ActionChanged;
}

#endif
