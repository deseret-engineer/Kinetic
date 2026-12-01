# Changelog

Notable changes to Kinetic, in the
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) format. Kinetic follows
[Semantic Versioning](https://semver.org); while the major version is 0,
anything may change between releases.

## [Unreleased]

### Added

- `glass`: the tint's color is yours to choose (Tint color, `kinetic glass tint`,
  `glass_tint_color`): none for clear glass, the theme's background, its accent, or any color, picked
  in the app as the bar's tint is (names, the theme's palette, or a hex). It was
  always the theme's background, gray on most dark themes. It applies behind
  windows and under the bar.

- `glass`: terminals get a see-through background of their own instead of
  fading as a whole (Clear terminal backgrounds, `window_clear_terminals`, on to
  start with): their text stays solid, and Window opacity sets how much of their
  own background color stays, down to 0, where only the glass and its tint are
  behind the text and a black wallpaper shows black (a faded window always kept
  its own gray over the glass). Kinetic keeps a
  marked block in the current theme's alacritty, kitty, ghostty and foot files,
  as Omarchy's Glassy did before 4.6, and puts it back after a theme change.

- Kinetic follows every update, however it came. At each start of the shell
  the app runs `kinetic bar sync` and `kinetic glass plugin sync`, as Omarchy's
  post-update hook does: the pill bar is rebuilt when Omarchy's bar or Kinetic
  changed since it was built, and the Hyprland plugin when Hyprland did. So an
  update through pacman or an AUR helper is followed too, not only `omarchy
  update`. Each does nothing when current and notifies once when it cannot.
  `kinetic bar status` says whether the bar is built from this Omarchy's bar,
  and whole.

### Changed

- `glass`: window glass costs the GPU less, with the same picture. The slope of
  the bend is worked out only in the bevel, not across a window's flat middle,
  and the frost makes only the mip levels it reads instead of all eight on every
  frame. About a quarter less per window where the glass is clear, and a tenth
  to a quarter with frost.

- `glass`: window glass has the window's corners. Its bend ran around corners
  as round as the bevel is deep (36 px by default), so the glass looked like a
  rounder pane set inside the window; at the rim it now follows the window's own
  corner radius and curve, easing to the rounder field further in.
- `glass`: window glass works with Omarchy 4.6, which no longer gives terminals
  a see-through background of their own. Kinetic now fades the windows it puts
  glass behind itself: the new Window opacity (`kinetic glass opacity`,
  `window_opacity`, 0.75 to start with; 1 leaves windows as they are) applies to
  the Glass apps (terminals by default), to floating windows or to all of them,
  following "Glass behind windows". Windows that are see-through already, such
  as every window under Omarchy's Glassy, get the glass as before.
- `wall`: the engine times one frame in four on the GPU instead of every frame
  (enough for adaptive resolution), and the fill monitor no longer forces an
  extra flush mid-frame: less driver work per frame, most of all on tiled GPUs.

- `bar`: the pill's hooks find their places in Omarchy's bar by what it is
  made of (an object by its type and a property that sets it apart, a line by
  how it starts), no longer by exact text: indentation, comments, lines added
  or reordered and changed values leave them working, and values they change
  keep Omarchy's own (the side margins). A part that no longer fits (the
  islands shape, the double-click cycle) is left out and the bar is built
  without it; only when the pill itself does not fit does the previous build
  stay. A build must parse and compile in the shell before it replaces the one
  in use.
- `bar`: installing and `kinetic update` go on when the pill does not fit this
  Omarchy's bar: the rest installs and the bar keeps its previous build, so the
  Kinetic update that follows Omarchy can arrive.

### Fixed

- `bar`: the pill bar was stuck on its build from before Omarchy 4.6.0rc2,
  whose bar rewrote the line the pill read its settings beside; the rebuild
  after the update stopped there. The pill now reads them from the bar's config
  itself, without a hook.
- `bar`: installing and updating stopped at "Checking the bar hooks" on
  Omarchy 4.6, whose bar no longer has the hover strip and the center
  sections' `boxStart` two hooks were anchored on. Both hooks follow the new bar.
- `glass`: the Hyprland plugin (window glass and the selection light) builds
  for Hyprland 0.57, which moved windows' class, opacity, rounding and
  decorations into separate parts, hands render passes a render context, and
  replaced the hyprctl command and event APIs.
- `glass`: on Hyprland 0.57, with the selection light on, window glass lost
  its frost and tint and everything drawn after the light (windows meant to be
  solid too) let what was behind it show through. Hyprland now remembers the
  blend function it last set, and the plugin changed it for the light behind
  Hyprland's back; it goes through Hyprland's own calls now.
- `wall`: on Omarchy 4.6 the background guard took the shell's new clear layer
  (it takes the desktop's clicks while the shell's background is suspended) for
  a cover: at every login and engine start it handed the shell's still back for
  a moment, suspended it again, and then waited on that layer for good. The
  guard now knows that layer by when it appears, and still waits for real covers.
- `bar`: with glass off (or the bar's glass set to Hyprland's blur) the bar got
  no blur at all: the rule Kinetic writes for it asked for Omarchy's glass
  settings in a way Hyprland could not follow while checking the file by
  itself, so the rule was refused and never written.
- `wall`: an engine that did not stop cleanly left the shell's background
  suspended, and on Omarchy 4.6 the next engine waited on the shell's click
  layer and never handed the background back when it stopped. It takes the
  suspension over after a minute.
- Installing could reset `shell.json` to Omarchy's defaults (the bar's layout,
  the dock, the pill and the app all gone) when the shell was saving the file
  at the same moment: Omarchy's helper reads an empty file as no settings.
  install.sh waits for a whole file, and puts it back as it was if anything but
  the bar's plugin, the plugins list and Kinetic's widget came out different.
- Tests: the pass-through test reads Omarchy 4.6's new place for the
  per-monitor workspace blocks (`omarchy/monitors/workspaces`).
- `wall`: the engine's memory grew without end on Snapdragon laptops: Mesa's
  Adreno driver (freedreno) keeps about 100 bytes for every batch of GPU work
  until its GL context is destroyed, a few kilobytes a frame, gigabytes after a
  few days. The engine now moves to a fresh context, which shares every
  texture and shader with the old one, whenever its heap has grown by 24 MB,
  and destroys the old one: the memory goes back, nothing is recompiled, and
  simulations go on where they were. Drivers that keep nothing are left alone.

- Switching off a module that nothing depends on failed from the app (and
  from any script): `kinetic` read an empty line as a dependent module and
  stopped to ask about it, with no terminal to ask on.

## [0.1.0] - 2026-11-20

The first release. Changed and Fixed are against `0.1.0-dev`.

### Added

- `wall`: the `kinetic-wall` engine and 33 live wallpapers in the Omarchy
  theme's colors, reacting to sound and pausing when covered. Add more from a
  link, a folder or an archive (`kinetic wall add`), or start one with
  `kinetic wall new`.
- `bar`: the pill bar, built as hooks on Omarchy's own bar: five styles, two
  shapes, seven presets.
- `glass`: glass under the bar and behind see-through windows, drawn by a
  Hyprland plugin that is rebuilt when Hyprland updates.
- `light`: an animated glow around the focused window, with an attention pulse.
- `motion`: workspace and window animations with wallpaper parallax and
  pass-through switching, in seven presets.
- `preset`: a wallpaper, a bar and motion saved and applied together; six
  bundled.
- Modules switch on and off, and install from a link, a folder or an archive
  (`kinetic module install`).
- The Kinetic app, the bar widget, the `kinetic` CLI and Omarchy menu rows.
- Settings in the app (the gear beside Reload): updates, about, and
  attributions (also in `THIRD-PARTY.md`).
- `kinetic update`: check for and install updates from a branch of the
  repository Kinetic came from, in the terminal or Settings, or daily when the
  app opens. Updates use Kinetic's own copy, never your working copy.
- `kinetic settings`: the update branch, and whether to check.
- `kinetic reload`, and Reload in the app (Ctrl + R or F5): restarts the engine,
  glass plugin, bar and app.

### Changed

- Installing needs nothing beyond a stock Omarchy: the engine builds with
  `make` instead of Meson and Ninja, and `install.sh` names only missing
  packages.
- Looks are now presets: `kinetic preset`, the Presets page and
  `~/.config/kinetic/presets/`. Reinstalling moves saved looks over;
  `kinetic look` and `kinetic app looks` still work for now.
- Galaxy Collision has many more settings: one to five galaxies; their shape,
  size and spin; their start, collision angle and speed, and how much each
  encounter varies; the spiral arms; the background stars and color; and a
  camera. It also has presets, draws 65,536 stars by default and skips those
  off screen, and Start over begins a new encounter.
- Wallpapers can have 38 parameters (was 22); one with more no longer loads,
  rather than silently losing the rest.
- `kinetic modules`, which the app runs after changes, answers in about 100 ms
  (was 170). A slider drag sends only its latest value and refreshes the
  module list once, when it stops.
- The app's Start over button has no description.

### Fixed

- Every install that changed the Omarchy menu left another timestamped backup
  of it; now there are two, the original and the latest.
- The wallpaper picker removed every preview if the wallpaper list failed.
- The app's Update button did nothing: `kinetic` passes `--yes` on as
  `KINETIC_YES`, which `kinetic update` didn't read. An update refused for want
  of a yes now says so in Settings.
- Swarm, Particle Life and Fireworks: the Size setting did nothing (a shader
  name hid it). Their default look is unchanged.
- Galaxy Collision drew a dense ring around each galaxy, and dimmed on
  workspaces with windows (wallpapers with trails can use `lw_trail_gain`).
- The app could miss the last change when a refresh was asked for during
  another.
- Module installs check archive size limits before unpacking, and a link's
  subfolder can no longer reach a sibling folder (`../src2` beside `src`).
- Added modules can no longer take a name `kinetic` itself answers to
  (`update`, `settings`, `status` …) or the app's own page ids.
- The engine cut commands off at 511 bytes, so a long `lens` line was applied
  wrong; it now takes 4 KB and refuses longer. A client that never reads its
  reply can't hold up the engine.
- The engine checked a cut-off path for an over-long wallpaper folder, and
  could list a wallpaper twice when its name was over 63 characters.
- `kinetic reload` said the engine restarted when it wasn't running, and left
  the plugin alone when only the light was on.
- `kinetic motion options` printed defaults as `True`/`False`.
- The wlr-layer-shell protocol file had lost its authors' notice; it is
  restored, and the glass plugin's corner code carries Hyprland's.

[Unreleased]: https://github.com/deseret-engineer/Kinetic/compare/v0.1.0...HEAD
[0.1.0]: https://github.com/deseret-engineer/Kinetic/releases/tag/v0.1.0
