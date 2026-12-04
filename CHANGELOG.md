# Changelog

Notable changes to Kinetic, in the
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) format. Kinetic follows
[Semantic Versioning](https://semver.org); while the major version is 0,
anything may change between releases.

## [Unreleased]

## [0.2.3] - 2026-12-04

### Security

- Adding a module or a wallpaper from an `.tar.xz` archive holds the xz decoder
  to 72 MB of memory. An xz file names its own dictionary size, up to 4 GiB,
  and the decoder asked for that much before the limit on what it unpacks to
  could apply. Every xz preset still unpacks (`-9` needs 65 MB); a bigger
  dictionary is refused unread.
- A zip is unpacked only if its entries are stored, deflated or bzip2: LZMA
  names its own dictionary size the same way, with no way to limit it, so it
  and newer methods are refused, as is an encrypted zip (with a message, where
  it was an error).
- A module or wallpaper from a git link is held to the limits before it is
  checked out: what arrives is kept as one pack file of at most about 80 MB
  (git runs under that file size limit), and the commit's files and folders are
  counted, and links refused, from its tree. Before, the whole repository was
  downloaded and checked out first. Git LFS files are not downloaded.
- An archive is unpacked in a process of its own, which the kernel holds to
  256 MB of memory, two minutes of processor time and files of at most about
  80 MB (`prlimit`): whatever an archive leads the tar and zip readers or a
  decoder to (a tar's extended headers could take over a gigabyte to hold while
  staying inside every other limit), it ends there, refused. Git runs the same
  way for a link (1 GB of memory), on one thread.
- A tar archive's entries are counted again while they are unpacked, in case
  the file changed after it was checked.

## [0.2.2] - 2026-12-02

### Security

- Adding a module or a wallpaper from an archive keeps to its limits while the
  archive's index is read, before anything is unpacked: the archive itself may
  be at most about 80 MB, every entry counts (folders too: at most 5,000 files
  and folders, 4,000 of them files, 64 MB in all), a zip with more entries than
  that is refused before its directory is read, and a compressed tar is
  unpacked no further than that while its headers are read. A folder is checked
  the same way before it is copied, and a broken archive is refused with a
  message rather than an error.

## [0.2.1] - 2026-12-01

### Added

- `wall`, Omarchy: the real sky. The sun and the moon are where they really are
  where you are (from the place the engine already knows for the sun), at their
  real relative size (both half a degree across) times a new Sun and moon size
  setting (5 by default, where the moon's seas and craters show; it was Moon
  size). The view turns with them (Looking toward: the sun and moon, by
  default): to the sunrise, across the day, to the sunset, then to the moon
  from its rise to its set, each a little right of the mark, turning toward
  each a little before it rises and never faster than 6 degrees a second; or it
  looks east, south, west or north. The moon is a ball lit by the sun from where the sun is, so its phase
  and the side it is lit from are real, with NASA's map of the moon on it,
  earthshine on its dark side, dim and orange as it rises, and its reflection
  on the water.
- `wall`, Omarchy: the real stars: the Yale Bright Star Catalog's 9,096,
  each where it is tonight, as bright as its magnitude and in its own color, a
  little unsteady low in the sky and mirrored by calm water; the Milky Way lies
  along the real galactic plane. A bright moon washes out the faint ones first.
- Wallpapers get `uPlace` (latitude, longitude, the day, the UTC offset), so a
  shader can work the sky out itself. `KINETIC_PLACE=lat,lon[,offset]` and
  `KINETIC_DATE=YYYY-MM-DD[THH:MM]` fix the place and the moment for offscreen
  renders and tests.
- `wall`: `kinetic-wall thumbnail ... --glass-scale <k>` gives the glass of
  `--glass` in the logical pixels of a screen at scale k, as the bar sends it
  there (the plugin's preview draws the bar's strongest glass with it).

### Changed

- `wall`: Omarchy is the default wallpaper (it was Aurora): a new setup
  shows it. A wallpaper you picked, or the one your `wall.toml` names, stays.
- `wall`, Omarchy: a set hour is an hour of today laid over an even day (6 is
  today's sunrise, 18 its sunset), with the sun, the moon and the stars where
  they are then. Golden hour is a sunrise ahead now (hour 6.5), as is the
  default set hour. The sun's and the moon's paths on the sea reach from under
  them toward the horizon as far as the waves allow, for a light at any height.

- `wall`, Omarchy: the mark glows. Neon is emissive now (all of it lit, brightest
  along its edges, with a bloom around it, easing off at high Glow so it never
  blurs) and the default material (it was glass); the mark faces you by default (it was turned a little) and still
  rocks on the air; and the sea is calmer by default (waves 0.3, wind 0.25), a
  clean mirror of the mark.
- The plugin directory's picture (`preview.png`) is the Omarchy wallpaper at
  night under Kinetic's glass pill (the moon in Gemini, Orion rising);
  `docs/media.py preview` renders it.

### Fixed

- `wall`, Omarchy: the sun's disc no longer comes out cyan where it is
  brightest (the tone curve overflowed in half floats).

## [0.2.0] - 2026-12-01

### Added

- Kinetic is an Omarchy shell plugin, `deseret-engineer.kinetic`, ready for
  Omarchy's plugin directory: `omarchy plugin add
  https://github.com/deseret-engineer/Kinetic.git --enable` installs it,
  `omarchy plugin update` updates it, `omarchy plugin remove` removes it, and
  `omarchy plugin validate` accepts it. The bar widget and the app are one
  plugin now; they were two, `kinetic` and `kinetic.app`.
- `kinetic setup` sets up everything Kinetic runs outside the shell, from the
  plugin's folder: the engine and the Hyprland plugin (built from source), the
  user service, the pill bar, the commands, the launcher entry, the menu rows
  and the hooks. The app asks before the first setup, on its new Set up page,
  and setup runs again by itself after an update of the plugin.
  `kinetic setup status` says whether it is current, and its log is in
  `~/.local/state/kinetic/setup.log`. An earlier Kinetic is moved over: its
  bar widget keeps its place under the new id.
- Removing the plugin removes Kinetic. Setup keeps an uninstaller outside the
  plugin's folder; the app runs it whenever it unloads, and it acts only once
  the folder is gone. It takes the engine and its service, the pill bar, the
  Hyprland plugin and files, the terminals' backgrounds, the menu rows, the
  hooks and the commands, and gives the bar back to Omarchy. Your settings stay.
  The engine's service won't start without the plugin, so a folder removed
  while the shell wasn't running is cleaned up at the next login.
  `kinetic uninstall [--purge]` does the same from a terminal, plugin included.
- `wall`: Omarchy, a new wallpaper and a tour of the engine. Omarchy's mark,
  its icon's 15 × 15 blocks, floats in 3D over a sea that mirrors it: glass that
  shows the sky behind it bent by its rounded edges, blue a little more than
  red (holding your battery's charge as a liquid, if you like), chrome, neon,
  solid or a flickering hologram, in your theme's accent, its colors, Omarchy's
  green or your own. The sky follows the hour, live by your clock or set: the
  sun crosses it and sets ahead of you, its light runs across the water as a
  column of glints, and at night the stars come out and the moon, in tonight's
  phase, hangs low to the right of the mark and lights its own path on the sea.
  The sun rises, climbs and sets as it does where you are on today's date
  (worked out on your machine from Omarchy's weather location, or your time
  zone's until it is known); a set hour is an hour of an even day, so a preset
  looks the same in any season. Clouds, rain or snow and storms with lightning
  are yours to set, or live from the weather at Omarchy's weather location.
  Volumetric clouds (a switch) heap up like cumulus with flat bottoms and
  rounded tops, lit through by the sun or the moon: shaded underneath, silver
  toward the light, warm at golden hour, moonlit at night with the stars
  between them; they are drawn a little each frame, so no frame costs more for
  them. Rain rings the sea or runs down a window in front of you
  that fogs up, or both. The sky can be your Omarchy background instead,
  mirrored in the sea. One switch, Everything live, makes the hour, the sky,
  the weather and the moon follow the real ones.
  - On a workspace switch (or a theme change, a beat, a click: your choice) the
    mark fizzes into tens of thousands of particles where it is and comes
    straight back, breaks into its 95 blocks tumbling, turns, flips, dives into
    the sea and rises, glitches, or picks one at random, in 0.1 to 5 seconds.
    Its pace (smooth, snappy: a burst that settles back, or steady: out,
    holding, back), its strength (how far the pieces fly, how deep it dives, how
    hard it glitches), how many times it turns or flips and which way, and
    whether a glitch tears the whole picture or only the logo are yours to
    set. Lights on the water, one per workspace, can glow for the one you are
    on (off to start with).
  - It can turn toward the pointer or follow it around, and a click rings the
    water. With sound on, you choose what moves with it: the glow, the sea, a
    15-band equalizer standing out of the mark's face, the camera, lightning on
    the beat.
  - Looks: an old CRT (curve, scanlines, aperture grille, shadow or slot mask,
    color fringes), halftone dots (circles, squares, diamonds, lines, crosses
    or rings, on a square or hexagonal screen, any angle, size, contrast,
    softness and minimum, in the picture's colors, your theme's, ink on paper,
    or CMYK's four screens), dithering (Bayer, noise or lines), big pixels,
    ASCII or a worn VHS tape, each mixed in as much as you like; bloom, god
    rays, filmic tone mapping, grading, vignette and film grain.
  - Its settings in sections you open and close, with a search over all of them:
    Everything live on top, then the mark, the sky, the weather, the sea,
    motion, the camera, Omarchy, sound, the look, the picture and performance,
    each setting shown only when it applies, and a search that finds a setting
    in any section (and says what shows one that is hidden); four quality levels and 15
    presets (Golden hour, Midnight neon,
    Storm, Rainy window, Snow, Live, Hologram, Newsprint, Pop art, CMYK print,
    Arcade, Terminal, Low power...). The bundled preset Omarchy puts it under
    liquid glass islands.
  - The mark's edges are smooth: each pixel at its edge is covered by how near
    its ray passes, and highlights on its rounded edges are as wide as a pixel
    there, so they no longer break into dots or leave a line between blocks.
  - Built to cost little: the sky is drawn every few frames, and when the
    camera has moved, into a buffer the sea reads its reflections from; the
    clouds are fixed to the world, all the way round, and drawn a band a frame;
    the sea has its own pass at full rows and 2 columns in 5, finished there
    (glow, tone, vignette) so the picture only reads it, in bands a frame (half
    of it at 45 fps and more, a quarter at 240, so each part is drawn 60 times
    a second at least), the far sea (which hardly moves on screen) half as
    often; the mark is drawn as the 13 boxes it is made of, again only once it
    has moved most of a pixel; the picture is drawn only where it changed,
    with a half-precision filmic curve, and a transition redraws only where it
    plays (all of it only for the cubes and a whole-picture glitch); the
    particles and cubes cost nothing until a transition plays. It runs steadily
    at the engine's frame rate cap (60 unless you raise it). At 1920 × 1200
    on high, on a Snapdragon X laptop (Adreno X1-45), in a compositor: 2.1% of
    the GPU at 30 fps and 2.4% at 60 with the GPU at 550 MHz, where it stays
    while the wallpaper runs; with its clock capped, 2.9% and 3.4% at 380 MHz
    and 3.8% and 4.5% at 280 MHz, its lowest; and 2.5–4% of one CPU core. On a
    240 Hz screen it holds 240 fps (239 at its slowest half second), at 4.5% of
    the GPU at 550 MHz and 7.5% of one CPU core; 5.6% with volumetric clouds;
    and on a busy desktop (a workspace switch every four seconds, the pointer
    moving, clicks) about 9%, with no frame's GPU work over half its time.
- `wall`: the Omarchy wallpaper's floating logo can be changed (Mark › Logo):
  Omarchy's mark, a ring, heart, star, diamond or bolt, a few letters of your
  own (up to 24, on up to three lines), or your own image (PNG, JPEG or WebP:
  what stands out in it becomes the blocks). Choose or drop the image in the
  app, or run `kinetic wall logo <shape|image|text>`. Every logo is glass,
  chrome or neon with the same rounded edges, reflection, particles, cubes and
  glitch as Omarchy's mark, at the same cost, and Omarchy's mark itself draws
  exactly as before.
- `wall`, for wallpaper authors: a `text` setting type (a string, saved like any
  setting, never compiled into shaders; `file = "image"` asks the app for a
  picker), and the `@logo` channel, a logo as blocks built by the engine from
  the `logo`, `logoText` and `logoImage` settings (layout in `src/logo.c`).
- `wall`: live weather for wallpapers. A wallpaper can let a setting follow the
  weather (`weather = [...]` in wallpaper.toml, a choice with a `live` option);
  while one shows with it on `live`, the engine reads the weather every 20
  minutes through `kinetic-wall-weather` (Open-Meteo, at Omarchy's weather
  location) and hands shaders `uWeather`: cloud cover, rain and thunder.
  Nothing goes on the network otherwise. `kinetic-wall status` shows the
  latest reading. `uWeather2` adds sunrise and sunset there, wind and the
  temperature. Every reading keeps the place it was for, and the engine works
  the sun out from it; a wallpaper that follows the sun (`sun = true`) has the
  helper find the place alone (`kinetic-wall-weather --place`, geo.omarchy.org
  as Omarchy's weather panel asks it) once a week while Omarchy's weather
  location has no coordinates.
- The app searches every setting: Search settings at the top of its sidebar
  (Ctrl + F) finds a setting of the wallpaper, the bar, motion, glass, the light
  or the engine by its name or what it does, to change right there, under the
  page it lives on.
- `wall`: more for wallpaper authors, in wallpaper.toml (WALLPAPERS.md):
  - `specialize = true` compiles a wallpaper's choices and switches into its
    shaders as constants (and each slider's being at zero, `lw_off_<name>`),
    so the GPU runs only the paths in use; changing one rebuilds the shaders
    in place, without a blink or a reset. The Omarchy wallpaper runs about a
    fifth faster for it.
  - Settings come in groups (`group`), and show only when they apply
    (`when = "effect=dots|dither & quality!=low"`): the app folds the groups and
    hides what doesn't apply, the same rules the engine uses to skip passes.
  - A pass can run only when its `when` holds, only for a while after an event
    (`active_after = ["workspace", "theme", "click", "beat"]`, `active_for`),
    at full rate after one and every Nth frame otherwise (with `every`).
  - A pass marked `uniforms = true` (up to 64 texels) works out per-frame
    values once on the GPU; every pass after reads them as uniforms
    (`lw_Frame[i]`), copied on the GPU, never read back.
  - Up to 16 buffers and 12 channels (`iChannel0`..`iChannel11`), and more than
    that is an error rather than passes quietly dropped; `audio = "optional"`
    listens only while a setting asks for sound; `uThemeAge`, the seconds since
    the theme changed; chips labeled from `options` on a bits setting.
  - `scissor = N`: a geometry pass draws, and clears, only inside the rectangle
    the uniforms pass worked out (`lw_Frame[N]`), read back a frame or two late
    without ever waiting on the GPU: a mark that fills a fifth of the screen no
    longer clears and writes the whole of it.
  - `mipmap = N` keeps a buffer's smaller copies to N levels (each one costs a
    copy every time it is drawn); `format = "r11g11b10f"`, three floats in 32
    bits, for big HDR buffers at half the memory traffic of rgba16f.
  - `iScreen`, the size of the picture the wallpaper makes, in every pass;
    `LW_FRAGMENT`, `LW_VERTEX` and `LW_GEOMETRY` defined by stage, so common
    code can hold what only one stage compiles; `lw_hears`, whether the
    wallpaper listens to sound now, compiled in when it specializes: what
    reacts to sound costs nothing while nothing is heard.
  - `active_after = ["pointer"]`: at full rate while the pointer moves.
  - A pass drawn every Nth frame runs every frame for half a second after a
    setting changes, so the change shows at once.
  - Drawn only where it changed: `damage` on the image (a rectangle of
    `lw_Frame` it changes by itself) and on passes (all, none, or their own
    rectangle) has the engine draw only what changed since the frame the swap
    chain's buffer holds (its buffer age), and tell the compositor only that;
    `phase` lets passes that change all of it share their frames.
  - `fps_active`: faster for a moment while something moves (after a switch, a
    click, a beat, the pointer), then back; `@fps_active` per wallpaper in the
    app's Performance section. `every_fps` keeps passes drawn every few frames
    at their pace in seconds at any frame rate, and `hz` caps a pass's updates.
  - `interlace = true`: at 45 fps and more a scissor pass draws its rectangle
    in bands, one a frame, as many as keep each drawn 60 times a second (two up
    to 150 fps, four at 240), and `slow = f` the top f of it half as often;
    `slices = N` draws a full-screen buffer a band at a time, N in turn, `every`
    frames apart (in place: costly fields such as volumetric clouds never make
    a costly frame), and whole when its events come; `moved = N`
    draws a pass as soon as what it draws has moved most of a pixel on screen,
    not on a timer; `scale = [x, y]` scales a buffer's columns and rows
    apart; `samples = N` draws a geometry pass multisampled;
    `format = "rgb10a2"` keeps a finished picture in 32 bits without banding.
  - `uSun`, the sun where you are today (sunrise, sunset, its height), worked
    out by the engine for every wallpaper; `sun = true` lets one ask for a
    closer place than the time zone's (see Live weather).
  - `kinetic-wall bench <id> --fps 30` paces the frames as a display would and
    reports the share of the time the GPU is busy with them (what nvtop shows),
    the clock it ran at, and what a frame costs at full clock (the driver's
    own counters). `thumbnail ... --since-switch <s>` shows what a wallpaper
    does that long after a workspace switch; `bench --passes` adds each pass's
    GPU time, and `KINETIC_DAMAGE_DEBUG=1` what each frame changed and drew;
    `bench --events` plays a workspace switch, the pointer moving and a click
    every four seconds and reports each frame's GPU time (median, 99th
    percentile, worst); `KINETIC_CPU_DEBUG=1` logs the drawing thread's CPU
    time a frame, by phase.
    `KINETIC_GL_DEBUG=1` prints the
    driver's messages (with Mesa's freedreno and `FD_MESA_DEBUG=shaderdb`, each
    shader's instruction counts). A shader that does not compile shows its
    errors, no longer hidden behind its warnings.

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

- `motion`: out of the box a workspace switch slides in 200 ms (was 450),
  passes through the workspaces in between when you jump several (with the
  switches at the same time), and the wallpaper pans 0.01 of a screen (was
  0.25). Settings you made stay.
- `wall`, Omarchy: on a switch the mark glitches by default (the mark alone, the
  sky and the sea holding still but its reflection), in 0.3 s (it fizzed into
  particles in 1.6 s); the glint across the mark when the window focus changes
  is off by default, and can come now and then (about one change in five) or
  every time.
- `wall`, Omarchy: the glitch shows in the water. The reflection tears and pulls
  its colors apart as the mark does, row for row (rows are counted from the
  water line both ways), with a glitch over the whole picture or on the mark
  alone.
- The app's settings come in cards, one per section, each with how many of its
  settings you changed and a Reset for all of them. Rows line up their
  controls in one column, a dot marks a changed setting, its reset says what it
  goes back to, and you can click a number to type one.
- The wallpaper's settings come in sections you open and close by their
  headers, several at once and as you left them for each wallpaper, with each
  section's changed count and Reset on its header, and Expand all / Collapse
  all.
- A search at the top of the wallpaper's settings, in the app and the bar's
  panel, finds a setting in any section, including one hidden until another is
  on. The app's sidebar still searches every setting of Kinetic.
- The Motion and Glass pages lead with their on/off switch; presets, Modules
  and Presets are cards too, and each module has a button to its settings.
- Sliders in the app follow the theme's colors.
- `wall`: a setting that changes a wallpaper's shaders (`specialize`) no longer
  stops the picture while they build: they are built on a thread of their own
  with its own GL context, finished there (the driver's part too), and go in
  together; the ones before are let go a moment later, a frame at a time. A
  change used to freeze the Omarchy wallpaper for about half a second, and now
  costs a frame at most, at 240 Hz. `KINETIC_BUILD_INLINE=1` builds them in place as before.
- Kinetic runs from its plugin's folder. There's no second copy of the suite
  in `~/.local/share/kinetic` any more, so the app, the bar widget and
  `kinetic` are always the same version. The commands in `~/.local/bin` are
  small scripts that run the plugin's.
- The app and the bar widget load straight from the plugin's files, with
  nothing generated (`KineticEnv.js`, `schema.js`), so they load before setup
  and after any update. They read the option schemas from the modules' own
  `schema.json` as those change.
- The engine builds in `~/.cache/kinetic/build`, never inside the plugin's
  folder: the shell reloads a plugin on every change there. Setup installs
  and restarts the engine only when it has changed, so an update that leaves
  the engine alone doesn't make the wallpaper blink.
- `install.sh` installs the copy it runs from as the plugin, then sets it up.
  From a git clone, the plugin is a checkout of the clone's commit, with any
  uncommitted changes on top, tracking the clone's remote. `--link` links a
  working copy in instead.
- `kinetic update` updates the plugin's checkout in place, then runs setup.
  It moves only forward or to another branch, never over changes of your own,
  and only after Omarchy's plugin check, which it rolls back from if the
  check refuses. It no longer keeps a clone of its own in `~/.cache`. It
  refuses a branch from before Kinetic was a plugin.
- `glass`: the Hyprland plugin is rebuilt when Kinetic brings a new one, not
  only for a new Hyprland.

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

- `wall`: at high refresh rates a frame now and then waited for a timer and
  missed its refresh (a dropped frame every few seconds at 240 Hz): a frame
  callback that comes a little early draws, within half the display's refresh
  period.
- `wall`: the FPS monitor drew the whole wallpaper every frame, doubling its
  cost while you watched it; only its own panel is drawn again now.
- `wall`: the glass under the bar was drawn again every frame, with the
  wallpaper under it, which at 60 fps cost half as much again as the Omarchy
  wallpaper itself. It is drawn again only when what is under it changed (or
  the glass did).
- `wall`: with the frame rate cap set above the screen's refresh rate (240 on a
  60 Hz panel), the engine planned for frames it never drew: the sea came in
  quarters, each drawn 15 times a second, with seams between them, and the slow
  scenery fell behind. It goes by the rate it really draws at now.
- `wall`: while the app was open the wallpaper stalled for about 90 ms every two
  seconds: describing the engine to it read every wallpaper's wallpaper.toml.
  That list is kept now, and read again only when a wallpaper is added, removed
  or changed.
- `wall`: `kinetic-wall stats` shows the share of frames drawn only where they
  changed, the buffer age, and why any were drawn whole.
- `wall`: `kinetic wall param <name> default` puts a setting back to the
  wallpaper's own; for `@fps` it used to mean 0, drawing only on a change.
- `wall`: giving memory back after a GL context renewal took the drawing
  thread up to 30 ms; it is done on the build thread.
- A setting saved in a config file but equal to its default no longer counts
  as changed.
- The app showed a bits setting's value as the numbers of its chips ("01"); it
  names them now ("switch, theme"). Acronyms among a setting's options are in
  capitals (CRT, VHS, ASCII, CMYK), not "Crt".

- `wall`: adaptive resolution shrank the picture to 40% on GPUs that slow
  their clock when there is little to do (the Snapdragon X's Adreno, among
  others): the slower clock made each frame take longer, which read as over
  budget, which lowered the load and the clock again. A frame's cost is now
  measured at the GPU's full clock (the driver's own counters), or, where the
  driver doesn't tell, the resolution drops only while frames are late.

- `wall`: a wallpaper with more than 8 buffers or 8 channels lost the rest
  without a word (a later pass then failed as "not a buffer name").
- `wall`: a long wallpaper path or background link could overflow the stack
  while being resolved; an image too large to hold, or a WebP with a broken
  header, was not refused before it was decoded.
- `wall`: a wallpaper's noise (`lw_noise`, `lw_fbm`) could read another texture
  for the rest of a frame: the engine built a buffer's mipmaps, and made new
  buffers, on whatever texture unit was active, which after a pass with no
  channels was the noise's. It now does its own texture work on a unit no
  shader reads.
- `wall`: a buffer that updates every Nth frame (`every`) is drawn at once when
  it is new or resized, instead of staying empty until its turn.
- `kinetic setup`'s log (shown on the app's Set up page when setup stops) no
  longer holds the terminal's bold codes.
- `install.sh` and the uninstaller knew whether the Omarchy shell was running
  only by asking it in quiet mode, which always answers yes.
- Every change Kinetic makes to `shell.json` (`kinetic bar`, presets, setup)
  waits for the file to read whole, and refuses rather than guess when it
  doesn't. The shell saves the file in place, and Omarchy's helper read a
  half-written file as no settings, writing its defaults over the bar layout,
  the dock and the pill. Only `install.sh` guarded against this before.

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

[Unreleased]: https://github.com/deseret-engineer/Kinetic/compare/v0.2.3...HEAD
[0.2.3]: https://github.com/deseret-engineer/Kinetic/releases/tag/v0.2.3
[0.2.2]: https://github.com/deseret-engineer/Kinetic/releases/tag/v0.2.2
[0.2.1]: https://github.com/deseret-engineer/Kinetic/releases/tag/v0.2.1
[0.2.0]: https://github.com/deseret-engineer/Kinetic/releases/tag/v0.2.0
[0.1.0]: https://github.com/deseret-engineer/Kinetic/releases/tag/v0.1.0
