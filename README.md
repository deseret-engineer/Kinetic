<div align="center">

# Kinetic

**A modular look-and-feel suite for [Omarchy](https://omarchy.org).**

Live wallpapers, rendered glass and fluid motion, as modules you can switch off, swap out or build on.

![Version 0.2.3-dev](https://img.shields.io/badge/version-0.2.3--dev-5b8def)
![Status: early development](https://img.shields.io/badge/status-early%20development-e5a50a)
![License MIT](https://img.shields.io/badge/license-MIT-3fb68b)
![Hyprland 0.56](https://img.shields.io/badge/Hyprland-0.56-58e1ff)
![Omarchy](https://img.shields.io/badge/Omarchy-Arch%20Linux-1793d1)

</div>

> [!WARNING]
> **Kinetic is in early development.** Expect bugs and breaking changes. Part
> of it runs inside Hyprland as a plugin, so a bug there can crash your
> session. Try it on a setup you can recover; removing the plugin removes all
> of it.

<div align="center">

![Four of Kinetic's live wallpapers: Aurora, Galaxy Collision (a whole encounter, sped up), Wormhole and Topo](docs/wallpapers.gif)

</div>

The parts work together: the glass bends the real wallpaper behind it, and the
wallpaper moves with your windows when you switch workspaces. Every part is a
module: switch off what you don't want, add more from a link, or write your own.

## Contents

- [Features](#features)
- [Installation](#installation)
- [What setup does](#what-setup-does)
- [Quick start](#quick-start)
- [Modules](#modules)
- [Live wallpapers](#live-wallpapers)
- [Glass](#glass)
- [The pill bar](#the-pill-bar)
- [Motion and parallax](#motion-and-parallax)
- [Presets](#presets)
- [Updating](#updating)
- [Troubleshooting](#troubleshooting)
- [Files](#files)
- [Uninstalling](#uninstalling)
- [Development](#development)

## Features

- **34 live wallpapers** in your Omarchy theme's colors, reacting to sound or
  pausing when covered. **Omarchy** is the tour: Omarchy's mark in 3D over a
  sea that mirrors it, under the real sky where you are, the view turning with
  the sun by day and the moon by night (or looking one way): the sun
  and the moon where they really are (the moon in its phase, NASA's map of it
  on it) and the 9,096 brightest stars where they are tonight, with clouds, rain or snow on the sea or
  on a window, and storms, set by hand or live from the weather, with flat or
  volumetric clouds. On a workspace switch it fizzes into particles where it
  is, breaks into its blocks, turns, flips, dives or glitches (the whole picture
  or just the logo), as quick as a tenth of a second, at the pace, strength and
  turns you like; it follows the pointer, moves with sound, and can be seen
  through a CRT, halftone dots, dithering, pixels, ASCII or VHS. Its mark can
  be a ring, a heart, a star, a few letters of yours or your own image
  (`kinetic wall logo <shape|image|text>`, or Mark › Logo in the app). At full
  resolution, drawn only where it changes, it takes about 2% of a Snapdragon X
  laptop's GPU at 30 fps and 2.5% at 60, under 5% even with the GPU at its
  lowest clock, and holds 240 fps on a 240 Hz screen at about 4.5% (and 7.5%
  of one CPU core).
- **Glass** under the bar and behind see-through windows that bends, frosts
  and tints what's behind it.
- **A floating pill bar** built on Omarchy's own: one capsule or separate
  islands, in five styles.
- **A selection glow** around the focused window, animated, with an attention
  pulse.
- **Motion with parallax**: workspace and window animations, with the
  wallpaper sliding along at its own depth.
- **Presets**: a wallpaper, bar and motion, applied in one step.
- **Add-ons**: wallpapers and modules from a link, a folder or an archive.
- **One app and one CLI** for all of it, with a search across every setting.

## Installation

Kinetic is an Omarchy shell plugin, `deseret-engineer.kinetic`. You need
Omarchy 4.6 or newer with Hyprland 0.56 or newer; Omarchy already has
everything Kinetic builds with.

From Omarchy's plugin directory, or by its link:

```bash
omarchy plugin add https://github.com/deseret-engineer/Kinetic.git --enable
```

The Kinetic app then opens on its **Set up** page. It lists what setup will
do and waits for you to click **Set up Kinetic**, which takes a minute or
two. Until then, only the bar widget and the app run, both inside the shell.
`kinetic setup` from a terminal does the same.

Or from a clone, which installs and sets up in one step:

```bash
git clone https://github.com/deseret-engineer/Kinetic.git
cd Kinetic
./install.sh
```

Either way, an earlier Kinetic (0.1, installed with its `install.sh`) is
moved over, and its bar widget keeps its place. If the bar doesn't change,
run `omarchy restart shell`.

### Dependencies

Everything below comes with Omarchy; setup checks for it, names any package
you've removed (`omarchy pkg add ...`) and installs nothing itself.

- **To build**: `make`, `gcc`, `pkgconf`, `jq`, `python`, `git`; the
  wallpaper engine links `wayland` (and `wayland-protocols`), `libglvnd`
  (EGL, OpenGL ES 3), `libpng`, `libjpeg-turbo` and `libwebp`, and
  `pipewire` when present (to react to sound); the Hyprland plugin builds
  against the `hyprland` package's headers (with `pixman`, `libdrm`,
  `pango`/`cairo`, `libinput`, `systemd-libs`, `libxkbcommon`).
- **To run**: Omarchy's shell (Quickshell) hosts the widget and the app,
  Hyprland the plugin, systemd's user manager the engine's service;
  `notify-send` for notices, `curl` for live weather.
- **On the network** (see below): the plugin's own repository, for a daily
  update check you can turn off; geo.omarchy.org, for roughly where you are,
  while Omarchy's weather location has no coordinates; Open-Meteo, for weather
  you set to live.

Nothing else is downloaded or bundled; the notices for code Kinetic includes
or follows are in [THIRD-PARTY.md](THIRD-PARTY.md).

## What setup does

The shell runs the widget and the app straight from the plugin's folder,
`~/.config/omarchy/plugins/deseret-engineer.kinetic`. The rest of Kinetic
can't run inside the shell, so setup installs it. Setup runs as your user,
never asks for root, and builds and writes nothing inside the plugin's
folder:

- **Builds from source**: the wallpaper engine (C) and the Hyprland plugin
  that draws window glass and the selection light (C++), with `make`, `gcc`
  and `pkg-config`. Build files go in `~/.cache/kinetic/build`. The engine
  and the bundled wallpapers go in `~/.local/bin/kinetic-wall` and
  `~/.local/share/kinetic/wallpapers`, and the Hyprland plugin in
  `~/.local/lib/kinetic`. If you've removed a package these need, setup
  names it and installs nothing.
- **A user service**: `kinetic-wall.service` starts the engine with your
  session. It only starts while the plugin is installed.
- **Inside Hyprland**: the plugin is loaded into the compositor (through
  Omarchy's Hyprland toggles in `~/.local/state/omarchy/toggles/hypr`), as
  are the window rules and animations you turn on.
- **A second shell plugin**: `kinetic.bar`, the pill bar, built from
  Omarchy's own bar. Omarchy chooses a bar by its plugin id, so it is a
  plugin of its own.
- **Your desktop**: `kinetic` and its helpers in `~/.local/bin`, a launcher
  entry, rows under **Omarchy menu → Appearance**, and two Omarchy hooks. One
  rebuilds the bar and the Hyprland plugin after Omarchy updates. The other
  keeps the terminals' see-through backgrounds after a theme change.
- **Your configuration**: setup changes only Kinetic's own rows in
  `~/.config/omarchy/extensions/omarchy-menu.jsonc` (between `// kinetic:begin`
  and `// kinetic:end`; the file as it was before is kept beside it as
  `.kinetic-original`, and as it was before the latest change as
  `.kinetic-backup`) and adds its hooks in `~/.config/omarchy/hooks`. Nothing
  else of yours changes until you turn a feature on in the app: the pill bar
  switches Omarchy's bar to `kinetic.bar` in `shell.json`, window glass's
  **Clear terminal backgrounds** writes a marked block into the current theme's
  terminal files, and motion writes Hyprland toggles. Turning a feature off,
  or removing Kinetic, takes each of these out again.
- **The network**: setup downloads nothing, and afterwards only these go
  out. The app checks for Kinetic updates once a day while it's open
  (Settings, the gear: you can turn that off). The Omarchy wallpaper (the
  default) works the sun, the moon and the stars out on your machine for where
  you are: from the coordinates of Omarchy's weather location, or, while it
  has none, from asking geo.omarchy.org once a week, as Omarchy's own weather
  panel does (your time zone's place until then). A wallpaper whose clouds or
  rain you set to **live** reads the weather every 20 minutes while it shows:
  `kinetic-wall-weather` sends Open-Meteo the coordinates of Omarchy's weather
  location (or asks geo.omarchy.org for them).

Setup runs again by itself after the plugin updates. Its log is
`~/.local/state/kinetic/setup.log`, and `kinetic setup status` says whether
it's current.

## Quick start

```bash
kinetic app                       # open the app
kinetic wall set fluid            # change the wallpaper
kinetic preset apply contours     # a wallpaper, a bar and motion together
kinetic bar preset lens           # a strongly bending glass bar
kinetic glass enable              # glass under the bar and behind see-through windows
kinetic light enable              # a glow around the focused window
kinetic motion preset parallax    # sliding workspaces with wallpaper parallax
kinetic status                    # everything, as JSON
kinetic reload                    # restart the engine, glass plugin, bar and app
kinetic update                    # what's installed (kinetic update check for newer)
```

The app is also in the launcher and under **Omarchy menu → Appearance →
Kinetic**. The 󰸉 widget on the bar handles the wallpaper; its gear (or
<kbd>o</kbd>) opens the app, where <kbd>Ctrl</kbd> + <kbd>1</kbd>–<kbd>9</kbd>
and <kbd>Ctrl</kbd> + <kbd>Tab</kbd> move between pages and <kbd>Ctrl</kbd> +
<kbd>F</kbd> searches every setting. Settings come in sections, each a card: a
dot marks one you changed (its ↻ puts it back, and the hint says to what), and a
section's **Reset** puts all of its changes back. Click a number to type one. A
wallpaper's settings have a search of their own at the top, and their sections
open and close by their headers (**Expand all** opens every one), as you left
them for each wallpaper.

## Modules

```bash
kinetic modules                   # every module, on or off
kinetic light disable             # switch one off
kinetic light enable              # and back on
```

Switching a module on switches on what it needs; switching one off asks first
if others depend on it. The app's Modules page does the same.

| Module | What it does |
|---|---|
| [`wall`](modules/wall/) | Live wallpapers |
| [`bar`](modules/bar/) | The pill bar |
| [`glass`](modules/glass/) | Glass under the bar and behind windows |
| [`light`](modules/light/) | The glow around the focused window |
| [`motion`](modules/motion/) | Animations, parallax and pass-through switching |
| [`preset`](modules/preset/) | Saved presets across the other modules |

Each has `kinetic <module> help`.

### Adding and writing modules

```bash
kinetic module install https://github.com/someone/kinetic-thing   # or a folder, or an archive
kinetic module remove kinetic-thing
```

Kinetic shows everything it would install and waits for your yes. In the app,
paste a link on the Modules page or drop it onto the window.

To write one, see [MODULES.md](MODULES.md). The built-in modules use nothing
yours couldn't, so they double as examples.

## Live wallpapers

![A dozen of Kinetic's wallpapers](docs/wallpapers.png)

Some wallpapers simulate a world (particles, ants, fluid, a garden) that picks
up where it left off; others react to sound, the time of day or a workspace
switch.

```bash
kinetic wall list                 # every wallpaper
kinetic wall set aurora           # show one
kinetic wall next                 # the next one
kinetic wall pause                # hold the current frame
```

### Adding wallpapers

```bash
kinetic wall add https://github.com/someone/kinetic-wallpapers   # a link
kinetic wall add ~/Downloads/nebula.zip                          # an archive
kinetic wall add ~/src/my-wallpaper                              # a folder
kinetic wall add ./nebula --as nebula-2                          # under another name
kinetic wall added                                               # the ones you added
kinetic wall remove nebula
```

A source can hold one wallpaper or a collection; each must build before it's
added. In the app, paste a link on the Library page or drop it onto the window.

### Making your own

```bash
kinetic wall new mine             # scaffold one in ~/.config/kinetic/wallpapers/mine
kinetic wall set mine             # it reloads live as you edit
```

A wallpaper is GLSL shaders plus a `wallpaper.toml`, described in
[modules/wall/WALLPAPERS.md](modules/wall/WALLPAPERS.md). Share it as a Git
repository and anyone can `kinetic wall add` the link.

## Glass

![The glass three ways: clear, frosted and prismatic](docs/glass.png)

The glass bends what's actually behind it, most at the rim, and can frost,
split into color fringes and catch a rim light. One set of options covers the
bar and the windows:

```bash
kinetic glass set refraction 24
kinetic glass set frost 2
kinetic glass set dispersion 0.3
```

| Option | Effect |
|---|---|
| `refraction` | How far the rim bends the image, in pixels |
| `frost` | Blur of what shows through; 0 is clear glass |
| `dispersion` | Color fringes where the glass bends most |
| `curvature` | Edge profile: below 1 a soft slope, above 1 a sharp rim |
| `saturation`, `brightness` | The color of what shows through |
| `specular`, `lightAngle` | Light catching the rim, and where it comes from |

The tint mixes the glass toward a color: the theme's `background` or `accent`,
or any color, or `none` for clear glass, `kinetic glass tint '#1b2a4a'` (`black` and `white` work too). The
app's Glass page picks it like the bar's tint: names, the theme's palette, or a hex.

Window glass goes behind terminals, and behind any window that is already
see-through. Glass shows only through a see-through window, so Kinetic fades the
windows it covers: `kinetic glass opacity 0.75` sets how solid they stay (1
leaves them as Omarchy has them). Terminals are not faded:
they get a see-through background of their own in the theme's terminal files, so
their text stays solid; `kinetic glass opacity 0` leaves nothing but the glass
and its tint behind it. Choose the apps with
`kinetic glass apps <class|class*|tag> ...`, or cover more with
`kinetic glass windows floating` or `all`. With Omarchy's Glassy windows
(Appearance → Windows), every window is see-through and gets the glass in place
of Hyprland's blur.

A small Hyprland plugin draws window glass. Setup builds it and Kinetic
rebuilds it whenever Hyprland is updated, by `omarchy update` or any other way;
`kinetic glass plugin` shows its state.

## The pill bar

The pill is Omarchy's own bar in a new shape, so it keeps up with Omarchy.

```bash
kinetic bar on liquid             # the pill, in the liquid style
kinetic bar shape islands         # separate capsules instead of one
kinetic bar set radius full
kinetic bar set tint accent
kinetic bar options               # every option, with its range and default
kinetic bar off glassy            # back to one of Omarchy's backgrounds
```

Styles: liquid, glass, frosted, solid and outline. Options apply live and are
saved under `bar.pill` in `~/.config/omarchy/shell.json`.

Kinetic builds the pill bar from the bar of the Omarchy you have, and builds it
again after every update (`omarchy update`, pacman, an AUR helper). If a new
Omarchy bar no longer has a place a part of the pill hooks into, the bar is
built without that part (the islands shape draws one capsule) and you get one
notification; if the pill does not fit at all, it keeps its previous build until
a Kinetic update follows. `kinetic bar status` says which.

## Motion and parallax

![A workspace switch: the windows move a whole screen, the wallpaper a quarter of one](docs/parallax.gif)

`kinetic motion` sets how workspaces switch, windows open, close and move, and
menus and notifications appear, each with its own duration and curve. With
**parallax**, the wallpaper pans a fraction of a screen per workspace while the
windows move a whole one.

```bash
kinetic motion preset parallax    # slide with the wallpaper at 0.25 screens per workspace
kinetic motion set parallax 0.4   # deeper
kinetic motion set workspaces slidevert
kinetic motion set workspaceCurve spring
kinetic motion off                # Omarchy's own animations again
```

Presets: `parallax`, `vertical`, `deep`, `springy`, `snappy`, `calm` and `omarchy`.

![Pass-through: Super + 4 from workspace 1 slides past 2 and 3 on a single curve](docs/pass-through.gif)

**Pass-through** (on to start with; `kinetic motion set passThrough false` turns
it off) slides past every workspace in between when you jump several at once.
Out of the box a switch slides in 200 ms and the wallpaper pans a hundredth of a
screen with it; the presets set their own.

`omarchy toggle animations` still turns all animation off.

## Presets

A preset is a wallpaper, a bar and motion, saved together.

```bash
kinetic preset list
kinetic preset apply ink
kinetic preset save mine          # save what's showing now
```

Yours are JSON files in `~/.config/kinetic/presets/`. Every part is optional,
and a preset changes only what it names, including the bar's and motion's own
presets:

```json
{
  "name": "Ink",
  "wall": { "wallpaper": "fluid", "preset": "Ink" },
  "bar": { "background": "pill", "preset": "lens" },
  "motion": { "preset": "parallax" }
}
```

Presets were called looks before 0.1.0: reinstalling moves saved looks over,
and `kinetic look` still works for now.

## Updating

```bash
omarchy plugin update deseret-engineer.kinetic   # Omarchy's way: shows the changes, asks first
```

Setup follows by itself (the app runs it in the background) and you get a
notification when it's done.

Kinetic can also update from a branch of its repository: `master` for
releases, `dev` for the newest work. Until you choose, it follows the branch
the plugin has checked out.

```bash
kinetic update check              # look for a newer version
kinetic update apply              # install it (asks first), set up, then restart the bar and the app
kinetic settings set updateBranch dev
kinetic settings set updateCheck off   # stop the daily check when the app opens
```

In the app: **Settings**, the gear beside Reload. The plugin's folder is a git
checkout, and updates move it forward in place, after Omarchy's plugin check.
An update never overwrites changes you made in that folder: it stops and
tells you. A Kinetic installed with `./install.sh` from a folder that isn't a
git clone turns into a checkout on its first update.

## Troubleshooting

**Setup stopped.** The app's Set up page says where, and **Try again**
reruns it. The whole log is in `~/.local/state/kinetic/setup.log`, and
`kinetic setup` from a terminal shows it as it runs.

**The wallpaper didn't come up.** Check the engine's log:

```bash
journalctl --user -b -u kinetic-wall
```

**There's no glass behind windows.** Run `kinetic glass plugin`. After a
Hyprland update, the rebuilt plugin loads at your next login.

**The bar didn't change.** Run `omarchy restart shell`.

**The pill looks different after an Omarchy update.** Run `kinetic bar status`:
it says whether the bar is built from this Omarchy's bar, and what it was built
without. `kinetic update check` looks for a Kinetic that follows it.

## Files

| Path | Contents |
|---|---|
| `~/.config/omarchy/plugins/deseret-engineer.kinetic/` | The plugin: Kinetic itself, a git checkout |
| `~/.config/omarchy/plugins/kinetic.bar/` | The pill bar, built from Omarchy's bar |
| `~/.config/kinetic/` | Your settings, wallpapers and presets (the app's in `settings.json`) |
| `~/.config/omarchy/shell.json` | The bar's options, under `bar.pill` |
| `~/.local/state/kinetic/` | Live state, saved wallpaper worlds, setup's and updates' logs |
| `~/.local/share/kinetic/` | Bundled wallpapers, `install.json` (what setup set up), the uninstaller |
| `~/.local/bin/kinetic*`, `~/.local/lib/kinetic/` | The commands, the engine and the Hyprland plugin |
| `~/.local/share/kinetic-modules/` | Modules you added |
| `~/.cache/kinetic/` | The engine's build and wallpaper previews |

## Uninstalling

```bash
omarchy plugin remove deseret-engineer.kinetic
```

Removing the plugin removes everything setup installed, a few seconds later:
the engine and its service, the pill bar, the Hyprland plugin and files, the
menu rows, the hooks and the commands. The bar goes back to Omarchy's.
Your settings, wallpapers and added modules stay. To remove those too, run
this instead (it removes the plugin as well):

```bash
kinetic uninstall --purge         # or ./uninstall.sh --purge in a clone
```

Once the plugin is gone, the `kinetic` command is too; the settings left are in
`~/.config/kinetic` and `~/.local/state/kinetic`, and added modules in
`~/.local/share/kinetic-modules`.

If the plugin's folder disappears while the shell isn't running, the cleanup
happens at your next login instead: the engine's service won't start without
the plugin.

## Development

```bash
make -C modules/wall -j           # build the engine into modules/wall/build
tests/run.sh                      # every offline test
docs/media.py                     # re-render this README's images
./install.sh                      # install this copy, uncommitted changes included
./install.sh --link               # or link it in, to work on it in place
omarchy plugin validate .         # Omarchy's own check of the plugin
```

Tests and media render offscreen, without touching your desktop. With
`--link`, QML edits load after `omarchy-shell shell reloadPlugins`.
[AGENTS.md](AGENTS.md) covers the layout and internals. Kinetic follows
[Semantic Versioning](https://semver.org); development builds carry `-dev`.
Changes are in [CHANGELOG.md](CHANGELOG.md).

## License

[MIT](LICENSE). Notices for the work of others that Kinetic includes or follows
are in [THIRD-PARTY.md](THIRD-PARTY.md) and under **Settings → Attributions**.
