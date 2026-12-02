#!/bin/bash
# kinetic:summary=Rendered glass: the wallpaper bent behind the bar and windows
# The glass lives in two places: the bar's options (shell.json: glass, refraction,
# frost ...) and the wallpaper engine's (wall.toml: window_glass, window_refract ...).
# This switches both together and sets one look on both. The glass behind windows
# is drawn inside Hyprland by Kinetic's plugin (plugin/), which the engine sends
# those options to; `kinetic glass plugin` builds and loads it.
set -euo pipefail
source "$KINETIC_HOME/lib/kinetic.sh"
need jq

usage() {
  cat <<USAGE
Usage: kinetic glass <command> [args]

  enable                  Glass under the bar and behind windows (terminals, unless you choose others)
  disable                 None: the bar uses Hyprland's blur, windows have none
  active                  true or false
  windows <off|see-through|floating|all>
                          Which windows get glass (see-through: the apps below, and any
                          window that is see-through already)
  apps <word ...|none>    The see-through mode's apps: classes (a trailing * matches a
                          prefix) or Hyprland tags (default: terminal)
  opacity <0-1>           How solid the windows with glass are. Terminals keep that much of
                          their own background color (0: only the glass and its tint
                          behind the text); other windows fade as a whole, to 0.3 at most.
                          1 leaves windows as Omarchy has them
  tint <color>            What the tint mixes toward, behind windows and under the bar:
                          none (clear glass), background (the theme's), accent, or
                          any color as #rrggbb (black and white work too)
  set <option> <value>    One look for the bar and the windows:
                          refraction frost dispersion curvature saturation brightness specular lightAngle
  plugin [status]         Kinetic's Hyprland plugin, which draws the window glass and the light
  plugin build            Build it for the installed Hyprland and load it (also after a Hyprland update)
  plugin sync [--notify]  Build it again only if Hyprland was updated since it was built (after any update)
  plugin remove           Unload it and stop loading it at login
USAGE
}

# the bar's option -> the engine's window option
declare -A WIN=([refraction]=window_refract [frost]=window_frost [dispersion]=window_dispersion
                [curvature]=window_curve [saturation]=window_saturation [brightness]=window_brightness
                [specular]=window_specular [lightAngle]=window_light)

bar_glass_on() { pill_on && [[ $(bar_option glass) =~ ^(auto|wallpaper|)$ ]]; }

# ---------- the Hyprland plugin ----------
PLUGIN_SO="${KINETIC_LIB:-$HOME/.local/lib/kinetic}/kinetic-glass.so"
PLUGIN_TOGGLE=kinetic-plugin # Omarchy's Hyprland toggles: loaded at every login, and on reload

running_commit() { hyprctl version -j 2>/dev/null | jq -r '.commit // empty'; }
plugin_loaded() { hyprctl plugin list 2>/dev/null | grep -q '^Plugin kinetic-glass '; }

plugin_status() {
  local built="" running
  [[ -f $PLUGIN_SO.hyprland ]] && built=$(<"$PLUGIN_SO.hyprland")
  running=$(running_commit)
  if [[ ! -f $PLUGIN_SO ]]; then echo "not built (kinetic glass plugin build)"
  elif plugin_loaded; then echo "loaded: $(hyprctl kinetic-glass status 2>/dev/null)"
  elif [[ -n $running && $built != "$running" ]]; then echo "built for another Hyprland ($built, running $running): kinetic glass plugin build"
  else echo "built, not loaded (kinetic glass plugin build loads it)"
  fi
}

plugin_build() {
  local out
  out=$("${KINETIC_MODULE_DIR:-$KINETIC_HOME/modules/glass}/plugin/build.sh" "$PLUGIN_SO" 2>&1) || { echo "$out" >&2; die "the plugin did not build: window glass and the light stay off"; }
  # the toggle loads it at every login (and Hyprland loads it now, on the reload)
  hypr_toggle_write "$PLUGIN_TOGGLE" "-- Kinetic's Hyprland plugin: glass behind windows and the selection light.
-- Written by kinetic glass plugin build; do not edit.
hl.plugin.load(\"$PLUGIN_SO\")" || true
  [[ -n ${HYPRLAND_INSTANCE_SIGNATURE:-} ]] || return 0
  # a Hyprland updated but not restarted keeps the old one until the next login
  if [[ $(running_commit) != "$(<"$PLUGIN_SO.hyprland")" ]]; then
    echo "built for the Hyprland just installed: it loads at the next login"
    return 0
  fi
  if plugin_loaded; then hyprctl plugin unload "$PLUGIN_SO" >/dev/null 2>&1 || true; fi
  out=$(hyprctl plugin load "$PLUGIN_SO" 2>&1)
  [[ $out == ok* ]] || die "Hyprland would not load the plugin: $out"
  echo "loaded"
}

# The Hyprland commit of the installed headers: what a build now would be for.
headers_commit() {
  local inc
  inc=$(pkg-config --variable=includedir hyprland 2>/dev/null || true)
  sed -n 's/.*GIT_COMMIT_HASH *"\(.*\)".*/\1/p' "${inc:-/usr/include}/hyprland/src/version.h" 2>/dev/null || true
}

# What the plugin is built from now: its source and build script.
source_hash() {
  local d="${KINETIC_MODULE_DIR:-$KINETIC_HOME/modules/glass}/plugin"
  cat "$d/kinetic-glass.cpp" "$d/build.sh" | sha256sum | cut -d' ' -f1
}

# After an update, however it came (Omarchy's post-update hook, or the app at the shell's
# start for pacman and AUR helpers, or Kinetic's own update): rebuild only a plugin you
# have, and only when the installed Hyprland is not the one it was built for (Hyprland
# refuses a plugin built for another version, so without this window glass and the light
# are gone after the next login), or when Kinetic brought a new plugin.
plugin_sync() {
  [[ -f $PLUGIN_SO ]] || return 0
  # One at a time (the app's check and Omarchy's post-update hook can meet), the lock
  # held by a subshell so it goes with it; the second finds the plugin current.
  local lock="${XDG_RUNTIME_DIR:-$KINETIC_STATE}/kinetic"
  mkdir -p "$lock"
  (
    flock 9
    want=$(headers_commit)
    [[ -n $want ]] || exit 0 # no headers to build with: the plugin there stays (a build would only fail)
    if [[ $want == "$(cat "$PLUGIN_SO.hyprland" 2>/dev/null)" ]] \
       && [[ $(source_hash) == "$(cat "$PLUGIN_SO.source" 2>/dev/null)" ]]; then
      exit 0
    fi
    if ! out=$(plugin_build 2>&1); then
      if [[ " $* " == *" --notify "* ]]; then
        notify-send -u critical -a Kinetic "Kinetic glass" "Could not rebuild Kinetic's Hyprland plugin for this Hyprland: window glass and the light are off. Details: kinetic glass plugin build" 2>/dev/null || true
      fi
      echo "$out" >&2
      exit 1
    fi
    echo "$out"
  ) 9>"$lock/glass-plugin.lock"
}

cmd="${1:-help}"
shift || true
case "$cmd" in
  active)
    w=$(engine_option window_glass)
    if bar_glass_on || [[ -n $w && $w != off ]]; then echo true; else echo false; fi
    ;;
  enable)
    if pill_on && ! bar_glass_on; then "$KINETIC_HOME/kinetic" bar set glass auto; fi
    [[ $(engine_option window_glass) == off ]] && engine_set window_glass see-through
    engine_set glass_still 1
    ;;
  disable)
    if bar_glass_on; then "$KINETIC_HOME/kinetic" bar set glass blur; fi
    if engine_running; then engine_set window_glass off; engine_set glass_still 0; fi
    ;;
  windows)
    [[ ${1:-} =~ ^(off|see-through|floating|all)$ ]] || die "windows takes off, see-through, floating or all"
    engine_set window_glass "$1"
    ;;
  apps)
    (( $# )) || die "apps takes classes or tags (or none)"
    engine_set window_glass_apps "$*"
    ;;
  opacity)
    [[ ${1:-} =~ ^(0?\.[0-9]+|[01](\.0*)?)$ ]] || die "opacity takes a number from 0 to 1"
    engine_set window_opacity "$1"
    ;;
  tint)
    c="${1:-}"
    case "$c" in black) c="#000000" ;; white) c="#ffffff" ;; esac
    [[ $c =~ ^(none|background|accent|#?[0-9A-Fa-f]{6})$ ]] || die "tint takes none, background, accent, or a color as #rrggbb"
    engine_set glass_tint_color "$c"
    ;;
  set)
    k="${1:?option}" v="${2:?value}"
    [[ -n ${WIN[$k]:-} ]] || die "no glass option named '$k' (${!WIN[*]})"
    engine_set "${WIN[$k]}" "$v"
    "$KINETIC_HOME/kinetic" bar set "$k" "$v"
    ;;
  plugin)
    case "${1:-status}" in
      status) plugin_status ;;
      build|rebuild) plugin_build ;;
      sync) shift; plugin_sync "$@" ;;
      remove)
        hypr_toggle_remove "$PLUGIN_TOGGLE" || true
        if [[ -n ${HYPRLAND_INSTANCE_SIGNATURE:-} ]] && plugin_loaded; then hyprctl plugin unload "$PLUGIN_SO" >/dev/null 2>&1 || true; fi
        echo "removed: window glass and the light are off until it is built again"
        ;;
      *) die "plugin takes status, build or remove" ;;
    esac
    ;;
  help|-h|--help) usage ;;
  *) usage >&2; exit 2 ;;
esac
