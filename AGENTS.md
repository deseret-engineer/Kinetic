# AGENTS.md — Kinetic

Notes for coding agents. `README.md` is the user guide;
`modules/wall/WALLPAPERS.md` is the wallpaper-format reference; `MODULES.md`
is the module author's guide (manifest, commands, what Kinetic gives modules).

## What it is

Kinetic is a look-and-feel suite for Omarchy (Arch + Hyprland + the Quickshell
"Omarchy shell"). Its parts are modules: `wall` (the `kinetic-wall` C engine:
live wallpapers and the glass under the bar), `bar` (a floating pill bar, built
as hooks on Omarchy's stock bar rather than a fork), `glass` (window glass, a
Hyprland plugin), `light`, `motion` and `preset`, all driven by one CLI and one
Quickshell app.

It ships as one Omarchy shell plugin, `deseret-engineer.kinetic`: this repository's
top folder is the plugin (`manifest.json`: kinds `bar-widget` + `service`), cloned to
`~/.config/omarchy/plugins/deseret-engineer.kinetic` by `omarchy plugin add`. The shell
loads the panel and app from there, and `kinetic` runs from there (`KINETIC_HOME`).
What cannot run from there (the engine, the Hyprland plugin, the pill bar, the user
service, menu rows, hooks) is installed by `kinetic setup`, asked once from the app.

## Layout

```
manifest.json             the Omarchy plugin: id deseret-engineer.kinetic, entry points shell/kinetic/Panel.qml + App.qml
kinetic                   dispatcher: kinetic <module> ... | setup | app | panel | status | reload | update | settings | uninstall
lib/kinetic.sh            the module toolkit: facts snapshot (shared per command), engine/bar/module helpers,
                          Hyprland toggles, confirm, notify. Modules use these instead of each re-checking
lib/modman.py             module manager: manifests, dependency order, install/remove from links, folders, archives
lib/wallman.py            wallpapers: kinetic wall add <link|folder|archive> (one or a collection, compiled first) / remove / added
lib/setup.sh              kinetic setup: builds and installs what runs outside the plugin (engine, Hyprland plugin, kinetic.bar,
                          unit, wrappers, menu, hooks), moves 0.1 over; status | auto (the app at start) | sync (after updates)
lib/setup.py              setup's state: the plugin's fingerprint, ready/needed/outdated/running/failed, install.json, setup.json
lib/uninstall.sh          kinetic uninstall / ./uninstall.sh; kept in ~/.local/share/kinetic/uninstall for --if-removed
lib/update.py             kinetic update: status / check / branches / apply, in place on the plugin's git checkout
lib/settings.py           kinetic settings: the app's own settings (update branch, daily check), shaped like module options
lib/schema.js             normalize()/items() over any module's schema.json; used by the bar and the panel; pure
lib/schema.py             the same for the command line; tests/schema.test.js keeps the two identical
modules/<name>/module.sh  one per module; answers active|enable|disable
modules/<name>/module.json its manifest: name, version, icon, order, requires (+ source links), pages, engineGroups
modules/glass/            the glass switch and one look for bar + windows (bar options and engine window_* options); `kinetic glass plugin`
modules/glass/plugin/     kinetic-glass.cpp: the Hyprland plugin drawing window glass and the selection light in Hyprland's frame; build.sh
modules/light/            the selection light's CLI over the engine's light_* options (the plugin draws it)
modules/wall/             C engine (src/, Makefile: make, gcc and pkg-config only), wallpapers/, integration/ (unit, picker, example config)
modules/bar/schema.json   EVERY pill option: type, range, default (may depend on an earlier option), group, label
modules/bar/qml/          PillSurface, PillRing, PillIslands, PillContent, PillGlass (copied into kinetic.bar)
modules/bar/build.py      makes ~/.config/omarchy/plugins/kinetic.bar from the stock bar + structural hooks (core, islands, cycle); --sync, --status
modules/bar/blur          Hyprland blur toggle (installed as kinetic-bar-blur)
modules/motion/           schema.json (options, curves, presets) + motion.py: Hyprland toggle + engine timing; trip.py: pass-through trips cut into per-step curves
modules/wall/src/motion.c workspace easing on Hyprland's curve, parallax pan (uParallax, lw_Shift on the image pass)
modules/preset/           module.sh + presets/*.json (bundled presets: wallpaper, bar and motion together)
shell/kinetic/            the bar widget (Panel.qml, wallpaper and library) and the app (App.qml, every module),
                          both on KineticCtx.qml (state + commands, paths from its own location); pages/, components/,
                          Model.js. The plugin's two entry points; nothing in it is generated.
                          pages/SettingsPage.qml: the app's own settings, opened by the gear beside Reload;
                          pages/SetupPage.qml: what setup does, its yes, progress and failure
modules/wall/src/lens.c   rendered glass under the bar: capsules (socket), optics, placement. plugin.c: sends the plugin its settings
modules/wall/src/logo.c   the `@logo` channel: a logo as blocks (built-in shapes, text in overlay.c's 5x7 font, an image), boxes and cells for the shaders
modules/wall/src/builder.c programs for changed settings, built on a thread with its own GL context (shared), the drawing going on
modules/wall/src/mod_shell.c the guard: keeps Kinetic's layer the one on screen over the shell's background and covers and owe's layer
modules/wall/src/mod_weather.c the weather for uWeather: runs the helper while a wallpaper follows it live, watches weather.json;
                          and the sun for uSun: where you are (offline first) and sunrise, sunset, its height today; uPlace
modules/wall/wallpapers/omarchy/ the Omarchy wallpaper: common.glsl (the scene, the real sky), moon.jpg (NASA's map), stars.png
                          (the Yale Bright Star Catalog, packed by tools/stars.py), stars.vert (the starfield pass)
modules/wall/src/layers.c reads Hyprland's j/layers (what is stacked over Kinetic's layer); json.c: the mini JSON walker it and mod_hyprland share
modules/wall/integration/weather  kinetic-wall-weather: the weather now, for wallpapers that follow it live (the engine runs it)
integration/              Omarchy menu rows (menu.jsonc + menu.py), post-update hook (kinetic setup sync), present (the unit's
                          ExecCondition: the plugin is there, else the cleanup)
preview.png               the plugin directory's picture (1280x690): docs/media.py preview renders it (the Omarchy wallpaper at night, set by hand, under a glass pill naming Kinetic)
THIRD-PARTY.md            notices for what Kinetic includes or follows (installed; Settings → Attributions lists them)
docs/media.py             renders the README's images offscreen, in one theme (Hackerman)
tests/                    run.sh runs everything offline: schema, model, motion, layers, lw_run and context renewal (C), hook check, Hyprland verify of presets,
                          pass_through_test.lua: the generated pass-through Lua against a simulated Hyprland + Omarchy + engine,
                          plugin_test.sh: install over 0.1, setup, its states and removal in a scratch home (stand-ins for
                          systemd, the shell, Hyprland), and Omarchy's validator on the repository
```

## Build, test

```bash
make -C modules/wall -j                                        # the engine, into modules/wall/build (tests/run.sh builds it too)
KINETIC_WALL_PATH=modules/wall/wallpapers modules/wall/build/kinetic-wall validate
KINETIC_WALL_PATH=modules/wall/wallpapers modules/wall/build/kinetic-wall thumbnail topo /tmp/t.png 1920x1200 10 \
    --glass 10 0.6 0.35 "8,6,600,36,18"                        # the bar glass, offscreen
python3 modules/bar/build.py --check --strict                  # does every part of the pill still fit this Omarchy's bar? (parses + compiles)
python3 modules/bar/build.py --out /tmp/kb && /usr/lib/qt6/bin/qmlformat /tmp/kb/Bar.qml >/dev/null   # parses
tests/run.sh                                                   # every offline test
KINETIC_WALL_PATH=modules/wall/wallpapers modules/wall/build/kinetic-wall thumbnail topo /tmp/p.png 1920x1200 8 --parallax 0.25,0
./kinetic motion show                                          # the Lua and engine line motion would write
./kinetic bar options | ./kinetic preset list                    # the CLIs run from the repo too
omarchy plugin validate .                                      # Omarchy's own check: what omarchy plugin add runs
./install.sh                                                   # this copy as the plugin, then setup; touches the live desktop
```

## Versioning

[Semantic Versioning](https://semver.org). Kinetic's version is `KINETIC_VERSION`
in `lib/kinetic.sh`; the engine's Makefile reads it from there, the plugin's
`manifest.json` and the Hyprland plugin (`kinetic-glass.cpp`, twice) carry the
same one, and `tests/versions_test.py` fails when they drift (and when
`manifest.json`'s id is not `KINETIC_PLUGIN_ID`). Breaking change:
MAJOR; feature: MINOR; fix: PATCH (while MAJOR is 0, anything may change).
Development builds are pre-releases, `X.Y.Z-dev`, tagged `vX.Y.Z-dev` (annotated);
drop `-dev` only for a real release.
Every user-visible change gets a line in `CHANGELOG.md` (Keep a Changelog) under the coming version.
`modman.py` checks module versions and `requires` by SemVer precedence (`vkey`).

## Contracts (other parts depend on these)

| Interface | Detail |
|---|---|
| `kinetic-wall` socket | `$KINETIC_WALL_SOCKET`, else `$XDG_RUNTIME_DIR/kinetic/wall.sock`. One command line in, one reply out. `describe` is the JSON the panel is built from: keep it stable. It is answered on the drawing thread (the app asks every 2 s while open): its library part is kept (`describe_library_cached`, keyed by each wallpaper.toml's id, time and size), since reading them all took ~90 ms; keep anything per-call there cheap |
| `lens` command | `lens <output> <refract> <frost> <dispersion> <x,y,w,h,r;...> [bevel=..,curve=..,sat=..,bright=..,tint=..,spec=..,light=..]` (logical px, y down, at most 16), `lens <output> off`, `lens` lists. Sent by `PillGlass.qml`. Only the bar's: window glass is the plugin's |
| `kinetic-glass` hyprctl command | Registered by the plugin: `kinetic-glass set key=value ...` (glass, apps (comma separated), refract, bevel, curve, frost, disp, sat, bright, tint, tintrgb, spec, angle; light, anim, color, rainbow, pal (6 `r,g,b` joined by `;`), strength, unfocused, outside, inside, edge, softness, speed, sound, urgent, urgentrgb, fade) answers `ok` or the errors; `kinetic-glass status` is JSON. `plugin.c` sends the whole line when it changes, on connect, and on the plugin's `kinetic-glass>>ready` event (posted on every load). Sound level: `$XDG_RUNTIME_DIR/kinetic/light-level`, two floats the engine writes, the plugin mmaps |
| Module switch | Every `module.sh` answers `active` (prints true/false), `enable`, `disable`. The dispatcher switches `requires` on first and asks before stopping dependents. `kinetic modules --json` (modman list) is what the app builds its sidebar and Modules page from |
| Added modules | `~/.local/share/kinetic-modules/<id>` (`KINETIC_MODULES_USER`), with `.kinetic-install.json` (source, commit), and a `kinetic-ui` link to the plugin's `shell/kinetic` (setup repoints old ones). Setup never touches the rest. Built-in ids win and can't be taken. `tests/modules_test.sh` covers install, dependencies, yes, removal and refusals. Archives (modules and wallpapers both, `modman.fetch`) are held to the limits while their index is read, before unpacking: the file's size (`MAX_ARCHIVE`), every entry, folders too (`MAX_ENTRIES`), a zip's header signatures counted before zipfile reads its directory, a tar read as a stream unpacked no further than `MAX_ARCHIVE` (`BoundedReader`) and counted again as it is unpacked. Decoder memory is bounded too: xz through `XZReader` (`memlimit` `MAX_DECODER`; never `lzma.LZMAFile` or `tarfile`'s own `r:xz`, which have none), a zip only stored, deflate or bzip2 (`ZIP_METHODS`: zipfile's LZMA cannot be limited), unencrypted. A git link (`clone`): `--no-checkout` under `prlimit --fsize=MAX_ARCHIVE` with `fetch.unpackLimit=1` (one pack file), `ls-tree` counted against the limits and links refused (`check_git_tree`), then the checkout, with `GIT_LFS_SKIP_SMUDGE`. Whatever reads fetched data runs under the kernel's limits (`limited`: `prlimit` on file size, address space and processor time): an archive is unpacked by `modman.py unpack` (`unpack_here`) in a process of its own (`MAX_MEMORY`, `MAX_SECONDS`), and every git command of a clone runs that way (`GIT_MEMORY`, `pack.threads=1`, `core.bigFileThreshold`), so tests that change modman's limits or parts call `unpack_here`; `tests/archive_test.py` |
| Added wallpapers | `kinetic wall add` (`lib/wallman.py`, fetching through `modman.fetch` with its own root finder) copies each wallpaper that `kinetic-wall validate` compiles into `~/.config/kinetic/wallpapers/<id>` with `.kinetic-source.json`, then renders previews. Ids come from the folder (a single wallpaper: the source's own name); bundled ids are refused without `--as`. `--json` answers `{added, skipped}` or `{error, notWallpaper}`; the app's drop tries a wallpaper first and hands `notWallpaper` sources to the module installer. `tests/wallpapers_test.sh` covers it (in a scratch config, away from the live engine) |
| Facts | `KINETIC_FACTS`: the dispatcher's temp file, filled once by `facts`, shared by nested calls; `facts_refresh` after a change |
| The plugin | `manifest.json` at the top: id `deseret-engineer.kinetic` (`KINETIC_PLUGIN_ID`; permanent: it is in users' shell.json), kinds `bar-widget` (`shell/kinetic/Panel.qml`, `moduleName` the id) and `service` (`App.qml`), enabled together (the widget in `bar.layout`). Must pass `omarchy plugin validate` (no symlinks anywhere in the repo, safe entry points). The shell reloads a plugin on any write inside its folder (but `.git` and `__pycache__`), so nothing is ever written there at runtime: builds go to `~/.cache/kinetic/build`, `kinetic` exports `PYTHONDONTWRITEBYTECODE`, nothing is generated |
| Setup | `lib/setup.sh` (`kinetic setup [--yes] [--no-service] [--notify]`), one at a time (`setup.lock`), output in `setup.log`, each step in `setup.json` (the app watches it). Idempotent: installs the engine and restarts it only when it changed. `setup.py status`: `ready` (install.json's fingerprint is the folder's: everything but `.git`, docs, tests, `shell/`, `*.md`), `needed` (never set up: asks), `outdated` (follows by itself), `running`, `failed` (for these files: not retried unasked). `setup auto` at every App start: ready → `setup sync` (bar + glass plugin) in unit `kinetic-sync`; outdated → setup in unit `kinetic-setup`; needed → exit 3 once per fingerprint (the app opens its Setup page) |
| Install record | `~/.local/share/kinetic/install.json`, written by setup: `{version, home (the plugin's folder), fingerprint, setup, source, branch, commit, dirty, checkout, installed}`. Source fields come from the checkout's git, else `KINETIC_SOURCE` (install.sh, from a folder), else what was recorded |
| Removal | Setup keeps `lib/uninstall.sh`, `menu.py` and `integration/present` in `~/.local/share/kinetic/uninstall`. `App.qml`'s `Component.onDestruction` schedules `uninstall.sh --if-removed` 20 s later (unit `kinetic-removal-check`): it acts only if install.json's `home` has no manifest.json any more. `kinetic-wall.service`'s `ExecCondition` (`present`) fails without the plugin and schedules the same. The uninstaller copies itself to a temp folder first, reads nothing from the plugin, writes shell.json only whole, and removes the plugin last (`omarchy-plugin-remove` when the shell runs). Keep it in step with setup |
| `kinetic update` | `lib/update.py`: `status`, `check`, `branches`, `apply` (`--json`, `--yes`). A checkout (the plugin from `omarchy plugin add` or install.sh from a clone): fetches into it (`.git` only), `apply` refuses changes of its own and a diverged branch, `checkout -B <branch> <tip>`, runs `omarchy-plugin-validate` (rolls back on a no), refuses a commit without the plugin's manifest.json, then `kinetic setup --yes` (log in `update.log`), then restarts the shell. A copied folder: compares in a partial clone in `~/.cache/kinetic/source`, and `apply` replaces the folder with a checkout (staged hidden, swapped). `KINETIC_UPDATE_SETUP` / `KINETIC_UPDATE_VALIDATE` stand in for setup and the validator in `tests/update_test.sh`. State in `~/.local/state/kinetic/update.json` (`status`: current, available, ahead, different, unknown, updating, failed, error), one update at a time (`update.lock`). The app runs `apply` as the user unit `kinetic-update` |
| `kinetic settings` | `lib/settings.py`: the app's own settings (`updateBranch`, `updateCheck`) in `~/.config/kinetic/settings.json`, listed with `--json` in the shape of a module option, which the Settings page shows with SettingRow (`kind: "settings"`) |
| Attributions | `THIRD-PARTY.md` (installed beside `kinetic`) holds the notices for what Kinetic includes or follows; Settings → Attributions lists them (`attr.*` strings). Code taken or closely followed from elsewhere gets a source comment and an entry in both |
| `kinetic.app` IPC | `omarchy-shell kinetic.app open <module>`, `close`, `toggle` (what `kinetic app` runs): the plugin's service (App.qml) answers it |
| Still mode | `kinetic-wall off` with `glass_still` and an image background keeps the engine showing the `still` wallpaper; status/describe say `enabled: false, still: true`, the signal stays `on` |
| `motion` command | `motion <ms> bezier x1,y1,x2,y2 | spring mass,stiffness,dampening <parallax> h|v [slide|fade|slidefade:<pct>] [window settings]`, or `motion off [window settings]`. Window settings (`motion.py` `window_spec`): `open=<ms>/bezier|spring/<points>/popin:<pct>|slide|gnomed` (or `open=off`), `move=<ms>/<curve>/<points>`, `close=` like open, `fade=on|off`: Hyprland's windowsIn, windowsMove, windowsOut and fade. The engine checks them and refuses a bad line, but plays none (window glass is the plugin's). Applied live and kept in `signals/motion`, which `kinetic motion` also writes, so the engine starts with it |
| `kinetic-travel` event | Pass-through: the toggle's Lua sends Hyprland's custom event `kinetic-travel <output> <n> <dir> <trip ms> <x1,y1,x2,y2> <to>` before the first step, `to` being the workspace id it ends on (the engine's own id plus n when absent: that can be a step behind). `kinetic-travel <output> 0` calls it off; the Lua sends it whenever Hyprland won't end at `to` (another switch wins, a trip lands early) and a newer trip's event replaces an older one's. The trip is one run of that bezier (the switch curve, squeezed so it overshoots like one switch); Hyprland plays it as n slices made by `modules/motion/trip.py`, and the engine traces the bezier itself. `tests/trip_test.py` keeps the two equal |
| Pass-through trips | Each step's timer is set at the press; the last step is `o.workspaces.focus(slot, monitor)`, checked. The Lua knows its own switches from others through `workspace.active` (Hyprland calls it synchronously) and gives way to any other. `tests/pass_through_test.lua` (run by `pass_through_test.py` for every sliding preset) must pass: every scenario ends on the last workspace chosen, with the engine's trip ending there too |
| Motion toggle | `~/.local/state/omarchy/toggles/hypr/kinetic-motion.lua`: must sort BEFORE `no-animations.lua` so Omarchy's off switch wins. Verified with `Hyprland --verify-config` before it is written |
| Background guard | `mod_shell.c`, run on Hyprland's `openlayer`/`closelayer` for `omarchy-background`, `owe-background` and `kinetic-wall`, and after each first frame: reads `j/layers` (each level's list is the stacking order, last on top), waits while a shell cover (`omarchy-background` on bottom/overlay) is up (not Omarchy 4.6's clear click layer, the one bottom-level `omarchy-background` that appears when the shell suspends: learned from that moment, `click_layer`), suspends the shell's background (`omarchy-shell background setSuspended`, its answer checked), lets owe's intro play (`owe status` `"intro":true`, at most 45 s) and otherwise raises Kinetic's layer (a `set_layer` hop to the next level and back; a new surface if that did not do it). Bounded: 5 tries per episode with backoff, 20 actions per 5 minutes. Never blind suspends at the first frame: the shell's cover fades only once its background was up |
| Engine startup | Waits about 20 s for the Wayland display and retries Hyprland's socket for about a minute (finding the instance under `$XDG_RUNTIME_DIR/hypr` if `HYPRLAND_INSTANCE_SIGNATURE` is missing). A paused output still draws one first frame. Layers the compositor closes are remade (3 times in a row at most); a layer with no first frame after 5 s is diagnosed in the log. Every step is in `journalctl --user -u kinetic-wall` |
| GL context renewal | `wayland.c` `renew_context`: once the heap has grown 24 MB since the context was made (looked at every 10 s), the engine moves to a fresh context sharing the old one's textures, renderbuffers, buffers and programs, and destroys the old one. Some drivers (Mesa's freedreno) keep memory per submitted batch until then. Anything per context (framebuffers, queries, fences) must be let go in `lw_wallpaper_leave_context` / `lw_lens_leave_context` and made again in `lw_wallpaper_join_context` (or lazily); `tests/context_test.c` fails when a renewal changes a picture |
| Live weather | `mod_weather.c`: a wallpaper names choice parameters that can follow the weather (`weather = [...]`, each with an option `live`); while one that shows (not paused) has any on `live`, the engine runs `kinetic-wall-weather` (`modules/wall/integration/weather`, beside its binary, through `lw_run`) when the reading is 20 minutes old, then every 20 minutes (5 after a failure). The helper asks Open-Meteo for Omarchy's weather location (`~/.local/state/omarchy/settings/weather.json`: coordinates, or a name through Open-Meteo's geocoding; else geo.omarchy.org) and writes `~/.local/state/kinetic/wall/weather.json` (`{clouds, rain, thunder, code, sunrise, sunset, wind, temperature}`) atomically; the module watches that file (inotify), eases toward it (about 30 s, as a busy flag for outputs that draw on demand, never by invalidating from inside a render) and hands shaders `uWeather` (clouds, rain, thunder, 1 while under 3 hours old) and `uWeather2` (sunrise, sunset, wind, temperature). Never on the network otherwise. `tests/weather_test.sh` covers the helper with a stand-in curl |
| Parameter and pass conditions | `when` on a parameter (the app shows it only while it holds) and on a pass (the engine skips it): `name=a|b`, `name!=a`, `name`, `!name`, joined by `&`; choices by option name, numbers only when fully numeric. Two readers that must agree: `when_holds` in `wallpaper.c` and `Model.paramShown` in `Model.js`; `tests/when_test.py` compiles the C and compares them case by case. `group` is sticky (a parameter without one takes the one before's); `describe` carries both |
| Specialized wallpapers | `specialize = true`: choice, bool and bits parameters are `const float` in every stage, each float/int gets `const bool lw_off_<name>`, and `lw_hears` (whether it listens to sound: React to sound or the engine's Sound) is a constant; `lw_wallpaper_set_param` flags a rebuild when one changes (or a slider crosses zero), as does a change of `lw_hears`, and the next frame rebuilds every program in place (`respecialize`), keeping the old one when a new one fails. A shader must not assign to a parameter (it is a constant then). Any setting change runs `every` passes at full rate for 0.5 s of the wallpaper's own time (`touched`) |
| Per-frame uniforms | A `uniforms = true` buffer (≤ 64 texels, rgba32f, made rgba32f by the engine) is copied each frame by `glReadPixels` into a pixel-pack buffer bound as the uniform block `lw_FrameBlock` (binding 0, `vec4 lw_Frame[64]`): GPU to GPU, never mapped. Passes after it read `lw_Frame[i]`; passes before it read last frame's. `iScreen` (every pass) is the last pass's size, since such a buffer's `iResolution` is its own |
| Scissor passes | `scissor = N` (geometry passes only, which draw onto one target): drawn and cleared only inside `lw_Frame[N]` (uv lo.xy, hi.xy) as the CPU last saw it: each frame the UBO is copied into one of three buffers with a fence, and `read_frame_cpu` maps the newest finished one (`glClientWaitSync` with no wait) a frame or two later. Never stalls; empty rect: the pass sits out; a new target is drawn whole once. Outside the rect the target keeps stale pixels, so every reader must test the current rectangle itself (omarchy: `gMarkBox`, `gMirrorBox`) |
| The sun | `uSun` (every wallpaper): sunrise, sunset (local clock hours) and sin(height) at noon and midnight, worked out in `mod_weather.c` (NOAA's approximation) when the day, the UTC offset or the place changes. The place, best first: Omarchy's weather location's coordinates (watched), `place.json` (written by every helper run), the time zone's (`/etc/localtime` or `TZ` through tzdata.zi's links to zone1970.tab), the UTC offset's. A shown wallpaper with `sun = true` runs `kinetic-wall-weather --place` (geo.omarchy.org, or Omarchy's location name looked up) when Omarchy has no coordinates and `place.json` is missing or a week old, at most every six hours. `status` shows it under `sun`. `uPlace` (every wallpaper): latitude, longitude, whole days from 2000-01-01 to today's local date (exact in a float), the UTC offset, set with `uSun`. `KINETIC_PLACE=lat,lon[,offset]` (place rank 3: no lookups) and `KINETIC_DATE=YYYY-MM-DD[THH:MM]` (util.c `lw_local_time`, which iDate, uDayTime, uSun and uPlace all go by; with a time the clock stands still) make renders deterministic: `docs/media.py` and `tests/context_test.c` set both |
| The real sky (Omarchy) | `om_sunMoon` (common.glsl, Schlyter's elements and the moon's twelve largest perturbations, topocentric) works out the sun and the moon from `uPlace` once a frame (frame pass, lw_Frame[0..1]); the view looks toward `gHeading` (Looking toward: following the sun by day and the moon by night, `om_headingFor`, or a fixed way; worked out in the frame pass from last frame's, lw_Frame[45], eased at 6°/s, and read back by every pass in `om_load`; world -z is the heading, `om_enuToWorld`/`om_azimuth` convert), the orbit still turns it. A set hour is laid over today's real day (`om_skyHour`: 6 = sunrise, 18 = sunset). The moon: a ball lit from `gSun`, `moon.jpg` (NASA SVS, 1024 × 512) as iChannel4 of `heavens`, mirrored there below the horizon. The stars: `stars.png` (BSC5 packed by `tools/stars.py`, 2 texels a star, brightest first; texelFetch, rows bottom up), drawn by the `starfield` points pass (even ids the star, odd its reflection) into a full-size buffer `heavens` adds, on the heavens' schedule (`moved`, `every`) |
| Frame rate on demand | `fps_active` (wallpaper.toml, `@fps_active` per wallpaper): while `lw_wallpaper_lively` (a pass with `active_after` within its `active_for`), wayland.c's `rate()` draws at that rate, not over the cap, not while held back by windows or the battery. `view->fps` is the rate it draws at; `every_fps` scales `every` (only above 1) by it; a pass's `hz` caps its updates a second (and counts like `every`: it never idles between events); `moved = N` runs a pass as soon as lw_Frame[N] (screen pixels) has moved 0.75 since it last ran, `every` then being the longest it waits; a scissor pass's `slow = f` draws the top f of its rectangle every other time; `interlace` draws its rectangle in bands, one a frame (`floor(fps / 60)`, 2 to 4: each band 60 times a second at least), the slow top with the last band every other round; `slices = N` (fullscreen, not reading itself) draws a band of the target in place, N bands in turn, `every` frames apart (scaled like every: a band costs as much at any frame rate), whole whenever something forces it (events, moved, a new target; not a setting change) |
| Frame pacing | `lw_wl_schedule`: a frame is drawn when due within a quarter frame or half the output's refresh period (`refresh_mhz`, from wl_output's mode), so a frame callback a little early never waits for the timer and misses its refresh; else the timerfd. `hi.py`-style check: a headless sway at 240 Hz (`output HEADLESS-1 mode --custom 1920x1200@240Hz`), `kinetic-wall stats` worst frame |
| Logo | `@logo` (logo.c): a 64x32 RGBA8 texture read with texelFetch (0-255): cells at x<32, y<32 from the bottom, filled where red is 255; up to 96 boxes at x 32.., rows 0..2 (x0, y0, x1, y1); up to 512 filled cells at x 32.., rows 4..19 (x, y); texel (63,31) columns, rows, boxes, (62,31) filled cells low and high byte. Built from the settings `logo` (a shape by name, `text`, `image`; anything else is Omarchy's mark), `logoText`, `logoImage` (text settings: `type = "text"`, ≤ 127 bytes, never compiled in; `file = "image"` gives the app a picker), rebuilt when they change; an unreadable image falls back to Omarchy's mark (logged). In omarchy it is slot 6 of the passes that place or draw the mark (frame, outline, mark, mirror, sparks, cubes); the generic path is compiled in only while `logo` is not Omarchy, whose hand-tuned path must stay byte-identical (check with `moon=full`, deterministic) |
| Program builds | `builder.c`: a specialized wallpaper's new programs (a setting changed) are compiled and linked on a thread with its own EGL context in the drawing context's share group, waited for (`GL_KHR_parallel_shader_compile` completion), drawn once into a pixel (the driver compiles for drawing there, from its cache too), and handed back through an eventfd (`lw_build_done` on the loop); all swapped in at once, the next frame whole. The old programs are deleted from a second later, one a frame, on that thread: deleting one right away makes the driver wait for frames still using it, and the drawing thread with it. `malloc_trim` after a context renewal runs there too. Offscreen (thumbnail, bench, tests) builds in place; `KINETIC_BUILD_INLINE=1` in the daemon too. A wallpaper going (`lw_wallpaper_free`) forgets what it asked for (`lw_builder_forget`) |
| Partial redraws | A wallpaper whose `[image]` declares `damage` is drawn only where it changed (wallpaper.c `add_damage`, `plan_redraw`): each pass that runs adds its `damage` (all by default; `"none"`; a scissor pass's drawn rectangle; an `lw_Frame` rectangle, read a frame or two late like scissors), plus where a rectangle was before it moved, as up to four boxes (kept apart where one box around them would be much bigger, trimmed where they overlap); then the union over the buffer's age (EGL_EXT_buffer_age; 0 or unknown: all). The image pass is scissored to it (only that part invalidated: a tiled GPU loads just the tiles it partly covers); dim is scissored to it; the fps monitor's panel (`lw_overlay_box`) is in it every frame (`view->extra`); the bar's glass (`view->cover`, `lw_lens_bounds`) only when what is under it changed (then all of it, and `lw_wallpaper_cover_drawn` has wayland.c draw the glass: also when the history redraws any of it), a change of glass (`lw_lens_serial`) drawing all; a slide, a crossfade, a theme fading, the fps monitor coming or going, a new size, a rebuild or a setting changed within half a second make it all. Swapped with `eglSwapBuffersWithDamageKHR`. `kinetic-wall stats` shows the share of frames drawn partly, the buffer age and why frames were whole (age, moving, glass, wallpaper); `KINETIC_CPU_DEBUG=1` logs the drawing thread's CPU a frame by phase. `tests/context_test.c` compares `omarchy` drawn this way with drawn whole, through a slide and each transition (mid-way, near the end, after), the reference with its scissor passes over their whole targets (`KINETIC_UNSCISSORED=mark,mirror,sparks,cubes`), so a rectangle too small fails too. Wallpapers without it are drawn whole, as before |
| GPU cost measurement | `lw_gpu_counters` (util.c) reads the process's DRM fdinfo (`drm-engine-*`, `drm-cycles-*`, `drm-maxfreq-*`). Adaptive resolution (wayland.c `adapt`) scales the timer-query ms by the clock ratio (cycles / busy time / max freq) so DVFS does not read as cost; without cycles it trims only while frames are late. `bench --fps N` reports busy %, MHz and full-clock ms the same way, onto two targets in turn (buffer age 2); `bench --passes` adds each pass's GPU time (timer queries) |
| Engine signal | `~/.local/state/kinetic/signals/wall`: `on <pid>` while showing, `off` otherwise. It sits in its own directory because the bar's FileView fires on any change in that directory. The pid makes a restart visible, so the bar re-sends its capsules |
| `bar.pill` in shell.json | Raw options; the bar normalizes them with `schema.js` against `KineticEnv.SCHEMA` |
| `KineticEnv.js` | Generated into kinetic.bar only, by `build.py` (the `~/.local/bin` wrappers' paths + schemas). The panel and app have none: `KineticCtx` derives paths (`home`, `cli`, `wallBin`, `stateDir`…) and reads `modules/*/schema.json` |
| Bar build | `build.py` hooks the pill into the stock `Bar.qml` by structure, not text: `Sel` finds a block by type and own lines (`LeftModules` with `pool: horizontalPool`), `replace_line` a line by its start; edits keep the stock value (`set_prop` wraps it), `need_props` checks what the pill reads, `need_free` that what it adds is not taken. Hooks belong to a feature: `core` must apply (else the previous build stays, untouched), `islands` and `cycle` are left out when they don't (`pillIslandsBuilt: false`). The result must parse (qmlformat) and compile (`compile_error`: a scratch Quickshell with Omarchy's shell linked in compiles it, creates nothing). The manifest's `kinetic.sources` fingerprints the stock folder and Kinetic's inputs; `--sync` builds only when it differs, never retries a failed fingerprint, notifies once (`~/.local/state/kinetic/bar.json`). Run by the post-update hook and by `App.qml` at every service start (`kinetic setup auto` → `setup sync`: `kinetic bar sync --notify`), so updates outside `omarchy update` are followed. `tests/bar_build_test.py` applies every hook to rewrites of the stock bar (indentation, comments, order, values) |
| Plugin ids | `deseret-engineer.kinetic` (the plugin: widget + app; IPC targets `kinetic`, `kinetic.data`, `kinetic.app`), `kinetic.bar` (the pill bar, generated). 0.1's `kinetic` and `kinetic.app` are moved over by setup (the layout entry renamed in place) |
| Commands | `~/.local/bin/kinetic`, `kinetic-bar-blur`, `kinetic-window-blur`, `kinetic-wall-weather`: wrappers written by setup that exec the plugin's script, or say the plugin is gone. `kinetic-wall` (the engine) and `kinetic-wall-pick` are installed copies |
| Hyprland toggle | `~/.local/state/omarchy/toggles/hypr/zz-kinetic-bar.lua`: must sort after `window-glassy.lua` |
| Window blur toggle | `zz-kinetic-windows.lua` (same dir), written by `kinetic-window-blur on <mode> <opacity> <keep|replace> <clear|fade> [apps,...]` or `off` (a bare `on`, `all|floating|see-through`: blur off only, from an older engine): `decoration.blur.enabled = false`, Hyprland's blur off while window glass is on (unless `window_hypr_blur`: `keep`), and opacity rules fading the windows that get glass to `window_opacity` (the apps' classes and tags, `float = true`, or every class; none at 1), since Omarchy 4.6 makes no app see-through by itself. With `clear` (`window_clear_terminals`) terminals are not faded: the script keeps a `# kinetic-glass begin/end` block (the background's opacity) in the current theme's `alacritty.toml`, `kitty.conf`, `ghostty.conf` and `foot.ini`, reloads the terminals, and puts the blocks back after a theme change (`kinetic-window-blur theme`, from the `theme-set.d/kinetic-glass` hook, using the last line saved in `~/.local/state/kinetic/window-glass`); `off` and `fade` take them out exactly. The engine (plugin.c) runs it from beside its own binary while `window_glass` is not off, again when any of those options change, and with `off` when it stops |
| Hyprland plugin | `~/.local/lib/kinetic/kinetic-glass.so` (+ `.hyprland`: the Hyprland commit it was built for), loaded by the toggle `kinetic-plugin.lua` (`hl.plugin.load`; Hyprland loads and unloads config plugins on reload). Built by install.sh and `kinetic glass plugin build`, rebuilt by `kinetic glass plugin sync` (the post-update hook, and the app at the shell's start) when the headers' commit is not the one it was built for, or its source changed (`.source`: the hash of `kinetic-glass.cpp` + `build.sh`). Refuses a mismatched Hyprland (hash check), never loads into one. Per frame: lights after the background layer (`RENDER_POST_WALLPAPER`); each covered window a `DECORATION_LAYER_BOTTOM` decoration that copies what is behind it from the frame and draws the glass; damage touching a covered window widens to all of it plus the frost's reach (`widenDamage`, as live blur does). Corners use Hyprland's rounding test (`rounding.glsl`, `rounding_power`). Test changes in a nested Hyprland first (it renders only while its window is visible) |
| See-through windows | `window_glass see-through`: the opacity Hyprland draws the window at right now (`WINDOW_ALPHA_ACTIVE`) ≤ 0.95 (Kinetic's own fade, Omarchy's Glassy, a rule of the user's), or on `window_glass_apps` (classes, `prefix*`, Hyprland tags; default `terminal`, Omarchy's tag for every terminal). Decided by the plugin on every frame |
| App window | `App.qml`'s `open` maps the window afresh every time: Hyprland closing it (Super + W) leaves Quickshell's `visible` true |
| Menu | Rows between `// kinetic:begin` and `// kinetic:end`; `integration/menu.py` adds and removes them, rewriting the file only on a change and keeping two backups beside it (`.kinetic-original`, the menu before Kinetic first changed it; `.kinetic-backup`, before the latest change). Nested by dotted id: `appearance.kinetic` holds the app's pages and the `appearance.kinetic.wallpaper` submenu (wallpaper actions and the wall module's pages) |
| App sidebar | `KineticCtx.pages` is module by module (modules' `order`), each module's pages by their own `order`. `App.qml` makes a module with several pages a group: its first page is the row, the rest carry `parent` and nest (folding). Ctrl + 1–9 / Ctrl + Tab walk `rowIds`, the rows showing |

## Adding a bar option

1. `schema.json`: add it (type, range, default, group, label). Defaults may be
   `{"by": "style", "values": {...}, "else": x}` or
   `{"from": "opacity", "factor": .5, "min": a, "max": b}`, and may only read
   options listed earlier.
2. Use it in `qml/PillSurface.qml` (or the geometry in `build.py`'s root
   properties).
3. Add a label for a new group in `shell/kinetic/i18n/en.json`. The panel row,
   CLI validation and `kinetic bar options` follow from the schema on their own.
4. `tests/run.sh`.

Motion options work the same way (`modules/motion/schema.json`). A new
Hyprland style must pass `Hyprland --verify-config`; `tests/run.sh` checks every
preset with it. Leaf names: `hyprctl animations`.

## Changing the bar's hooks

Find places by what does not change (a type plus a property that sets it
apart, an id), never by a comment or a whole expression; wrap Omarchy's values
instead of replacing them; name what you add `pill…`; put a hook that is not
essential in an optional feature. Add a rewrite to `tests/bar_build_test.py`
when a new hook depends on something that could move.

## Adding a module

Create `modules/<name>/` with `module.json` and an executable `module.sh`
answering `active`, `enable` and `disable` (MODULES.md). Its app pages come from
`pages` in the manifest (`builtin:<Name>Page` for one in `shell/kinetic/pages/`);
several pages make it a group in the app's sidebar, the first page leading.
install.sh copies every module folder; nothing else lists modules. For a panel tab, add `shell/kinetic/pages/<Name>Page.qml`
taking `ctx` (the panel root: `send(module, args)`, `setValue`, `fg`, `tr` …)
and a tab entry in `Panel.qml`.

## Hard rules

- Never edit `/usr/share/omarchy/`. Read it; build from it.
- Never hand-edit the generated `~/.config/omarchy/plugins/kinetic.bar`; change
  `modules/bar` and rebuild.
- Never write inside the plugin's folder at runtime (builds, bytecode, generated
  files, state): the shell reloads the plugin on every change there. And no
  symlinks in the repository: Omarchy refuses a plugin that has one.
- QML edits load only after `omarchy restart shell`. That restarts the user's
  bar, so ask first. Check with `grim` and
  `journalctl --user --since -1min | grep -iE "kinetic|pill"`.
- Don't change the user's live wallpaper or bar to test something; use the
  offscreen `thumbnail`/`bench`/`validate` and `build.py --check` (`kinetic bar sync` from the repo rebuilds the live bar).
- Kinetic builds with what Omarchy ships (`omarchy-base.packages` and what those
  pull in): make, gcc, pkg-config, jq, python, Wayland, GLES, image libraries,
  PipeWire, Hyprland's headers. A new build dependency needs a very good reason.
- Setup and `install.sh` stay rootless and never delete the user's own files.
  Keep `lib/uninstall.sh`, README's "What setup does" and Uninstalling in step
  with setup: whatever setup puts somewhere, the uninstaller takes away.
- Text from config or the daemon shown in QML uses `textFormat: Text.PlainText`.
  Anything that reaches a command line passes `Model.safeArg`.
- No polling and no busy work: the engine waits in one epoll, and the bar and
  panel react to file watches and signals.
- Wallpaper params must not collide with identifiers in their GLSL. This has
  bitten twice.
- Wallpapers move with workspaces only through `uParallax` / `lw_pan` (or
  `parallax = 1`), so the motion settings drive all of it. `uWorkspace.x` is
  for switch reactions (`z - x`); `tests/run.sh` fails on any other use.
