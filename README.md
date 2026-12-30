# dwl - dwm for Wayland

Join us on our [Discord server]  
Or Matrix: [#dwl-official:matrix.org]  
Or on our IRC channel: [#dwl on Libera Chat]

dwl is a compact, hackable compositor for [Wayland] based on [wlroots]. It is
intended to fill the same space in the Wayland world that [dwm] does in X11,
primarily in terms of functionality, and secondarily in terms of
philosophy. Like [dwm], dwl is:

- Easy to understand, hack on, and extend with patches
- Compiled defaults in `config.h` and runtime gaps, shortcuts, window rules and input profiles in TOML
- Tied to as few external dependencies as possible

## Getting Started:

### Latest semi-stable [release]
This is probably where you want to start. This builds against the [wlroots]
versions currently shipping in major distributions. If your
distribution's `wlroots` version is older, use an earlier dwl [release].
The `wlroots` version against which a given `dwl` release builds is specified
with each release on the [release] page

### Upstream development branch [main]
Active development progresses on the `main` branch. The `main` branch is built
against the latest release of [wlroots]. PRs should target this branch unless they
depend on functionality that is not in the current release of `wlroots`.

### Upstream preview branch [wlroots-next]
The `wlroots-next` branch is built against the git version of [wlroots], which
is unstable and changes frequently. PRs requiring functionality from the git
version of `wlroots` should target this branch.

### Building dwl
dwl has the following dependencies:
- libinput
- wayland
- wlroots (compiled with the libinput backend)
- xkbcommon
- wayland-protocols (compile-time only)
- pkg-config and a C17 compiler for the bundled [tomlc17](src/vendor/tomlc17/) parser (compile-time only)

dwl has the following additional dependencies if XWayland support is enabled:
- libxcb
- libxcb-wm
- wlroots (compiled with X11 support)
- Xwayland (runtime only)

This fork targets **wlroots 0.21.0-dev**. The port adapts changes from
dwl’s [wlroots-next] branch and was tested with wlroots commit
`9c05a3a16c4d7fcd96845a0d396320e13e1f2c77`. If `pkg-config` can find
`wlroots-0.21`, run `make` from the dwl source directory.

To build that revision alongside a stable system installation, run these
commands from the dwl source directory with Meson and Ninja installed.
The build looks in this private prefix first and records its library path
in the executable.

```sh
src=$(mktemp -d)
git clone https://gitlab.freedesktop.org/wlroots/wlroots.git "$src/wlroots"
git -C "$src/wlroots" checkout 9c05a3a16c4d7fcd96845a0d396320e13e1f2c77
meson setup "$src/build" "$src/wlroots" --prefix="$HOME/.local/opt/wlroots-0.21" --libdir=lib -Dexamples=false
meson install -C "$src/build"
make clean && make
```

To enable XWayland, you should uncomment its flags in `config.mk`.

## Tiling and navigation

Each output remembers a layout pair, master ratio and count, gap toggle,
and last focused window per tag. Combined views use the current primary
tag while it remains visible, then the lowest visible tag. Showing all
tags has its own profile. Alt+Tab restores the previous view.

| Default keys | Action |
| --- | --- |
| Alt + arrow | Focus a geometric neighbor on this output |
| Alt + Shift + arrow | Swap tiled positions and keep focus on the same client |
| Alt + G | Toggle gaps for this profile |
| Alt + U or Alt + T | Select centered or ordinary master layout |
| Alt + minus, equals, or backslash | Decrease, increase, or reset the focused tile's row weight |
| Alt + S | Launch, raise, or hide the scratch terminal |
| Alt + A | Launch Foot or focus an existing instance |
| Alt + O | Toggle always-on-top, floating the window while pinned |
| Alt + R | Enter or finish keyboard resize mode for a tile |
| Alt + Z | Minimize the focused window |
| Alt + Shift + Z | Restore the last minimized window in this view |
| Alt + V | Toggle visibility across tags on this output |
| Alt + B | Maximize within the usable area or restore the previous placement |
| Alt + Ctrl + arrow | Move a floating window by 32 logical pixels |
| Alt + Ctrl + Shift + arrow | Resize a floating window by 32 logical pixels |
| Alt + Ctrl + C | Center a floating window |
| Alt + Ctrl + left drag | Swap with the highlighted tile on the same output |
| Alt + Ctrl + right drag | Adjust the master split horizontally |
| Alt + comma or period | Switch monitors |

These extra layout shortcuts yield to existing bindings in `keys[]`.
Swapping works in both master layouts. Fullscreen windows and transient
dialogs take priority over directional navigation.

Centered master puts the first stack window on the right, the next on
the left, then alternates. With one stack window it uses ordinary tiling.
Weights start at 100 and change by 25 within 25–400. They follow the
window until unmap and divide height among windows in the same column.

In resize mode the focused border turns orange and the layout indicator
reads `[R]`. Left and Right adjust the master share by 5 percentage points.
Up and Down increase and decrease the focused window's row weight by 25.
Hold Shift for steps of 1 percentage point or 5 weight units. Enter keeps
the changes and Escape restores both values. Changing focus ends the mode.

Minimized windows retain their original tags and stop taking up tile space.
Restore skips windows that have closed. Sticky windows keep their original
tags and floating or tiled state. Unpinning from another tag can therefore
hide the window. Maximize respects panels and restores the previous tiling
position or floating box. Scratchpads have their own visibility controls.

For picture-in-picture, use Alt+O to pin the window and Alt+V to keep
it visible across tags. Unpinning returns a previously tiled window to
tiling. Panels, fullscreen windows and the lock screen stay above pins.

Alt+A prefers a visible matching window, then one on the current output,
with recent focus breaking ties. It restores minimized matches and switches
to the window's output and lowest assigned tag when needed. To configure
other apps, define `LAUNCHERS` using the same entry format as `SCRATCHPADS`
below and bind `runorraise` with the zero-based index. Use an exact Wayland
app ID or X11 class. A launch can be retried after three seconds if no
matching window appears.

### Keyboard focus

A session lock takes priority over all desktop shortcuts. If the locker
exits unexpectedly, the session stays locked until a replacement locker
unlocks it. On unlock, a mapped top or overlay layer requesting exclusive
keyboard input gets focus before ordinary windows. While it has focus,
shortcuts go to that layer, including tag changes and launcher keys.

A modal dialog receives focus when its parent is selected. Other applications
remain accessible. Ordinary transient windows allow their parent to take
focus. Fullscreen windows and their dialogs keep priority within the current
view, including over scratchpad and run-or-raise shortcuts.

### Optional terminal swallowing

Define `SWALLOW_TERMINALS` as `1` in `config.h` and rebuild to let a
native Wayland application launched by a focused, tiled Foot terminal
temporarily occupy its tile. The terminal returns when that window closes.
Set `TERMINAL_APPID` to a different exact terminal app ID if needed.
This option defaults to off. It uses Linux process ancestry, so applications
launched through an unrelated server may open normally. Explicit tag rules,
floating windows, dialogs and other instances of the terminal are excluded.

### Scratchpads

Changing views hides scratchpads. Even the all-tags view keeps them
hidden until recalled. The default uses Foot with app ID `dwl-scratch`.
To add another, define `SCRATCHPADS` in `config.h` as a comma-separated
list of entries with unique app IDs. For example, keep Alt+S and add a
second terminal by placing this before `keys[]` and adding the indicated
binding inside it.

```c
#define SCRATCHPADS \
    { .appid = "dwl-scratch", .cmd = (const char *const[]){"foot", "--app-id=dwl-scratch", NULL} }, \
    { .appid = "notes", .cmd = (const char *const[]){"foot", "--app-id=notes", NULL} }
/* In keys[] */
{ MODKEY, XKB_KEY_n, togglescratch, {.ui = 1} },
```

The defaults are 6 logical pixels between tiles and 8 around them.
A single tiled client gets no margin or border. Floating windows retain
their borders. Set `SMART_BORDERS` to 0 to keep borders on lone tiles.

Start a split drag inside a tile. In centered mode, drag toward the nearest
outer edge to widen the master. The starting half of the output picks the
divider. Releasing a swap over a gap or another output cancels it. Alt
without Ctrl retains the original floating move and resize gestures.

Set `INNER_GAP`, `OUTER_GAP`,
`SMART_GAPS`, and `DIRECTION_WRAP` in `config.h` to customize this.
`DIM_INACTIVE` sets the black overlay opacity from `0.0f` (off) to
`1.0f` (opaque). The default is `0.15f`. Fullscreen clients stay undimmed.
See [config.def.h](config.def.h) for examples.

## Controlling a running session

On Linux, build with `make` and run `dwlctl` inside the new dwl session.
One-shot commands print one JSON reply. Errors return a nonzero exit status.
The original stdout bar feed still works.

```sh
dwlctl capabilities
dwlctl outputs
dwlctl tags
dwlctl bindings
dwlctl clients
```

Find the client with `"focused":true` in the last reply. If its ID is
`"42"`, use `dwlctl swap 42 right` to exchange tiles or
`dwlctl focus 42 left` to move focus. Directions are left, right, up
and down. The ID identifies the starting window. Refresh it after focus
changes or the window closes. IDs are decimal strings valid only for
this compositor session. A successful command with `"changed":false`
can mean there is no neighbor. Wait for `"pending":false` before
comparing geometry, which reflects the last applied transaction.

To switch tags, find the selected output ID in `dwlctl outputs`. For
output `"1"`, `dwlctl view 1 2` selects tag 2 and `dwlctl view 1 3`
shows tags 1 and 2 together. The second number is a decimal bitmask.
From tag 2, `dwlctl toggleview 1 1` adds tag 1 without replacing the
previous view. Repeat it to remove tag 1. `dwlctl previous 1` swaps
the current and previous views. All three commands require the selected
output. Masks must be nonzero, contain only configured tags and leave
at least one tag visible.

Use the selected output ID for layout and gap changes. They affect the
active tag profile. The `tags` query reports its layout symbol and
`gaps_enabled` flag. The pixel settings from `config show` stay the same.

```sh
dwlctl layout 1 centered
dwlctl gaps 1 off
dwlctl layout 1 previous
```

Layouts are `tile`, `monocle`, `centered`, `floating` and `previous`.
Here `previous` switches layout slots on the same profile. A custom build
can omit layouts from its configuration.

Use the focused client ID to change one window. For example, with a
focused tile whose ID is 42, run each command separately.

```sh
dwlctl resize 42 right
dwlctl floating 42 on
dwlctl fullscreen 42 toggle
```

`gaps`, `floating` and `fullscreen` accept `on`, `off` or `toggle`.
Repeating an explicit setting returns `"changed":false` when already set.
In tile and centered layouts, `resize` applies one normal keyboard step.
Left and right adjust the master share. Up and down change row weight,
which can affect geometry once another window shares the column. Exit
interactive resize mode before using these commands.

### Atomic updates

Use `dwlctl batch` to apply several settings together. For example, switch
output 1 to centered master, turn off its gaps and widen the master share
using focused tile 42.

```sh
dwlctl batch layout 1 centered gaps 1 off resize 42 right
```

Supply one to eight groups of three arguments, each containing a command,
ID and value. The entire request, including the `v1 ` prefix, must fit in
256 bytes. Batches accept only `layout`, `gaps`, `floating`, `fullscreen`
and `resize`. The output and focused window stay fixed during validation.

Order matters. Turning floating on before a resize would block the resize
and cancel the whole batch. In that case the reply is
`{"ok":false,"error":"blocked","failed":2}`. Step numbers start at one.
Malformed requests fail with `invalid_request` before any step runs.

Only the final state is applied. A batch that cancels its own changes
returns `"changed":false` and sends no event. The previous layout counts
as part of the state, even if the current layout stays the same.

### Watching changes

Run `dwlctl subscribe` to watch for changes. It prints a JSON line with
event `ready`, then one with event `state` when you should refresh your
queries. Changes can be combined. For example, this prints the initial
tag selection and updates it when the session changes.

```sh
dwlctl subscribe | while read -r event; do dwlctl tags; done
```

Locking the session disconnects subscribers. Restart the command after
unlocking. Slow readers can also lose their connection.

The socket at `$XDG_RUNTIME_DIR/dwl-$WAYLAND_DISPLAY.sock` is available
to **all processes running as your user**. They can read window titles
and change focus, tiles, layouts, gaps, window states and tags. They can
also request a configuration reload.
Only capabilities are available while locked.
If the runtime directory is not private or the socket cannot be created,
dwl logs a warning and continues without IPC.

## Configuration

To change gaps, shortcuts, window rules or input profiles without restarting dwl, edit
`$XDG_CONFIG_HOME/dwl/config.toml`. When `XDG_CONFIG_HOME` is unset,
empty or relative, use `$HOME/.config/dwl/config.toml`.

```toml
[gaps]
inner = 6
outer = 8
smart = true

[bindings]
"Alt+j" = "previous"
"Super+Left" = "focus-left"
"Shift+Super+Right" = "swap-right"
```

`inner` sets the spacing between tiles and `outer` sets the margin around
them. Both accept integers from 0 to 256 pixels. Set `smart = false` to
keep the margin when only one tile is visible. By default Alt+G toggles
gaps for the current profile.

The optional `[bindings]` table accepts up to 64 shortcuts. Quote each
shortcut and join the modifiers and key with `+` without spaces. Include
`Alt` or `Super`. You can also use `Ctrl` and `Shift`. Use each modifier
once, in any order. Keys can be ASCII letters, digits, `Left`, `Right`,
`Up`, `Down`, `Tab`, `Return` or `space`. Case is ignored for keys and
modifiers, so `Alt+Shift+j` and `shift+alt+J` conflict.

Actions must be lowercase. Use `previous` to switch to the previous tag
selection, `togglegaps` to toggle spacing, or `focus-` and `swap-` with
a direction (`left`, `right`, `up` or `down`). Commands cannot be launched
from this table. Run `dwlctl bindings` to see effective shortcuts. A runtime
shortcut replaces the matching normal binding. Resize mode keeps priority.

### Window placement and border colors

Add up to 32 `[[rules]]` tables to the same file. For example, open Foot
windows on tag 2, then float only those whose initial title contains
“Notes” when opening from DP-1.

```toml
[[rules]]
app_id = "foot"
tags = 2

[[rules]]
app_id = "foot"
title = "Notes"
output = "DP-1"
floating = true
move_to = "HDMI-A-1"
```

Each rule needs at least one match field and one action. All supplied
fields must match. Strings are case-sensitive and use 1–127 UTF-8 bytes
without ASCII control characters.

| Match field | Meaning |
| --- | --- |
| `app_id` | Substring of a native Wayland application ID |
| `title` | Substring of the window title |
| `role` | Exact role, `toplevel` for native windows or `WM_WINDOW_ROLE` for X11 |
| `output` | Exact connector name from `dwlctl outputs` |
| `xclass` | Substring of the class component of X11 `WM_CLASS` |

Placement actions are `floating` (boolean), `tags` (positive bitmask) and `move_to`
(output name). For example, `tags = 4` means tag 3 and `tags = 3` means
tags 1 and 2. The offline checker accepts masks through 2147483647.
The running compositor also checks the configured tag count.

Compiled rules run first. Each later matching rule overrides only the
actions it supplies. A missing or disabled destination keeps the compiled
output choice. Transient windows follow their parent, scratchpads retain
their own placement, and windows that require floating stay floating.
Placement uses the title and selected output when the window maps.
Reloading or renaming an open window leaves its placement alone.

Border colors follow the current title, app ID, X11 class or role and
the window’s current output. For example, give Foot windows a blue
focused border and switch it to orange while the title contains “Build”.

```toml
[[rules]]
app_id = "foot"
border_color = "#374151"
focus_color = "#60a5fa"

[[rules]]
app_id = "foot"
title = "Build"
focus_color = "#fb923c"
```

Use quoted opaque `"#RRGGBB"` colors. The last matching rule wins for
each color independently. Removing a match or reloading the file restores
the preceding match or compiled default. Urgency and interactive resize
highlights take priority. Colors do not make hidden borders visible.

Run `dwlctl clients` to find a window ID, then `dwlctl inspect 42` for
ID 42. The reply separates the original TOML `placement` from live
`style`. Each has ordered `matches`, their `matched_fields` and the
winning rule for each action in `winners`. Numbers count from 1 in the
rule list for that phase’s `generation`. A changed rule list advances
the generation, so placement indexes can refer to an older file.
A null winner means no TOML override. The placement flags `forced_float`
and `missing_output` explain window-type constraints and unavailable
destinations. Inspection requires an unlocked session and a live ID.

### Keyboard and pointer profiles

Run `dwlctl config show` and copy a name from `devices`. Each entry
shows a keyboard or libinput pointer, its name and the matching profile
(`null` for compiled defaults). The `device_profiles` count includes
profiles for devices that are currently unplugged.

```toml
[[devices]]
name = "*"
repeat_rate = 30
repeat_delay = 400

[[devices]]
name = "External Keyboard"
layout = "de"
repeat_rate = 0

[[devices]]
name = "Example Touchpad"
tap = true
natural_scroll = true
left_handed = false
```

Use up to 16 unique names, each 1–127 UTF-8 bytes without ASCII control
characters. Matching is exact and case-sensitive. An exact match selects
the entire profile ahead of `"*"` in any order. Omitted fields use
compiled defaults. In this example the external keyboard uses German
keys and disables repeat. Other keyboards repeat at 30 Hz after 400 ms.

Each profile needs at least one setting. Use a single XKB layout name
such as `us` or `de`, a repeat rate of 0–100 Hz and a delay of 0–5000 ms.
Pointer settings are booleans. Unsupported capabilities are skipped and
libinput setter failures are logged. Protocol-created virtual keyboards
keep their own keymaps.

Profiles apply on connection and reload. The offline checker validates
syntax and ranges. At startup and reload, dwl also compiles every named
layout, even for unplugged devices. An unavailable layout rejects the
whole configuration.

### Checking and reloading

Run `dwlctl config check` to validate the file offline. You can also check
another file with `dwlctl config check PATH`. In a running session,
`dwlctl reload` reads the compositor's own file and updates all enabled
outputs. It never runs the startup command again. Run `dwlctl config show`
to see the active gap settings and whether automatic reload is enabled.
The query reports global values even when Alt+G disables a profile's gaps.

By default, edits require an explicit reload. Start dwl with `-w` to watch
for edits, including saves that replace the file. The watcher checks every
250 ms and waits for two matching samples. It pauses during session lock,
exclusive keyboard input, grabs and interactive resizing. Invalid or missing
files leave the last settings in place. Correcting or recreating the file
resumes automatic updates.

Gaps, shortcuts, window rules and device profiles load together.
A validation failure preserves all active settings.
Each load starts from compiled defaults, so removing an override restores
the original shortcut. The file must be a regular UTF-8
file of at most 256 KiB. At startup a missing or invalid file leaves the
defaults in effect. Other settings still require editing `config.h`,
rebuilding and starting a new session.

As in the [dwm] community, we encourage users to share patches they have
created. Check out the [dwl-patches] repository!

## Running dwl

With the shipped defaults, **Alt+P** opens the first available launcher
(wmenu-run, Fuzzel, Wofi, then tofi-drun). Set `DWL_LAUNCHER` to an
executable name or path for an explicit choice. Use a wrapper for arguments.
This also applies to an existing bare `wmenu-run` binding. Custom commands
keep their arguments. Test discovery with `dwl -l` inside a running session.

**Alt+Shift+Enter** opens Foot and **Alt+Shift+Q** exits. Run `dwl -h` for
help. Fresh configurations bind **Alt+F1** to show help in Foot when dwl is
on PATH. Existing `config.h` files are preserved. Copy the F1 entry from
`config.def.h` and rebuild to add it to an existing configuration.

dwl can be run on any of the backends supported by wlroots. This means you can
run it as a separate window inside either an X11 or Wayland session, as well as
directly from a VT console. Depending on your distro's setup, you may need to
add your user to the `video` and `input` groups before you can run dwl on a
VT. If you are using `elogind` or `systemd-logind` you need to install polkit;
otherwise you need to add yourself in the `seat` group and enable/start the
seatd daemon.

When dwl is run with no arguments, it will launch the server and begin handling
any shortcuts configured in `config.h`. There is no status bar or other
decoration initially; these are instead clients that can be run within the
Wayland session. Do note that the default background color is grey. This can be
modified in `config.h`.

If you would like to run a script or command automatically at startup, you can
specify the command using the `-s` option. This command will be executed as a
shell command using `/bin/sh -c`.  It serves a similar function to `.xinitrc`,
but differs in that the display server will not shut down when this process
terminates. Instead, dwl will send this process a SIGTERM at shutdown and wait
for it to terminate (if it hasn't already). This makes it ideal for execing into
a user service manager like [s6], [anopa], [runit], [dinit], or [`systemd
--user`].

Note: The `-s` command is run as a *child process* of dwl, which means that it
does not have the ability to affect the environment of dwl or of any processes
that it spawns. If you need to set environment variables that affect the entire
dwl session, these must be set prior to running dwl. For example, Wayland
requires a valid `XDG_RUNTIME_DIR`, which is usually set up by a session manager
such as `elogind` or `systemd-logind`.  If your system doesn't do this
automatically, you will need to configure it prior to launching `dwl`, e.g.:

    export XDG_RUNTIME_DIR=/tmp/xdg-runtime-$(id -u)
    mkdir -p $XDG_RUNTIME_DIR
    dwl

### Status information

Information about selected layouts, current window title, app-id, and
selected/occupied/urgent tags is written to the stdin of the `-s` command (see
the `STATUS INFORMATION` section in `_dwl_(1)`).  This information can be used to
populate an external status bar with a script that parses the
information. Failing to read this information will cause dwl to block, so if you
do want to run a startup command that does not consume the status information,
you can close standard input with the `<&-` shell redirection, for example:

    dwl -s 'foot --server <&-'

If your startup command is a shell script, you can achieve the same inside the
script with the line

    exec <&-

To get a list of status bars that work with dwl consult our [wiki].

### (Known) Java nonreparenting WM issue
Certain IDEs don't display correctly unless an environmental variable for Java AWT
indicates that the WM is nonreparenting.

For some Java AWT-based IDEs, such as Xilinx Vivado and Microchip MPLAB X, the
following environment variable needs to be set before running the IDE or dwl:

    export _JAVA_AWT_WM_NONREPARENTING=1

## Replacements for X applications

You can find a [list of useful resources on our wiki].

## Background

dwl is not meant to provide every feature under the sun. Instead, like [dwm], it
sticks to features which are necessary, simple, and straightforward to implement
given the base on which it is built. Implemented default features are:

- Any features provided by [dwm]/Xlib: simple window borders, tags, keybindings,
  client rules, mouse move/resize. Providing a built-in status bar is an
  exception to this goal, to avoid dependencies on font rendering and/or drawing
  libraries when an external bar could work well.
- Configurable multi-monitor layout support, including position and rotation
- Configurable HiDPI/multi-DPI support
- Idle-inhibit protocol which lets applications such as mpv disable idle
  monitoring
- Provide information to external status bars via stdout/stdin
- Urgency hints via xdg-activate protocol
- Support screen lockers via ext-session-lock-v1 protocol
- Various Wayland protocols
- XWayland support as provided by wlroots (can be enabled in `config.mk`)
- Zero flickering - Wayland users naturally expect that "every frame is perfect"
- Layer shell popups (used by Waybar)
- Damage tracking provided by scenegraph API

Given the Wayland architecture, dwl has to implement features from [dwm] **and**
the xorg-server. Because of this, it is impossible to maintain the original
project goal of 2000 SLOC and have a reasonably complete compositor with
features comparable to [dwm]. However, this does not mean that the code will grow
indiscriminately. We will try to keep the code as small as possible.

Features under consideration (possibly as patches) are:

- Protocols made trivial by wlroots

Feature *non-goals* for the main codebase include:

- Client-side decoration (any more than is necessary to tell the clients not to)
- Client-initiated window management, such as move, resize, and close, which can
  be done through the compositor
- Animations and visual effects

## Acknowledgements

dwl began by extending the TinyWL example provided (CC0) by the sway/wlroots
developers. This was made possible in many cases by looking at how sway
accomplished something, then trying to do the same in as suckless a way as
possible.

Many thanks to suckless.org and the [dwm] developers and community for the
inspiration, and to the various contributors to the project, including:

- **Devin J. Pohly for creating and nurturing the fledgling project**
- Alexander Courtis for the XWayland implementation
- Guido Cella for the layer-shell protocol implementation, patch maintenance,
  and for helping to keep the project running
- Stivvo for output management and fullscreen support, and patch maintenance

Also, thanks to our current lead developers:

- @thanatos
- @guidocella

[wlroots]: https://gitlab.freedesktop.org/wlroots
[dwm]: https://dwm.suckless.org/
[`systemd --user`]: https://wiki.archlinux.org/title/Systemd/User
[#dwl on Libera Chat]: https://web.libera.chat/?channels=#dwl
[0.7-rc1]: https://codeberg.org/dwl/dwl/releases/tag/v0.7-rc1
[0.x branch]: https://codeberg.org/dwl/dwl/branches
[anopa]: https://jjacky.com/anopa/
[dinit]: https://davmac.org/projects/dinit/
[dwl-patches]: https://codeberg.org/dwl/dwl-patches
[list of useful resources on our wiki]: https://codeberg.org/dwl/dwl/wiki/Home#migrating-from-x
[main]: https://codeberg.org/dwl/dwl/src/branch/main
[wlroots-next]: https://codeberg.org/dwl/dwl/src/branch/wlroots-next
[release]: https://codeberg.org/dwl/dwl/releases
[runit]: http://smarden.org/runit/faq.html#userservices
[s6]: https://skarnet.org/software/s6/
[wlroots]: https://gitlab.freedesktop.org/wlroots/wlroots/
[wiki]: https://codeberg.org/dwl/dwl/wiki/Home#compatible-status-bars
[Discord server]: https://discord.gg/jJxZnrGPWN
[Wayland]: https://wayland.freedesktop.org/
[#dwl-official:matrix.org]: https://matrix.to/#/#dwl-official:matrix.org
