/* Per-device libinput pointer profile application (C2k).
 * Included by dwl.c immediately before createpointer. */
#ifndef DWL_INPUT_POINTERS_H
#define DWL_INPUT_POINTERS_H

static void
logpointerfailure(struct libinput_device *device, const char *setting,
		enum libinput_config_status status)
{
	const char *name = libinput_device_get_name(device);
	const char *err = libinput_config_status_to_str(status);

	wlr_log(WLR_ERROR, "pointer '%s': failed to apply %s (%s)",
			name ? name : "unknown", setting, err ? err : "error");
}

static void
profilepointer(struct libinput_device *device, const struct device_profile *profile)
{
	enum libinput_config_status status;
	int tap, nat, lh;

	if (!device)
		return;

	tap = (profile && profile->tap >= 0) ? (profile->tap != 0) : (tap_to_click != 0);
	nat = (profile && profile->natural_scroll >= 0)
			? (profile->natural_scroll != 0) : (natural_scrolling != 0);
	lh = (profile && profile->left_handed >= 0)
			? (profile->left_handed != 0) : (left_handed != 0);

	if (libinput_device_config_tap_get_finger_count(device) > 0) {
		status = libinput_device_config_tap_set_enabled(device,
				tap ? LIBINPUT_CONFIG_TAP_ENABLED : LIBINPUT_CONFIG_TAP_DISABLED);
		if (status != LIBINPUT_CONFIG_STATUS_SUCCESS)
			logpointerfailure(device, "tap", status);
	}

	if (libinput_device_config_scroll_has_natural_scroll(device)) {
		status = libinput_device_config_scroll_set_natural_scroll_enabled(device, nat);
		if (status != LIBINPUT_CONFIG_STATUS_SUCCESS)
			logpointerfailure(device, "natural_scroll", status);
	}

	if (libinput_device_config_left_handed_is_available(device)) {
		status = libinput_device_config_left_handed_set(device, lh);
		if (status != LIBINPUT_CONFIG_STATUS_SUCCESS)
			logpointerfailure(device, "left_handed", status);
	}
}

#endif
