/* Map a managed X11 window with both WM_CLASS and WM_WINDOW_ROLE set. */
#include <stdlib.h>
#include <unistd.h>
#include <xcb/xcb.h>

int
main(void)
{
	static const char wmclass[] = "probe\0DwlRuleProbe";
	static const char changed[] = "probe\0NextClass";
	static const char role[] = "WM_WINDOW_ROLE";
	xcb_connection_t *conn = xcb_connect(NULL, NULL);
	xcb_screen_t *screen;
	xcb_window_t window;
	char byte;
	xcb_intern_atom_reply_t *atom;

	if (xcb_connection_has_error(conn))
		return 1;
	screen = xcb_setup_roots_iterator(xcb_get_setup(conn)).data;
	window = xcb_generate_id(conn);
	xcb_create_window(conn, XCB_COPY_FROM_PARENT, window, screen->root,
			0, 0, 320, 200, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT,
			screen->root_visual, XCB_CW_BACK_PIXEL, &screen->white_pixel);
	atom = xcb_intern_atom_reply(conn,
			xcb_intern_atom(conn, 0, sizeof(role) - 1, role), NULL);
	if (!atom)
		return 1;
	xcb_change_property(conn, XCB_PROP_MODE_REPLACE, window, XCB_ATOM_WM_CLASS,
			XCB_ATOM_STRING, 8, sizeof(wmclass), wmclass);
	xcb_change_property(conn, XCB_PROP_MODE_REPLACE, window, atom->atom,
			XCB_ATOM_STRING, 8, 6, "editor");
	xcb_map_window(conn, window);
	xcb_flush(conn);
	while (read(STDIN_FILENO, &byte, 1) > 0) {
		if (byte == 'r')
			xcb_change_property(conn, XCB_PROP_MODE_REPLACE, window, atom->atom,
					XCB_ATOM_STRING, 8, 6, "viewer");
		if (byte == 'c')
			xcb_change_property(conn, XCB_PROP_MODE_REPLACE, window, XCB_ATOM_WM_CLASS,
					XCB_ATOM_STRING, 8, sizeof(changed), changed);
		xcb_flush(conn);
	}
	free(atom);
	xcb_disconnect(conn);
	return 0;
}
