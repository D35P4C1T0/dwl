# TOML for M2

D2c compared three C parsers for D08. Select [tomlc17 R261116](https://github.com/cktan/tomlc17/tree/bfc5b9cd953daa07d095dc7e893954b2115ee8e0).
The evaluated [upstream snapshot](https://github.com/cktan/tomlc17/tree/93f6a3eedeaeba594cd6b8831222e1e036823142)
has the same source directory as that release. The parser retains locations
for semantic errors such as two bindings that resolve to the same shortcut.
M2d bundles the [release source and MIT license](../../src/vendor/tomlc17/) for offline builds.

## Evidence

| Parser | Maintenance and format | Diagnostics and ownership |
| --- | --- | --- |
| tomlc17 | Dated 2026 releases. Upstream runs TOML 1.1 tests without exclusions. | Length-delimited input. Values retain file, line and column. Free the result once with `toml_free`. |
| [toml-c](https://github.com/arp242/toml-c/tree/6a38d404184a3b399d61821dbfff229579d59a00) | December 2025 TOML 1.1 update. Its test script skips encoding and table extension cases. | Syntax errors include line and column. The tree loses locations. Free extracted strings separately from the table. |
| [tomlc99](https://github.com/cktan/tomlc99/tree/62ce93ceb713dc49909d0fef1411f9d37bef83f2) | TOML 1.0 predecessor, marked obsolete by its author. | Line in syntax errors, no retained field locations. Extracted strings need individual frees. |

All three use the MIT license. Retain the copyright and permission notice
when distributing copies or substantial portions. If bundled, keep the
upstream source, header and license together and include them in the source
archive. Compile the parser separately with C17 and standard warnings.
Keep dwl's declaration and conversion warnings enabled for local code.

With UTF-8 checking enabled, the tomlc17 sanitizer probe rejected a missing
value on line 1, a duplicate key on line 2, invalid UTF-8 in a comment and
an illegal dotted table extension. For `[gaps]` followed by `inner=6`,
the value location was line 2, column 7. A duplicate key reports only the
second line. Preserve the parser message and prepend the path. Omit unknown
locations for synthesized values. For semantic conflicts report both value
locations, the field and a correction. The toml-c unit test passed too.
The full upstream conformance suite and comma-decimal locale remain untested here.

## Proposed validation and reload

- Resolve the absolute XDG config directory or use `$HOME/.config`, then
  append `dwl/config.toml`. Use compiled defaults on first startup without
  a file. Keep the active settings if an explicit reload cannot read the file.
- Open with `O_RDONLY | O_CLOEXEC | O_NOCTTY | O_NONBLOCK` so a FIFO cannot
  stall the open before `fstat`. Require a regular file. Read at most 256 KiB
  plus one byte to detect growth. Reject oversize input, embedded NUL and
  read errors. Enable `check_utf8` once before calling `toml_parse_named`.
- Start a fresh candidate from defaults. Walk keys directly, including keys
  with literal dots. Bound collection sizes and diagnostics. Validate types,
  finite ranges, tag masks, keysyms and binding conflicts after modifier
  normalization. Copy retained strings and diagnostics before freeing the
  parse result. Share validation with offline `dwlctl config check`.
- Permit IPC reload only from the compositor's own path. Reject during lock,
  grabs or exclusive input. Prepare all fallible work before swapping state.
  Defer output modes, device settings and keymap changes until their apply
  failures can be rolled back. Retain old data until live references are
  updated. Never replay startup commands. Publish after transaction completion.
- Test missing, oversized, malformed and FIFO input, conflicting bindings,
  allocation failure and repeated valid and invalid reloads under sanitizers.
  Headless tests should verify unchanged state on rejection, lock denial,
  successful recovery, settled notifications and a single startup invocation.
