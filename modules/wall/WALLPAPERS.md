# Kinetic wallpapers

The `wall` module's reference: engine options, the bundled wallpapers, how they
follow Omarchy, and how to write your own. Everything here is also reachable
as `kinetic wall <command>` or the `kinetic-wall` binary.

## Configuration

```bash
kinetic wall config                      # every global option, grouped, with ranges
kinetic wall config dim 0.3              # set one live
kinetic wall config dim default          # back to wall.toml / built-in default
kinetic wall params                      # the running wallpaper's parameters and presets
kinetic wall param birth 72              # set one (remembered per wallpaper)
kinetic wall param @fps 15               # per-wallpaper frame rate / @scale resolution
kinetic wall preset "Day & Night"
kinetic wall param-reset
kinetic wall restart                     # start the wallpaper over (replants a garden)
```

| Group | Options |
|-------|---------|
| Performance | `fps`, `fps_occupied`, `render_scale`, `adaptive`, `fps_monitor`, `gpu_budget_ms` |
| Appearance | `time_scale`, `dim`, `transition_ms`, `theme_fade_ms` (how far wallpapers move with workspaces is `kinetic motion set parallax`) |
| Sound | `sound_react`, `sound_strength`, `audio_gain` |
| Behavior | `pause_fullscreen`, `pause_occupied`, `pointer`, `suspend_shell`, `hot_reload`, `layer` |
| Battery | `battery.mode`, `battery.fps`, `battery.scale`, `battery.pause_below` |
| Rotation | `shuffle_minutes`, `shuffle_order` |

### Reacting to sound

Turn on **React to sound** (`kinetic wall config sound_react true`, or the Sound group in
the panel's Engine tab) and wallpapers respond to whatever the system plays: music,
video, notification sounds. Every wallpaper's clock surges with loudness and kicks on
each onset; many also react in their own way: Pond drops a stone, Fireworks fires a
shell, Smoke puffs, Swarm sends a shock wave, Reaction-Diffusion and Petri seed new
growth, Life sparks, Particle Life scatters, Galaxy flares. Each wallpaper has a
**React to sound** setting (`global` follows the switch, or force `off` / `on`):

```bash
kinetic wall param lw_sound on       # just this wallpaper, whatever the global switch says
```

The capture reads PipeWire's monitor of your output, which carries the signal before
volume and mute, so it reacts even when your speakers are muted. It only runs while a
visible wallpaper is listening.

### When the screen fills

Simulations that can fill the screen (Game of Life, Reaction-Diffusion, Petri, Sandbox) get a
**When the screen fills** setting: `continue`, `restart` (crossfade into a fresh random
start), or `reverse` (the default: run it back until most of it is gone, then let it grow
again from what is left; Sandbox opens its floor and drains like an hourglass). "Full" means past a coverage threshold, or no longer spreading
for a while, since a finished coral pattern only covers a fifth of the pixels. Life also
restarts if it dies out. `kinetic wall stats` shows the current fill level.

### Wallpapers that keep growing

Garden and Sandbox save their world to `~/.local/state/kinetic/wall/<id>/<monitor>/` every
five minutes and whenever you switch away or log out, and carry on from there next time:
the garden you leave on Friday is still growing on Monday. `kinetic wall restart` (or a
fresh start from the fill monitor) wipes the saved world and starts over.

### Measuring speed

```bash
kinetic wall fps                 # toggle the on-screen FPS monitor (or: kinetic wall fps top-right / off)
kinetic wall stats               # one line per monitor: fps, avg/worst frame time, GPU ms, CPU %, size
kinetic wall stats -w            # the same, refreshed every second
kinetic wall bench               # offscreen GPU cost of every wallpaper on this machine
kinetic-wall bench omarchy --fps 30   # paced as on a display: the GPU's busy share and clock
kinetic-wall bench omarchy --passes   # then each pass's GPU time (timer queries)
```

A GPU with little to do slows its clock, so the time a frame takes says less about what it
costs than about how busy the clock is kept. `bench <id> --fps N` draws a frame every 1/N s for
a few seconds, as a display would, and reports the share of the time the GPU was busy with
them (what nvtop shows), the clock it settled at, and what a frame costs at the GPU's full
clock (the driver's own cycle counters, from the process's DRM fdinfo): the number to compare.
Adaptive resolution measures the same way. The bench draws onto two targets in turn, as a
swap chain does, so a wallpaper drawn only where it changes is measured doing that.
`KINETIC_DAMAGE_DEBUG=1` prints, frame by frame, what changed and what was drawn. With
`KINETIC_BENCH_NOWAIT=1` it never waits for the GPU between frames (a wait raises some
drivers' clock, as msm's does).

The monitor (`fps_monitor` in the Engine tab) shows measured frame rate against the
cap, average and worst frame interval, the GPU time of the last frames (timer query),
the daemon's CPU use, and the render size. It sits behind your windows like the rest
of the wallpaper, so look at an empty workspace.

Plus `[themes]` (theme → wallpaper), `[monitors]` (pin per output) and
`[params.<id>]` defaults in `~/.config/kinetic/wall.toml`; see
`integration/wall.toml.example`.

## Wallpapers

| | | |
|---|---|---|
| **Game of Life** — editable birth/survival rules, 8 rule presets, draw with the mouse | **Fluid** — a real incompressible solver on an endless wrapping sheet: jets of ink fold and mix, glossy shading; stir and splash with the pointer | **Pond** — rain ripples refracting your background |
| **Flow Field** — comets along a curl-noise field | **Lava Lamp** — merging metaballs | **Plexus** — linked drifting points |
| **Topography** — a randomly generated shaded relief map: rolling, ridged, billowy, mesas, islands, craters, dunes, canyons or glacial terrain; a new map every start, or pin a seed | **Skyline** — city whose windows follow the clock | **Truchet** — light flowing through tiles |
| **Snowfall** — layered snow with wind | **Wormhole** — audio-reactive tunnel | **Aurora**, **Mesh**, **Starfield**, **Orbit** |
| **Tide** — sea level is your battery | **Spectrum**, **Synthwave** — audio | **Glyphs**, **Petri**, **Daylight** |
| **Rain on Glass**, **Living Still** — animate your own Omarchy background | **Smoke** — a real incompressible fluid solver: buoyant smoke, pressure projection, vorticity; push it with the pointer | **Swarm** — up to 262k GPU particles riding a curl-noise current |
| **Particle Life** — species with secret attraction rules self-organize into cells and hunters (O(n²) on the GPU) | **Galaxy Collision** — one to five spiral galaxies, up to 131k stars, tidal tails then a merger; a camera you can zoom, turn and tilt, and a new encounter every few minutes | **Reaction-Diffusion** — Gray-Scott chemistry: coral, mitosis, worms, mazes |
| **Fireworks** — closed-form sparks over water; a volley on every workspace switch, a burst where you click | **Low Poly** — a real 3D triangle landscape with a depth buffer, sun from your clock, wireframe mode | **Garden** — a persistent garden: wildflowers, grasses, shrubs and trees grow, bloom, seed their neighbors and wilt, each generation inheriting its parents' genes; day and night follow your clock; click to plant |
| **Sandbox** — a persistent falling-sand world: spouts pour colored strata, rain pools into lakes, seeds sprout on wet sand, lightning starts fires; click to pour | **Ant Colony** — up to 16k ants of rival colonies forage by scent and dead reckoning, and roads emerge; click to drop food | **Omarchy** — the tour of the engine: Omarchy's mark in 3D (glass, chrome, neon, solid or hologram) over a sea that mirrors it; the sky follows the hour with tonight's moon, clouds, rain or snow over the sea or down a window, and lightning, set or live from the weather; on a workspace switch it fizzes into particles where it is, or into tumbling blocks, turns, flips, dives or glitches; it follows the pointer, moves with sound, and can be seen through a CRT, halftone dots, dithering, pixels, ASCII or VHS |

## Omarchy integration

| What | How |
|------|-----|
| Theme colors | `colors.toml` of the active theme becomes `uBackground`, `uForeground`, `uAccent`, `uPalette[16]`. Theme switches are picked up by inotify and cross-fade over 0.8 s; `uThemeAge` says how long ago, for a reaction (an `active_after = ["theme"]` pass) |
| Theme → wallpaper | `[themes]` in the config maps a theme to a live wallpaper |
| Your stills | `"@background"` hands a shader the current Omarchy background (`glass`, `living`) |
| Shell background | The shell's own background layer is suspended while a live wallpaper shows and restored on `kinetic wall off` or exit |
| Workspaces | Hyprland's event socket feeds `uWorkspace` (switch reactions), `uParallax` (how far wallpapers move; see `kinetic motion`) and the window count |
| Fullscreen | Rendering stops while a fullscreen window covers the output |
| Battery | Level and charging state (`uBattery`, see `tide`); on battery the engine throttles or pauses |
| Audio | PipeWire capture of what is playing, as `uAudio` and a spectrum texture; opened only while an audio wallpaper is visible |
| Pointer | `uPointer` / `iMouse` for wallpapers that ask for it |
| Time | `uDayTime`, local hours (`daylight`); `uPlace` (where and which day) for wallpapers that work the sky out themselves |
| The sun | `uSun`: sunrise and sunset where you are today, and how high the sun climbs, worked out by the engine with no network from the date and a place: the coordinates of Omarchy's weather location, else where the weather helper last found it, else your time zone's. A wallpaper with `sun = true` also has the helper look the place up once a week (`kinetic-wall-weather --place`: geo.omarchy.org, as Omarchy's weather panel does) while Omarchy's location has no coordinates |
| Weather | `uWeather` and `uWeather2` (sunrise, sunset, wind, temperature), read every 20 minutes while a wallpaper that shows follows it live (`kinetic-wall-weather`: Open-Meteo, at Omarchy's weather location); never otherwise |
| Menu, picker, service | Menu entries, `kinetic-wall-pick`, and a systemd user unit |

Keybindings are not installed. To add some, in `~/.config/hypr/bindings.lua`:

```lua
o.bind("SUPER + CTRL + W", "Live wallpaper picker", hl.dsp.exec_cmd("kinetic-wall-pick"))
o.bind("SUPER + CTRL + ALT + W", "Next live wallpaper", hl.dsp.exec_cmd("kinetic-wall next"))
```

Omarchy's `owe` daemon (video backgrounds) is left alone. Kinetic draws over it,
so pick a still background in Omarchy while the live wallpaper is on.

## Why it is cheap

- Event driven end to end: no polling timers. With a static wallpaper the process sleeps in `epoll`.
- Frames follow the compositor's frame callbacks, so nothing is drawn for a screen that is off, locked, or under a fullscreen window.
- Each wallpaper declares the frame rate and resolution it needs (`mesh` runs at quarter resolution, `daylight` draws one frame every two seconds). Lower resolutions go straight to the swapchain and the compositor scales them with `wp_viewporter`; there is no blit pass.
- A GPU timer query drives adaptive resolution: a frame over `gpu_budget_ms` shrinks the render size until it fits.
- The frame cap drops while windows cover the desktop and on battery.
- Value noise, the hot spot of most shaders, is one `textureGather` from a random texture on GLES 3.1+ instead of four ALU hashes per octave (about 2x faster for noise-heavy wallpapers), with full-precision interpolation so it never bands.
- Simulation buffers choose their format (`rg32f` carries two exact floats at half the bandwidth of `rgba32f`), can update every Nth frame (`every`), and solvers iterate inside one frame (`iterations`) without leaving the GPU.
- Particles are GPU points drawn straight from a state texture: no CPU work and no readback, whatever the count. Trails come from a blend that fades the target, not an extra pass.
- Targets that are about to be fully overwritten are invalidated first, so tiled GPUs (Adreno, Mali) skip loading them into tile memory; depth buffers never leave it.
- Theme and parameter uniforms are uploaded only when they change.
- Big passes that hardly change are drawn every few frames (`every`), at full rate only after
  an event (`active_after`), and only where they are (`scissor`); big HDR buffers can be
  `r11g11b10f`; mip chains stop at the levels used (`mipmap = N`).
- A wallpaper that says what of its picture changes (`damage`) is drawn only there: the swap
  chain's buffer keeps the rest (its buffer age), and the compositor is told what changed.
- Frame rate on demand: `fps_active` draws faster only for a moment after something moves
  (a switch, the pointer, a click, a beat), and `every_fps` keeps slow passes at their pace in
  seconds however fast the frames come.
- Run `kinetic wall bench` for the per-frame GPU cost of every wallpaper on your machine, and
  `kinetic-wall bench <id> --fps 30` for the share of the GPU it takes as it runs.

## Writing a wallpaper

```bash
kinetic wall new mine       # scaffolds ~/.config/kinetic/wallpapers/mine
kinetic wall set mine       # saving main.frag now hot-reloads it
kinetic wall validate mine
kinetic-wall thumbnail mine /tmp/m.png 1920x1200 9 --since-switch 0.5   # half a second after a workspace switch
```

Shader instruction counts, to see what to trim: `KINETIC_GL_DEBUG=1` prints the driver's own
messages from the offscreen tools, and with Mesa's freedreno, `FD_MESA_DEBUG=shaderdb
KINETIC_GL_DEBUG=1 kinetic-wall validate mine` lists each shader's instructions, in pass order.

**Sharing one.** A wallpaper is its folder. Put it (or several, side by side or
in a `wallpapers/` folder) in a Git repository or an archive, and anyone can add
it with `kinetic wall add <link|archive|folder>`, or by dropping it on the
Kinetic app. Each wallpaper is compiled before it is added; the folder's name
becomes its id (lowercase letters, digits, `-` and `_`), and it may not reuse
the id of a bundled wallpaper (`--as <id>` picks another). Keep it free of
symlinks and under 64 MB.

`wallpaper.toml`:

```toml
name = "Mine"
fps = 30            # 0 = redraw only when an input changes
fps_active = 60     # optional: this fast while a pass is busy after its event (active_after), then back
every_fps = 30      # optional: `every` counts frames at this rate; drawn faster, passes skip more
sun = true          # optional: it follows the sun (uSun), so the engine finds out where you are
scale = 0.5         # fraction of native resolution
pointer = false
adaptive = true

[params]            # short form: each becomes `uniform float <name>`
speed = [1.0, 0.0, 4.0]     # default, min, max

[param.rule]        # long form, for richer controls in the panel
type = "bits"       # float | int | bool | choice | bits | color
bits = 9            # bits: a mask, drawn as one chip per bit
label = "Born with N neighbors"
description = "Shown under the control"
default = 8

[param.palette]
type = "choice"     # uniform float holding the option's index
options = ["warm", "cool", "custom"]
default = "warm"
group = "Colors"    # the app folds settings by group; one without a group takes the one before's

[param.custom]
type = "color"
when = "palette=custom"   # shown only then (see Conditions below)
default = "#e0af68"

[param.tint]
type = "color"      # uniform vec3
default = "#7aa2f7"

[preset.Busy]       # one click in the panel sets several parameters
speed = 3.0
palette = "cool"

[param.moves]
type = "bits"
bits = 3
options = ["glow", "camera", "sea"]   # a bits setting's chips, labeled
default = 1

[[buffer]]          # optional passes, run in order every frame (up to 16)
name = "A"
shader = "a.frag"
scale = 0.25        # fraction of the output size (or [across, up and down]: [0.5, 1] full rows, half the columns)...
# size = [512, 512] # ...or a fixed size, e.g. one texel per particle
format = "rgba16f"  # rgba8 rg8 r8 | rgba16f rg16f r16f | rgba32f rg32f r32f (32-bit: nearest only)
                    # | r11g11b10f (three floats in 32 bits, no alpha: big HDR buffers, half the traffic)
                    # | rgb10a2 (10 bits a color, 0..1: a finished picture that must not band)
wrap = "repeat"     # or clamp
filter = "linear"   # or nearest
mipmap = false      # true: textureLod() gives cheap blur and bloom; a number: that many levels at
                    # most (each level is a copy every time the buffer is drawn)
iterations = 1      # run N times per frame (a solver); a number or a parameter's name
every = 1           # update every Nth frame only (slow fields; a new or resized buffer is drawn at once)
hz = 0              # no more often than this many times a second (0: no limit)
phase = 0           # which of its `every` frames (by default passes take turns); passes that redraw
                    # the whole picture can share frames
persist = false     # true: saved to disk and restored on the next load (worlds that keep growing)
when = "palette!=custom"        # run only while this holds (else it keeps its last picture)
active_after = ["workspace"]    # run only for a while after these: workspace, theme, click, beat, pointer
active_for = 2.5                # ...for this long (seconds, or a parameter's name); with `every`, it
                                # runs every frame then and every Nth frame the rest of the time
channels = ["A"]    # a buffer may read itself: that is the previous step
# scissor = 20      # geometry passes: draw (and clear) only inside the rectangle lw_Frame[20]
                    # holds (see Per-frame values on the GPU)
# interlace = true  # with scissor: at 45 fps and more, in bands from the bottom up, one a frame: as many
                    # as keep each band drawn 60 times a second (two up to 150 fps, four at 240)
# slow = 0.4        # with scissor: the top 0.4 of it (what moves slowly on screen: the far sea) half as often
# moved = 41        # also as soon as lw_Frame[41] (where it is, in screen pixels) moved 3/4 of a pixel:
                    # with a long `every`, it draws when it moves, not on a timer
# slices = 8        # fullscreen buffers that do not read themselves: a band of it at a time, 8 in
# every = 4         # turn, 4 frames apart (scaled with every_fps), drawn in place: a costly slow
                    # field spread over frames; whole when its events come or it moved
# samples = 4       # geometry passes: multisampled edges (measure it: on an Adreno X1 four samples cost
                    # about what four draws do; omarchy smooths its edges in the shader instead)
# damage = "all"    # what of the picture changes when it runs: "all", "none", or lw_Frame[N] (see below)

# Settings of type "text": a string (≤ 127 bytes), saved like any setting, never compiled into
# shaders (the engine reads them: the omarchy wallpaper's logoText, logoImage); `file = "image"`
# has the app offer a file picker.
# A channel "@logo" (omarchy's slot 6): the logo as blocks, a 64x32 RGBA8 texture read with
# texelFetch: cells at x<32, y<32 from the bottom, filled where red is 255; boxes at x 32..,
# rows 0..2 (x0, y0, x1, y1); filled cells at x 32.., rows 4..19 (x, y); texel (63,31): columns,
# rows, boxes; (62,31): filled cells, low and high byte. Built from the settings logo (a shape by
# name, text or image; anything else is Omarchy's mark), logoText and logoImage.

[image]
shader = "main.frag"
# damage = 40       # what the picture itself changes every frame, apart from its passes: lw_Frame[40]
channels = ["A", "noise.png", "@background", "@audio"]
```

Top-level keys also include `parallax = 1` (opt in to workspace parallax:
with Kinetic motion on, the engine pans the image pass by `uParallax` screens.
Only for planes that are endless in every direction. A centered scene would
slide away, and buffers have edges. The pan reaches 4.5 screens (9 workspaces
at parallax 0.5), so anything tied to the screen, like a vignette, uses
`fragCoord - lw_Shift` instead), `common = "common.glsl"` (prepended to every shader
stage) and `preview_warmup` (seconds simulated before a thumbnail is taken).
A restored `persist` buffer resumes at its saved frame, so `iFrame < 2` seeding is
skipped; buffers that are not persistent start from zero alongside it.
A parameter with `restart = true` restarts the simulation when it changes (seeds).
`weather = ["clouds", "rain"]` names choice parameters with an option `live`: while one
of them is on `live` and the wallpaper shows, the engine reads the weather (every 20
minutes, into `~/.local/state/kinetic/wall/weather.json`) and the shader gets it in
`uWeather`. Fall back to the parameter's own value while `uWeather.w` is 0 (`omarchy`
is the worked example).
`audio = "optional"` asks for `@audio` only while a setting asks for sound (React to
sound): otherwise the channel reads black and nothing listens.
A wallpaper has at most 96 parameters, 16 buffers and 12 channels a pass; more is an
error, never quietly dropped.

**Conditions.** A parameter's or a pass's `when` is one or more tests joined by `&`:
`name=a|b` (a choice by its options' names, or a number), `name!=a`, `name` (on, or
not zero) and `!name`. The app shows a setting only while its `when` holds; the engine
skips a pass while its `when` does not.

**Specializing.** `specialize = true` (top level) compiles the wallpaper's choice, bool
and bits parameters into its shaders as constants, so the compiler drops every path the
settings rule out: a shader costs as much as its heaviest path, for every pixel, whether
it is taken or not. Each float or int parameter also gets `const bool lw_off_<name>`,
true while it is 0, to drop what it does at zero (`if (lw_off_rain) ...`). Changing one
of these rebuilds the wallpaper's programs in place (its buffers and time go on: a frame waits
for the compiler, a fraction of a second the first time, less once Mesa has cached them); a
program that does not build keeps the one before and says why in the log. Worth it for
large shaders with many modes; small ones gain nothing.

**Per-frame values on the GPU.** A buffer with `uniforms = true` (at most 64 texels,
`rgba32f`, e.g. `size = [35, 1]`) works out values that are the same for every pixel
(a camera, a transition's progress, a sun's direction) once per frame. Every pass after
it reads them as uniforms, `lw_Frame[i]` (`vec4`, texel i of the first row and on),
copied on the GPU into a uniform buffer and never read back to the CPU. Cheaper than
each pixel working them out, or reading them with `texelFetch`.

A pass drawn every Nth frame runs every frame for half a second after a setting changes,
so the change shows at once.

**Only where it is.** A geometry pass with `scissor = N` draws, and clears, only inside the
rectangle the uniforms buffer worked out in `lw_Frame[N]` (`lo.xy, hi.xy` in 0..1 of the
pass; empty: it sits out). The engine reads it back a frame or two late, never waiting on the
GPU, so give it room to move (and the whole screen, 0 0 1 1, while the thing moves fast).
Outside the rectangle the buffer keeps whatever was drawn there before: its readers look only
where the thing is now. A mark that covers a fifth of the screen then costs a fifth of a
full-screen clear and write.

**Only what changed.** A wallpaper whose `[image]` has a `damage` is drawn only where its
picture changed since the frame the swap chain's buffer still holds, and the compositor
redraws only that. The image's own `damage` is a rectangle of `lw_Frame` (`lo.xy, hi.xy`;
empty: nothing of its own; the whole screen while it animates by itself: a transition, rain
in front, a flash), and each pass that runs adds its own: by default all of the picture,
`damage = "none"` when only the passes after it show the change (the waves read by the sea),
a scissor pass its rectangle (with `interlace`, the band it drew), or a rectangle of
`lw_Frame`. A rectangle that moved also counts where it was. What changed is kept as a few
boxes (the sea along the bottom and the mark in the middle are not one box around both), and
passes that make all of it change can share their frames (`phase`). The engine draws everything
while the screen moves as a whole (a slide, a crossfade, a theme fading, a setting just
changed), and where the bar's glass is, every frame. Declare too little and the picture keeps
stale pixels: `tests/context_test.c` holds `omarchy` drawn this way to the picture drawn
whole, through a workspace switch.

**Stages.** `common.glsl` is prepended to every stage, with `LW_FRAGMENT` or `LW_VERTEX`
defined, and `LW_GEOMETRY` for both stages of a geometry pass: code only one stage can
compile (`discard`, `lw_Color`) goes in an `#ifdef`.

**Listening.** `lw_hears` is true while the wallpaper listens to sound (its React to sound,
or the engine's Sound setting). A specializing wallpaper gets it as a constant and is rebuilt
when it changes, so `if (lw_hears && ...)` costs nothing while nothing is heard.

**Half the pixels a frame.** A buffer with `checker = true` draws half its pixels each
frame (2 × 2 cells in a checkerboard, alternating) and keeps the rest from the frame
before; read it with `lw_checker(iChannelN, ivec2(fragCoord))`, which fills a stale cell
from its fresh neighbors. Not with `every`, `when` or `active_after`. It halves the
shading on immediate-mode GPUs; on tiled ones (phones, Snapdragon laptops) reloading the
kept picture can cost more than it saves: measure with `kinetic-wall bench`.

A simulation that can fill the screen declares how to measure it, and gets the
**When the screen fills** setting for free:

```toml
[fill]
buffer = "rd"        # the buffer to watch (sampled on the GPU, read back without stalling)
channel = 1          # which channel holds the "stuff"
above = 0.2          # a texel counts as filled above this
valid = -1           # optional: only texels with this channel non-zero count
full = 0.6           # full above this coverage...
settle = 15          # ...or when it has not spread for this many seconds...
settle_min = 0.08    # ...while covering at least this much
empty = 0.001        # optional: restart when it dies out
grace = 5            # seconds after a (re)start before anything happens
reverse = true       # the shaders handle uReverse, so "reverse" is offered
ramp = 8             # seconds for uReverse to build from 0 to 1
low = 0.4            # run back to this fraction of the coverage it reversed at
default = "reverse"
```

When reversing, `uReverse` rises from 0 to 1 and the shader runs the simulation back
(Life stops births and erodes, Gray-Scott raises its kill rate). A restart reseeds every
buffer on frame 0 and increments `uEpoch`, which seeds should mix in so each start differs.
The daemon also starts `uEpoch` at a random value on every load (reloading the same
wallpaper keeps it), so a wallpaper that seeds from it looks different each time.

### Geometry passes: particles, lines, meshes

A buffer can draw geometry instead of a fullscreen pass:

```toml
[[buffer]]
name = "dots"
draw = "points"     # points | lines | line_strip | triangles | triangle_strip
source = "state"    # one vertex per texel of this buffer (particle state)...
count = "particles" # ...capped by this (a number or a parameter), or alone for procedural geometry
vertex = "dots.vert"
shader = "dots.frag"
blend = "add"       # add | alpha (premultiplied) | multiply | max | min | none
fade = 0.9          # keep the image and fade it each frame (trails); 0 clears
depth = false       # a depth buffer, for 3D meshes
```

The vertex file defines
`void mainVertex(int id, vec4 state, inout vec4 pos, inout float size, inout vec4 color)`:
`state` is the vertex's texel from `source`, `pos.xy` is in uv space (0..1) with depth
in `z` and a homogeneous `w` (`lw_perspective(p, focal, aspect)` builds one from a
camera-space point), `size` is the point size in pixels (0 hides the vertex), and
anything written to the global `lw_data` reaches the fragment stage. The fragment
shader is an ordinary `mainImage` that can read `lw_Color`, `lw_State`, `lw_Data` and
`gl_PointCoord`. Such a pass draws onto its own persistent target, so other passes
read it but it cannot read itself. `swarm`, `galaxy`, `fireworks` (no state at all)
and `terrain` (triangles with depth) are worked examples.

Shaders use the Shadertoy entry point, `void mainImage(out vec4 fragColor, in vec2 fragCoord)`,
with `iResolution`, `iTime`, `iTimeDelta` (time since this pass last ran), `iFrame`,
`iMouse`, `iDate`, `iChannel0..11` and `iChannelResolution`, so most Shadertoy shaders
paste in unchanged. `iPass` is the iteration index and `iCount` the vertex count. On top of that:

| Uniform | Meaning |
|---------|---------|
| `vec3 uBackground, uForeground, uAccent` | theme colors |
| `vec3 uPalette[16]` | ANSI order: 0 darkest background, 1 red, 2 green, 3 yellow, 4 blue, 5 magenta, 6 cyan, 7 foreground, 8 muted, 9–14 bright, 15 bright foreground |
| `float uDark` | 1 on dark themes, 0 on light |
| `vec4 uWorkspace` | smoothed index, seconds since switch, index, window count. Indexes count 1-10 on every monitor (Omarchy's blocks), and the smoothed one eases on Hyprland's curve. For reactions to a switch (`z - x` is the distance still to go), not for moving the picture: that is `uParallax` |
| `float uFocus` | seconds since the active window changed |
| `vec4 uBattery` | level 0..1, charging, on battery, battery present |
| `vec4 uAudio` | bass, mid, treble, overall level |
| `float uDayTime` | local time in hours |
| `vec4 uWeather` | live weather: cloud cover, rain, thunder (0..1), and 1 while the reading counts (0 before the first, or once three hours old). Only while a `weather` parameter is on `live` (see below) |
| `vec4 uPointer` | smoothed x, y (0..1), presence, seconds since click |
| `vec4 uWeather2` | sunrise and sunset there (hours, local time there; 6 and 18 before a reading), wind (0..1, 60 km/h and up is 1), temperature (°C). Like `uWeather`, only while a `weather` parameter is on `live` |
| `float uThemeAge` | seconds since the theme last changed (1e6 before the first change) |
| `vec4 uPlace` | where and when, for a wallpaper that works the sky out itself (the Omarchy wallpaper's sun, moon and stars): latitude and longitude (degrees, east positive; the place of The sun above), whole days from 2000-01-01 to today's local date, and the UTC offset in hours. With `uDayTime`, days since J2000.0 = z + (uDayTime - w) / 24 - 0.5: keep the whole days apart from the fraction in a float. `KINETIC_PLACE=lat,lon[,offset]` and `KINETIC_DATE=YYYY-MM-DD[THH:MM]` (the clock stands still at a given time) fix them, and iDate and uDayTime, for offscreen renders |
| `vec4 uSun` | the sun where you are today: sunrise and sunset (local clock hours; sunset can pass 24), and the sine of its height at noon and at midnight. Its height at hour h: `asin((n + w) / 2 + (n - w) / 2 * cos((h - mid) * pi / 12))`, n and w the two sines, mid halfway between sunrise and sunset. Every wallpaper, always (no network: see The sun above) |
| `vec2 iScreen` | the size of the picture the wallpaper makes (its last pass), in pixels, in every pass: a small buffer's own `iResolution` is not the screen's |
| `vec4 uSound` | loudness, seconds since the last onset, its strength, onset count (0 / 1e4 when sound reactions are off) |
| `float uReverse` | 0..1 while the fill monitor asks the simulation to run back |
| `float uEpoch` | random on each load, +1 on every restart: mix it into seeds |
| `vec2 uParallax` | how far the view has panned with workspace switches, in screens (eased on Hyprland's curve, through pass-through trips; x for sideways slides, y for vertical, 0 with motion off or parallax 0). Wallpapers with `parallax = 1` are already shifted by it. The one source of workspace motion: a wallpaper never moves by `uWorkspace.x` itself (`tests/run.sh` checks) |

Layers: `lw_pan(depth)` is the pan for a layer at `depth` (0 still, 1 moving with the
view), in screen heights, to add to a position like `vec2(uv.x * aspect, uv.y)`. Far
stars at 0.05, near hills at 0.8: that is the depth. Use `.x` alone for a
landscape, so a vertical slide does not lift the horizon off the screen.

Helpers: `lw_hash`, `lw_hash2`, `lw_rand(id, salt)` (exact integer hash, for particles),
`lw_uhash`, `lw_noise`, `lw_fbm`, `lw_palette(t)` (gradient through theme colors),
`lw_dither`, `lw_luma`, `lw_blend(base, color, amount)` (glow on dark themes, ink on
light), `lw_cover(uv, texSize, res)`, `lw_perspective` and `lw_trail_gain(fade)` (multiply what a
`fade` pass draws by it, with the same fade, so its trails hold the same brightness at
any frame rate: the engine drops to `fps_occupied` on workspaces with windows).

