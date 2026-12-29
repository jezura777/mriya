# AGENTS.md — mriya

Scrolling X11 window manager (inspired by niri/i3): tiled windows sit on a
single global horizontal ribbon (one `scroll_x` for all monitors) that
scrolls horizontally. No bar, no layouts beyond the strip; everything is
configured at compile time. Workspace and ribbon order are global: one
active workspace (`workspace`) and one `ws_clients[workspace]` /
`ws_stack[workspace]` list per workspace. Column width uses the primary
monitor (`first_mon()`); `focusleft`/`focusright` and `scrollleft`/`scrollright`
wrap at the ends.

## Layout

Only two source files — do not split them without a reason:

- `mriya.c` (~2100 lines) — the entire WM: types, globals, event dispatch,
  layout, focus, key/mouse handling, `main()`.
- `config.h` — compile-time config: macros, `autostart_cmds`, `rules`,
  `keys[]`, `buttons[]`. Included **once, mid-file** at `mriya.c:98`,
  between the type definitions and the forward declarations.
- `Makefile` — single-target build; no other build system, no CI, no tests.
- `README` — user docs (build/run/install, TODO list). Not `README.md`.

Build artifacts (`mriya`, `mriya.o`) land in the repo root and are
git-ignored (`.gitignore` lists `mriya` only; `mriya.o` shows as untracked).

## Commands

```bash
make                      # build ./mriya (default CC/CFLAGS/CPPFLAGS/LDFLAGS)
make CFLAGS='-std=c99 -Wall -Wextra -pedantic'   # strict check; see Gotchas
make clean                # rm mriya.o mriya
sudo make install         # -> ${PREFIX:-/usr/local}/bin/mriya (honours DESTDIR)
sudo make uninstall
startx ./mriya            # run (needs X display; no CLI args are parsed)
```

Dependencies (from README): `libX11-devel`, `libxkbfile-devel`,
`libxkbcommon-devel`, plus optional `alsamixer` / `brightnessctl` for the
media keys in `config.h`. Only `-lX11` is linked — XKB is used via
`XkbKeycodeToKeysym` from Xlib, not libxkbcommon.

No test/lint/format targets exist. Verify changes by: (1) building,
(2) running under `startx` and exercising the changed key/mouse path,
(3) checking `git diff` against `config.h` (working tree may already be
modified — see below).

## Architecture

```
main() -> setup() -> run() -> cleanup() -> execvp(argv[0]) if restart
```

- `setup()`: `checkotherwm()` (WM check via `_NET_SUPPORTING_WM_CHECK`),
  `initatoms()`, `initcolors()`, `updategeom()`, `grabkeys()`, root-window
  event mask, `scan()` (adopt existing viewable windows), `autostart()`,
  `updateworkspaces()`.
- `run()`: `XNextEvent` loop dispatching through `handler[LASTEvent]`
  (designated-initializer table at `mriya.c:249`). `need_rekey` (SIGUSR1)
  re-grabs keys. `quit` sets `running=0`; `restartwm` also sets `restart=1`.
- `manage()` / `unmanage()`: window adoption/removal, rule-less (see below),
  `attach()`/`attachstack()` maintain `ws_clients[]`/`ws_stack[]` (strip /
  stacking order) per workspace.
- Layout is `arrange()` (== `tile()`); `monocle()` exists but is unused.
  `arrange()` lays visible tiled clients left-to-right in columns of
  `col_w` (half the usable width, min 200), full height minus
  `outer_gaps`/`TITLE_HEIGHT`, offset by `scroll_x`; invisible clients are
  pushed off-screen. `get_total_strip_width()` is the shared width math —
  keep both functions in sync. `restack()` re-raises focused client.
- `drawbar()` is a stub (`XClearWindow(dpy, root)`); `drawtitle()` draws
  only when `SHOW_TITLEBAR`. `updatestatus()` is empty.

## Config (`config.h`) contract

- Everything is `static` at file scope or a `#define`; there is no runtime
  config file. Recompile after every edit (Makefile depends
  `mriya.o: config.h`).
- `keys[]`/`buttons[]` are arrays of `Key`/`Button` structs
  `{mod, keysym/button, func(const char *arg), arg}`. Use the `KEY(...)`
  macro; `TAGKEYS(KEY, TAG)` expands to 4 bindings (view/toggleview/tag/
  toggletag). `arg` is a **string literal or `NULL`**; handlers parse
  `arg[0]` (e.g. `view`/`tag` do `arg[0] - '0'`, `focusmon`/`tagmon` check
  `'-'`/`'+'`, `setgaps` checks `'0'`/`'-'`/`'+'`), and `spawn()` runs
  `arg` via `/bin/sh -c`. Adding a binding needs a forward declaration in
  the `config.h` declaration block (lines 85–106) *and* the definition in
  `mriya.c`.
- `autostart_cmds` + `AUTOSTART_LEN` (sizeof ratio) — each entry is one
  shell command, forked via `spawn()`. Hardware-specific entries
  (`xrandr`, `setxkbmap`) live here, not in code.
- `rules[]` (`{class, instance, title, tags, isfloating, monitor}`) and
  `Layout`/`layouts[]` are **defined but never read** anywhere in
  `mriya.c` — editing them changes nothing. `manage()` hard-codes
  `STATE_MAXIMIZED`, global `workspace`, and `first_mon()` width.
- Colours are `#define`d hex strings, resolved once in `initcolors()`.
  `TITLE_ACTIVE_*` aliases `SEL_BG`/`NORM_*` — change the base, not the
  alias. `MODKEY` is `Mod4Mask` (Super).

## Core model

- `Client`: `window` + optional `frame` (titlebar parent, only when
  `SHOW_TITLEBAR` and not panel/transient), `state`
  (`STATE_NORMAL`/`FLOATING`/`MAXIMIZED`/`FULLSCREEN`, plus `prev_state`),
  `workspace` (0..`MAX_WORKSPACES-1` = 10), `orig_*` saved geometry for
  floating/maximizing, `ispanel` (dock-type windows, raised and unframed).
- `Monitor`: discovered via RANDR `XRRGetMonitors` in `updategeom()`
  (deduped by rect, `MAX_MONITORS` 32, `DisplayWidth`/`DisplayHeight`
  fallback); objects preserved by index so `Client.monitor` stays valid.
  `focusmon`/`tagmon`/`sendmon` traverse `next`/`prev`.
  `lastsel[10]` remembers the last focused client per workspace.
- Visibility is `ISVISIBLE(C)` = `C->workspace == workspace`
  (single-workspace view; no tag sets). `ws_up`/`ws_down`/`view`/
  `toggleview` switch the global workspace via
  `sync_workspace()` and `restack_all()`; hidden clients move to global
  off-screen (`-width-1`, `-height-TITLE_HEIGHT-1`), never just left of
  their own monitor (that lands on the neighbouring monitor).
- `inner_gaps`/`outer_gaps` are runtime-mutable globals (initialized from
  `INNER_GAP`/`OUTER_GAP`) via `setgaps` (`+`/`-` ±2, `0` resets); they are
  not the `config.h` macros after startup.
- `spawn()` forks, closes the X connection, `setsid()`, `execlp("/bin/sh")`;
  `sigchld` reaps. `die()` prints and exits.

## Conventions

- Lowercase `static` functions, one-letter-ish names (`focus`, `view`,
  `zoom`, `tag`) — dwm-style. All globals and functions are `static`;
  the only non-static symbol is `main()`.
- K&R-ish C99 (no `//`-only comments everywhere; `/* */` mixed), 4-space
  indent, braces on new lines for `if`/`for` in most places.
- `LENGTH(X)` macro for array sizes; `CLEANMASK()` normalizes modifiers
  (strips `LockMask`/numlock) before comparing key/mouse events.
- Event handlers take `XEvent *` and cast to the specific `x*` union member.

## Gotchas

- `config.h` is included mid-`mriya.c`, so it can only use types/functions
  declared **above** line 98 (`Client`, `Monitor`, `Key`, `Button`, `Rule`,
  `Layout`, `tile`/`monocle` prototypes). Anything else needs a forward
  declaration in `config.h` itself.
- Dead code, confirmed by `-Wall -Wextra`: `tile`, `monocle`,
  `scrollleft`, `scrollright`, `wintomon`, `Layout`/`layouts`, `rules`,
  plus `SCROLL_WHEEL_WS` (defined in `config.h`, never tested in
  `mriya.c`). Don't wire them up without a binding.
- `FOCUS_ON_MOUSE_HOVER` (default `0`) gates only `enternotify()`:
  `1` = hover focuses; `0` = hover is inert, focus only via keyboard
  (`focusleft`/`focusright`/`view`/`ws_*`) or `buttonpress()` on a
  window/frame that is not already `selmon->sel` (clicking the focused
  window is a no-op). `_NET_ACTIVE_WINDOW` and new-window `manage()`
  still focus regardless.
- `MAX_CLIENTS` (256) caps the `tiled[]` stack array in `arrange()`/
  `get_total_strip_width()`; extra visible clients are silently dropped.
- `MAX_WORKSPACES` (10) bounds `lastsel[]` and workspace parsing; `view`
  with `NULL` toggles between workspace 0 and 1 only.
- `setgaps` clamps gaps at 0; `clamp_scroll()` clamps global `scroll_x`
  against `display_span()` (max_right − min_x across monitors) and
  `STRIP_ALIGN` only matters when the strip is narrower than the display.
- `Makefile` has no default `CFLAGS`: plain `make` compiles with the
  compiler's defaults. Strict flags produce only warnings (unused params,
  sign-compare, dead functions) — not errors.
- `mriya.o` is untracked and `mriya` is ignored; a fresh `make clean && make`
  is the only reliable rebuild check. `git status` may show a pre-existing
  uncommitted `config.h` diff (author's local tuning) — preserve it unless
  told otherwise.
