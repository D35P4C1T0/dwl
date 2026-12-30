/* Compositor-side v1 adapters. Included by dwl.c after the configuration. */
#include "json.h"
#include "server.h"

static const char *
bindingname(const Key *key)
{
#define BINDING(fn) if (key->func == fn) return #fn
	BINDING(focusdir);
	BINDING(swapdir);
	BINDING(spawn);
	BINDING(focusstack);
	BINDING(incnmaster);
	BINDING(setmfact);
	BINDING(zoom);
	BINDING(view);
	BINDING(toggleview);
	BINDING(tag);
	BINDING(toggletag);
	BINDING(killclient);
	BINDING(setlayout);
	BINDING(togglefloating);
	BINDING(togglefullscreen);
	BINDING(focusmon);
	BINDING(tagmon);
	BINDING(quit);
	BINDING(chvt);
	BINDING(runorraise);
	BINDING(toggleontop);
	BINDING(resizemode);
	BINDING(resizearrow);
	BINDING(minimize);
	BINDING(togglesticky);
	BINDING(togglemaximized);
	BINDING(setweight);
	BINDING(floatkey);
	BINDING(togglegaps);
	BINDING(togglescratch);
#undef BINDING
	return "custom";
}

static void
writebinding(struct json *j, int first, const char *mode, uint32_t mod,
		xkb_keysym_t sym, const char *action)
{
	char name[128];

	json_printf(j, "%s{\"mode\":\"%s\",\"modifiers\":%u,\"key\":",
			first ? "" : ",", mode, mod);
	json_string(j, xkb_keysym_get_name(sym, name, sizeof(name)) > 0 ? name : "");
	json_printf(j, ",\"action\":\"%s\"}", action);
}

static void
writebindings(struct json *j)
{
	const Key *sets[] = { keys, layoutkeys, resizekeys };
	const Key *ends[] = { END(keys), END(layoutkeys), END(resizekeys) };
	const Key *k, *earlier;
	size_t i;
	int first = 1;

	for (i = 0; i < shortcut_count && !j->failed; i++) {
		writebinding(j, first, "normal", shortcuts[i].mod, shortcuts[i].sym,
				config_action_name(shortcuts[i].action));
		first = 0;
	}
	for (i = 0; i < LENGTH(sets); i++) {
		for (k = sets[i]; k < ends[i] && !j->failed; k++) {
			if (!k->func || (sets[i] != resizekeys && shortcutfor(k->mod, k->keysym)))
				continue;
			if (sets[i] == layoutkeys) {
				for (earlier = keys; earlier < END(keys); earlier++)
					if (earlier->func && CLEANMASK(earlier->mod) == CLEANMASK(k->mod)
							&& earlier->keysym == k->keysym)
						break;
				if (earlier != END(keys))
					continue;
			}
			writebinding(j, first, sets[i] == resizekeys ? "resize" : "normal",
					k->mod, k->keysym, bindingname(k));
			first = 0;
		}
	}
}

static void
writebox(struct json *j, struct wlr_box b)
{
	json_printf(j, "{\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d}", b.x, b.y, b.width, b.height);
}

static ActionResult
controlview(const struct ipc_request *request)
{
	if (!selmon || !selmon->wlr_output->enabled || selmon->id != request->id
			|| (request->op == IPC_PREVIOUS ? request->mask != 0
				: !request->mask || (request->mask & ~selmon->views.tag_mask)))
		return ActionInvalidTarget;
	if (controlblocked())
		return ActionBlocked;
	return changeview(request->mask, request->op == IPC_TOGGLEVIEW);
}

static void
controlreload(struct json *j)
{
	struct config_error error;
	ActionResult result = reloadconfig(&error, 0);

	if (result == ActionBlocked) {
		json_printf(j, "{\"ok\":false,\"error\":\"blocked\"}");
	} else if (result == ActionInvalidTarget) {
		json_printf(j, "{\"ok\":false,\"error\":\"config\",\"path\":");
		json_string(j, error.path);
		json_printf(j, ",\"line\":%d,\"message\":", error.line);
		json_string(j, error.message);
		json_printf(j, "}");
	} else {
		json_printf(j, "{\"ok\":true,\"changed\":%s}", result == ActionChanged ? "true" : "false");
	}
}

/* Rule indexes refer to the rule generation for their phase. */
static void
writewinner(struct json *j, const char *name, unsigned index)
{
	json_printf(j, "\"%s\":", name);
	if (index)
		json_printf(j, "%u", index);
	else
		json_printf(j, "null");
}

static void
writematches(struct json *j, uint32_t mask, const uint8_t *saved)
{
	static const char *const fields[] = { "app_id", "title", "role", "output", "xclass" };
	unsigned i, k, bits;
	int first = 1;

	json_printf(j, "\"matches\":[");
	for (i = 0; i < CONFIG_RULES_MAX; i++) {
		if (!(mask & (UINT32_C(1) << i)))
			continue;
		json_printf(j, "%s%u", first ? "" : ",", i + 1);
		first = 0;
	}
	json_printf(j, "],\"matched_fields\":{");
	first = 1;
	for (i = 0; i < CONFIG_RULES_MAX; i++) {
		int comma = 0;

		if (!(mask & (UINT32_C(1) << i)))
			continue;
		bits = saved ? saved[i] : matchfields(&placement_rules.items[i]);
		json_printf(j, "%s\"%u\":[", first ? "" : ",", i + 1);
		first = 0;
		for (k = 0; k < LENGTH(fields); k++) {
			if (!(bits & (1u << k)))
				continue;
			json_printf(j, "%s\"%s\"", comma ? "," : "", fields[k]);
			comma = 1;
		}
		json_printf(j, "]");
	}
	json_printf(j, "}");
}

static void
writeinspect(struct json *j, Client *c)
{
	struct rule_context ctx = rulecontext(c, c->mon);
	struct rule_trace style = rule_trace(&placement_rules, &ctx);
	const struct rule_trace *p = &c->placement_trace;

	json_printf(j, "{\"ok\":true,\"id\":\"%"PRIu64"\",\"output\":", c->id);
	json_string(j, ctx.output);
	json_printf(j, ",\"role\":");
	json_string(j, ctx.role);
	json_printf(j, ",\"xclass\":");
	json_string(j, ctx.xclass);
	json_printf(j, ",\"placement\":{\"generation\":%"PRIu64",", c->placement_generation);
	writematches(j, p->placement_matches, c->placement_fields);
	json_printf(j, ",\"winners\":{");
	writewinner(j, "floating", p->floating);
	json_printf(j, ",");
	writewinner(j, "tags", p->tags);
	json_printf(j, ",");
	writewinner(j, "move_to", p->move_to);
	json_printf(j, "},\"forced_float\":%s,\"missing_output\":%s},",
			c->forced_float ? "true" : "false", c->missing_output ? "true" : "false");
	json_printf(j, "\"style\":{\"generation\":%"PRIu64",", rules_generation);
	writematches(j, style.style_matches, NULL);
	json_printf(j, ",\"winners\":{");
	writewinner(j, "border_color", style.border_color);
	json_printf(j, ",");
	writewinner(j, "focus_color", style.focus_color);
	json_printf(j, "},\"border_color\":");
	if (style.border_color)
		json_string(j, stylecolor(style.border_color, 0));
	else
		json_printf(j, "null");
	json_printf(j, ",\"focus_color\":");
	if (style.focus_color)
		json_string(j, stylecolor(style.focus_color, 1));
	else
		json_printf(j, "null");
	json_printf(j, "}}");
}

static int
controlrequest(const struct ipc_request *request, struct json *j)
{
	Client *c;
	Monitor *m;
	ActionResult result;
	size_t failed = 0;
	int first = 1;
	int view_action = request->op == IPC_VIEW || request->op == IPC_TOGGLEVIEW
			|| request->op == IPC_PREVIOUS;
	const char *field;

	if (request->op == IPC_CAPABILITIES) {
		json_printf(j, "{\"ok\":true,\"version\":1,\"queries\":[\"clients\",\"outputs\","
				"\"tags\",\"bindings\",\"capabilities\",\"config show\",\"inspect\"],"
				"\"actions\":[\"focus\",\"swap\",\"view\",\"toggleview\",\"previous\",\"reload\","
				"\"layout\",\"gaps\",\"floating\",\"fullscreen\",\"resize\",\"batch\"],\"events\":[\"state\"]}");
		return 0;
	}
	if (locked) {
		json_printf(j, "{\"ok\":false,\"error\":\"locked\"}");
		return 0;
	}
	if (request->op == IPC_INSPECT) {
		wl_list_for_each(c, &clients, link) {
			if (c->id == request->id) {
				writeinspect(j, c);
				return 0;
			}
		}
		json_printf(j, "{\"ok\":false,\"error\":\"invalid_target\"}");
		return 0;
	}
	if (request->op == IPC_CONFIG_SHOW) {
		ProfileInput *input;

		json_printf(j, "{\"ok\":true,\"watching\":%s,\"gaps\":{"
				"\"inner\":%d,\"outer\":%d,\"smart\":%s},\"device_profiles\":%zu,\"devices\":[",
				config_timer ? "true" : "false", gaps.inner, gaps.outer,
				gaps.smart ? "true" : "false", device_profiles.count);
		wl_list_for_each(input, &profile_inputs, link) {
			struct wlr_input_device *d = input->device;
			const struct device_profile *p = device_match(&device_profiles, d->name);
			json_printf(j, "%s{\"type\":\"%s\",\"name\":", first ? "" : ",",
					d->type == WLR_INPUT_DEVICE_KEYBOARD ? "keyboard" : "pointer");
			first = 0;
			json_string(j, d->name);
			json_printf(j, ",\"profile\":");
			if (p)
				json_string(j, p->name);
			else
				json_printf(j, "null");
			json_printf(j, "}");
		}
		json_printf(j, "]}");
		return 0;
	}
	if (request->op == IPC_RELOAD) {
		controlreload(j);
		return 0;
	}
	if (request->op == IPC_SUBSCRIBE)
		return 1;
	if (request->op == IPC_SWAP || request->op == IPC_FOCUS || view_action
			|| request->op == IPC_SETTING || request->op == IPC_BATCH) {
		if (request->op == IPC_BATCH)
			result = dispatchsettings(request->batch, request->count, &failed);
		else if (request->op == IPC_SETTING)
			result = dispatchsetting((SettingAction){ request->kind, request->id, request->value });
		else if (view_action)
			result = controlview(request);
		else
			result = dispatchdirection((DirectionAction){
				request->op == IPC_SWAP ? ActionSwap : ActionFocus, request->id, request->direction });
		if (result == ActionBlocked || result == ActionInvalidTarget) {
			json_printf(j, "{\"ok\":false,\"error\":\"%s\"",
					result == ActionBlocked ? "blocked" : "invalid_target");
			if (failed)
				json_printf(j, ",\"failed\":%zu", failed);
			json_printf(j, "}");
		} else
			json_printf(j, "{\"ok\":true,\"changed\":%s}", result == ActionChanged ? "true" : "false");
		return 0;
	}

	field = request->op == IPC_CLIENTS ? "clients" : request->op == IPC_OUTPUTS ? "outputs"
			: request->op == IPC_TAGS ? "tags" : "bindings";
	json_printf(j, "{\"ok\":true,\"pending\":%s,\"%s\":[",
			transaction_idle || transaction_waiting ? "true" : "false", field);
	if (request->op == IPC_BINDINGS) {
		writebindings(j);
	} else if (request->op == IPC_CLIENTS) {
		wl_list_for_each(c, &clients, link) {
			if (j->failed)
				break;
			json_printf(j, "%s{\"id\":\"%"PRIu64"\",\"output\":", first ? "" : ",", c->id);
			if (c->mon)
				json_printf(j, "\"%"PRIu64"\"", c->mon->id);
			else
				json_printf(j, "null");
			json_printf(j, ",\"app_id\":");
			json_string(j, client_get_appid(c));
			json_printf(j, ",\"title\":");
			json_string(j, client_get_title(c));
			json_printf(j, ",\"tags\":%u,\"focused\":%s,\"visible\":%s,\"floating\":%s,"
					"\"fullscreen\":%s,\"minimized\":%s,\"geometry\":", c->tags,
					c == focused_client ? "true" : "false", VISIBLEON(c, c->mon) ? "true" : "false",
					c->isfloating ? "true" : "false", c->isfullscreen ? "true" : "false",
					c->minimized ? "true" : "false");
			writebox(j, c->current);
			json_printf(j, "}");
			first = 0;
		}
	} else {
		wl_list_for_each(m, &mons, link) {
			json_printf(j, "%s{\"%s\":\"%"PRIu64"\"", first ? "" : ",",
					request->op == IPC_OUTPUTS ? "id" : "output", m->id);
			if (request->op == IPC_OUTPUTS) {
				json_printf(j, ",\"name\":");
				json_string(j, m->wlr_output->name);
				json_printf(j, ",\"enabled\":%s,\"selected\":%s,\"geometry\":",
						m->wlr_output->enabled ? "true" : "false", m == selmon ? "true" : "false");
				writebox(j, m->m);
			} else {
				json_printf(j, ",\"count\":%u,\"current\":%u,\"previous\":%u,\"layout\":",
						m->views.tag_count, m->views.cur.mask, m->views.prev.mask);
				json_string(j, layout(m)->symbol);
				json_printf(j, ",\"gaps_enabled\":%s", profile(m)->gaps_disabled ? "false" : "true");
			}
			json_printf(j, "}");
			first = 0;
		}
	}
	json_printf(j, "]}");
	return 0;
}
