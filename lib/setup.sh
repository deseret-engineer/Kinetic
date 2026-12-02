#!/bin/bash
# kinetic setup: everything Kinetic runs outside its plugin folder, set up from that folder.
#
# Kinetic is an Omarchy plugin (manifest.json at the top of this folder). The shell loads
# its panel and app from the plugin's folder, and `kinetic` runs from it too; setup does
# the rest, as your user, without root:
#   - builds the wallpaper engine (C, with make and gcc) in ~/.cache/kinetic/build and
#     installs it with the bundled wallpapers under ~/.local (bin/kinetic-wall,
#     share/kinetic/wallpapers), with a user service, kinetic-wall.service
#   - builds the Hyprland plugin that draws window glass and the selection light
#     (~/.local/lib/kinetic), and loads it
#   - builds kinetic.bar, the pill bar, from Omarchy's bar (a plugin of its own)
#   - puts `kinetic` and its helpers in ~/.local/bin, the app in the launcher and under
#     Omarchy menu > Appearance, and Omarchy hooks that follow updates and theme changes
#   - keeps an uninstaller in ~/.local/share/kinetic/uninstall, which cleans all of it up
#     when the plugin is removed (omarchy plugin remove), and stops the engine from
#     starting without the plugin
#   - moves an earlier Kinetic (0.1, installed by its install.sh) over
# Nothing is built inside the plugin's folder: the shell reloads a plugin on every change
# there. Setup is safe to run again; it records what it set up in install.json.
#
#   kinetic setup [--yes] [--no-service] [--notify]   set up, or bring up to date
#   kinetic setup status [--json]                     ready, needed, outdated, running or failed
#   kinetic setup auto                                the app, as the shell starts (see below)
#   kinetic setup sync [--notify]                     follow an Omarchy or Hyprland update
set -euo pipefail
KINETIC_HOME=$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")/.." && pwd)
export KINETIC_HOME PYTHONDONTWRITEBYTECODE=1
# shellcheck source=lib/kinetic.sh
source "$KINETIC_HOME/lib/kinetic.sh"
KINETIC_MODULE=setup

S() { python3 "$KINETIC_HOME/lib/setup.py" "$@"; }
CACHE="${XDG_CACHE_HOME:-$HOME/.cache}/kinetic"
UNIT_DIR="$HOME/.config/systemd/user"
MENU="$HOME/.config/omarchy/extensions/omarchy-menu.jsonc"
HOOKS="$HOME/.config/omarchy/hooks"
LOG="$KINETIC_STATE/setup.log"

# A long job that must outlive the shell (which starts it, and which it may reload):
# its own user unit, one at a time.
background() {
  local unit=$1
  shift
  systemctl --user is-active --quiet "$unit" 2>/dev/null && return 0
  systemd-run --user --quiet --collect --unit="$unit" "$@" >/dev/null 2>&1 || setsid -f "$@" >/dev/null 2>&1 </dev/null
}

usage() { sed -n '/^#   kinetic setup/p' "$0" | sed 's/^#   //'; }

# ---------- what the app asks as the shell starts ----------
# ready: follow updates of Omarchy and Hyprland (the pill bar, the Hyprland plugin).
# outdated: the plugin's files changed (an update): set up again, in the background.
# needed: never set up. Exit 3 the first time for these files, so the app opens on its
# Setup page once; setup itself waits for a yes.
auto() {
  local st state
  st=$(S status --json)
  state=$(jq -r .state <<<"$st")
  case "$state" in
    ready) background kinetic-sync "$KINETIC_HOME/kinetic" setup sync --notify ;;
    outdated) background kinetic-setup "$KINETIC_HOME/kinetic" setup --yes --notify ;;
    needed)
      local mark="$KINETIC_STATE/setup-asked" want
      want=$(S fingerprint)
      [[ $(cat "$mark" 2>/dev/null) == "$want" ]] && return 0
      mkdir -p "$KINETIC_STATE"
      echo "$want" > "$mark"
      return 3
      ;;
  esac
  return 0
}

# After an update of Omarchy or Hyprland, however it came: rebuild only what changed.
sync_updates() {
  "$KINETIC_HOME/kinetic" bar sync "$@" || true
  "$KINETIC_HOME/kinetic" glass plugin sync "$@" || true
}

case "${1:-}" in
  status) shift; exec python3 "$KINETIC_HOME/lib/setup.py" status "$@" ;;
  auto) auto; exit $? ;;
  sync) shift; sync_updates "$@"; exit 0 ;;
  help|-h|--help) usage; exit 0 ;;
esac

START_SERVICE=1 NOTIFY=0
for a in "$@"; do
  case "$a" in
    --no-service) START_SERVICE=0 ;;
    --notify) NOTIFY=1 ;;
    --yes|-y) KINETIC_YES=1 ;;
    *) usage >&2; exit 2 ;;
  esac
done

# Set up from the plugin the shell loads, and only from it: the commands and the service
# point here, and a second copy would be another version than the panel and the app.
if [[ $(realpath "$KINETIC_PLUGINS/$KINETIC_PLUGIN_ID" 2>/dev/null) != "$(realpath "$KINETIC_HOME")" ]]; then
  die "$KINETIC_HOME is not the installed plugin ($KINETIC_PLUGINS/$KINETIC_PLUGIN_ID): install it with ./install.sh (or ./install.sh --link), or omarchy plugin add"
fi

mkdir -p "$KINETIC_STATE"
# one setup at a time: the app's button, an update and install.sh can meet
exec 9>"$KINETIC_STATE/setup.lock"
flock -n 9 || die "a setup is already running (its log: $LOG)"

before=$(S status --json)
first=$([[ $(jq -r .installed <<<"$before") == true ]] && echo 0 || echo 1)
if (( first )); then
  confirm "Set up Kinetic? It builds the wallpaper engine and a Hyprland plugin from source (a minute or two), installs a user service and adds Kinetic to the launcher, the Omarchy menu and Omarchy's hooks. Nothing needs root." \
    || die "not set up"
fi

S begin
# everything from here on is in the log too, which the app shows when something fails: as
# plain text, so without the terminal's bold
exec > >(tee >(sed -u 's/\x1b\[[0-9;]*m//g' >"$LOG")) 2>&1
current_step="" finished=0
step() {
  current_step=$1
  printf '\033[1m==>\033[0m %s\n' "$1"
  S step "$1" || true
}
# Any way out but the end is a setup that stopped: say where, for the app and the log.
on_exit() {
  local rc=$?
  (( finished )) && return
  exec 9>&- # the lock first: the app reads setup.json as it changes, and a lock still held reads as running
  S fail "${current_step:-setup} stopped (exit $rc)" || true
  echo "kinetic setup: stopped at: ${current_step:-setup}. The log: $LOG" >&2
  if (( NOTIFY )); then notify "Kinetic could not finish setting up" "At: ${current_step:-setup}. Its log: $LOG"; fi
}
trap on_exit EXIT

# ---------- dependencies ----------
# Omarchy ships everything Kinetic builds with, so on a stock install this finds nothing.
# If something was removed, it names the Arch packages to add back and installs nothing.
step "Checking what Kinetic builds with"
declare -A pkg_of=(
  [make]=make [jq]=jq [python3]=python [cc]=gcc [c++]=gcc [pkg-config]=pkgconf [git]=git
  [wayland-scanner]=wayland [wayland-client]=wayland [wayland-egl]=wayland [wayland-protocols]=wayland-protocols
  [egl]=libglvnd [glesv2]=libglvnd [libpng]=libpng [libjpeg]=libjpeg-turbo [libwebp]=libwebp
)
missing=()
for c in make jq python3 cc c++ pkg-config wayland-scanner; do
  command -v "$c" >/dev/null || missing+=("${pkg_of[$c]}")
done
if command -v pkg-config >/dev/null; then
  for m in wayland-client wayland-egl wayland-protocols egl glesv2 libpng libjpeg libwebp; do
    pkg-config --exists "$m" || missing+=("${pkg_of[$m]}")
  done
fi
if (( ${#missing[@]} )); then
  mapfile -t missing < <(printf '%s\n' "${missing[@]}" | sort -u)
  echo "Kinetic needs ${missing[*]} to build. Install with:  omarchy pkg add ${missing[*]}" >&2
  false
fi

# ---------- Kinetic 0.1, installed by its install.sh ----------
# It copied the suite into ~/.local/share/kinetic and ran as three shell plugins: kinetic
# (the bar widget), kinetic.app (the app) and kinetic.bar. This plugin is the first two
# now: the bar widget keeps its place on the bar under the new id.
own_plugin() { [[ -f $KINETIC_PLUGINS/$1/manifest.json ]] && [[ $(jq -r '.id // ""' "$KINETIC_PLUGINS/$1/manifest.json" 2>/dev/null) == "$1" ]] \
  && [[ $(realpath "$KINETIC_PLUGINS/$1") != "$(realpath "$KINETIC_HOME")" ]]; }
if own_plugin kinetic || own_plugin kinetic.app || [[ -d $KINETIC_DATA/lib || -d $KINETIC_DATA/shell ]]; then
  step "Moving Kinetic 0.1 over"
  if [[ -f $SHELL_JSON ]] && jq -e --arg id "$KINETIC_PLUGIN_ID" '
      [.bar.layout[]? | arrays | .[] | (if type == "object" then .id else . end)] as $ids
      | ($ids | index("kinetic")) != null
        or any(.plugins[]?; (if type == "object" then .id else . end) == "kinetic.app")' "$SHELL_JSON" >/dev/null 2>&1; then
    # the widget's entry takes the new id where it stands (unless the new one is on the bar already)
    shell_commit '
      ([.bar.layout[]? | arrays | .[] | (if type == "object" then .id else . end)] | index($id)) as $has
      | .bar.layout |= with_entries(.value |= (if type == "array"
          then map(if (if type == "object" then .id else . end) == "kinetic"
                   then (if $has != null then empty elif type == "object" then .id = $id else $id end)
                   else . end)
          else . end))
      | .plugins = [.plugins[] | select((if type == "object" then .id else . end) != "kinetic.app")]' --arg id "$KINETIC_PLUGIN_ID"
  fi
  own_plugin kinetic && rm -rf "${KINETIC_PLUGINS:?}/kinetic"
  own_plugin kinetic.app && rm -rf "${KINETIC_PLUGINS:?}/kinetic.app"
  rm -rf "${KINETIC_DATA:?}/lib" "${KINETIC_DATA:?}/modules" "${KINETIC_DATA:?}/shell" "${KINETIC_DATA:?}/integration" \
         "${KINETIC_DATA:?}/kinetic" "${KINETIC_DATA:?}/THIRD-PARTY.md" "$CACHE/source" "$KINETIC_STATE/updater"
fi

# ---------- the wallpaper engine ----------
step "Building the wallpaper engine"
make -s -C "$KINETIC_HOME/modules/wall" -j"$(nproc)" BUILD="$CACHE/build" >/dev/null
restart_engine=0
systemctl --user is-active --quiet kinetic-wall.service 2>/dev/null && restart_engine=1
# Installed only when it changed, so an update that leaves the engine alone does not blink it.
if ! cmp -s "$CACHE/build/kinetic-wall" "$KINETIC_BIN/kinetic-wall" \
   || ! diff -rq "$KINETIC_HOME/modules/wall/wallpapers" "$KINETIC_DATA/wallpapers" >/dev/null 2>&1; then
  step "Installing the wallpaper engine"
  systemctl --user stop kinetic-wall.service 2>/dev/null || true
  "$KINETIC_BIN/kinetic-wall" quit >/dev/null 2>&1 || true
  make -s -C "$KINETIC_HOME/modules/wall" install BUILD="$CACHE/build" PREFIX="$HOME/.local" >/dev/null
  "$KINETIC_BIN/kinetic-wall" thumbnails >/dev/null 2>&1 || true
else
  restart_engine=0  # running the same engine: nothing to restart
fi

# ---------- commands ----------
step "Installing the kinetic command"
mkdir -p "$KINETIC_BIN"
# Each runs its script in the plugin's folder, or says the plugin is gone.
wrapper() { # wrapper <name> <script in the plugin>
  local tmp
  tmp=$(mktemp "$KINETIC_BIN/.$1.XXXXXX")
  cat > "$tmp" <<SH
#!/bin/bash
# Written by \`kinetic setup\`: runs Kinetic's $1 from its Omarchy plugin.
script=$(printf '%q' "$KINETIC_HOME/$2")
[[ -x \$script ]] && exec "\$script" "\$@"
echo "$1: the Kinetic plugin is gone from $(printf '%q' "$KINETIC_HOME"); ~/.local/share/kinetic/uninstall/uninstall.sh removes the rest" >&2
exit 1
SH
  chmod 755 "$tmp"
  mv -f "$tmp" "$KINETIC_BIN/$1"
}
wrapper kinetic kinetic
wrapper kinetic-bar-blur modules/bar/blur
# beside kinetic-wall, which runs these: when window glass changes, and for the weather
# while a wallpaper follows it live
wrapper kinetic-window-blur modules/wall/integration/window-blur
wrapper kinetic-wall-weather modules/wall/integration/weather
install -m755 "$KINETIC_HOME/modules/wall/integration/kinetic-wall-pick" "$KINETIC_BIN/kinetic-wall-pick"

# ---------- what cleans up after the plugin ----------
# Outside the plugin's folder, so it is there once the folder is gone: the app schedules
# it when its plugin unloads (it does nothing while the folder is there), and the engine's
# service runs `present` before every start.
step "Keeping the uninstaller beside the install"
mkdir -p "$KINETIC_DATA/uninstall"
install -m755 "$KINETIC_HOME/lib/uninstall.sh" "$KINETIC_DATA/uninstall/uninstall.sh"
install -m644 "$KINETIC_HOME/integration/menu.py" "$KINETIC_DATA/uninstall/menu.py"
install -m755 "$KINETIC_HOME/integration/present" "$KINETIC_DATA/uninstall/present"

# ---------- the engine's service ----------
step "Installing the engine's user service"
mkdir -p "$UNIT_DIR"
# (with where `present` and the engine really are: XDG_DATA_HOME and KINETIC_BIN may move them)
unit=$(sed -e "s|%h/.local/share/kinetic/|$KINETIC_DATA/|" -e "s|%h/.local/bin/|$KINETIC_BIN/|" \
  "$KINETIC_HOME/modules/wall/integration/kinetic-wall.service")
if [[ $unit != "$(cat "$UNIT_DIR/kinetic-wall.service" 2>/dev/null)" ]]; then
  printf '%s\n' "$unit" >"$UNIT_DIR/kinetic-wall.service.tmp" && mv -f "$UNIT_DIR/kinetic-wall.service.tmp" "$UNIT_DIR/kinetic-wall.service"
fi
systemctl --user daemon-reload 2>/dev/null || true

# ---------- config and state ----------
step "Settings and state"
mkdir -p "$KINETIC_CONFIG/wallpapers" "$KINETIC_CONFIG/presets" "$KINETIC_STATE/wall" "$KINETIC_STATE/signals"
# Presets were called looks before 0.1.0: yours move over (one already there stays put)
if [[ -d $KINETIC_CONFIG/looks ]]; then
  for f in "$KINETIC_CONFIG/looks"/*.json; do
    [[ -f $f && ! -e $KINETIC_CONFIG/presets/${f##*/} ]] && mv "$f" "$KINETIC_CONFIG/presets/"
  done
  rmdir "$KINETIC_CONFIG/looks" 2>/dev/null || true
fi
if [[ -f $KINETIC_STATE/look && ! -e $KINETIC_STATE/preset ]]; then mv "$KINETIC_STATE/look" "$KINETIC_STATE/preset"; fi
if [[ -f $KINETIC_CONFIG/modules.json ]] && jq -e '(.hidden // []) | index("look")' "$KINETIC_CONFIG/modules.json" >/dev/null 2>&1; then
  jq '.hidden = ((.hidden - ["look"]) + ["preset"] | unique)' "$KINETIC_CONFIG/modules.json" > "$KINETIC_CONFIG/modules.json.tmp" \
    && mv "$KINETIC_CONFIG/modules.json.tmp" "$KINETIC_CONFIG/modules.json"
fi
# modules you added reach the app's components through a link (kinetic-ui): to this plugin
for l in "$KINETIC_MODULES_USER"/*/kinetic-ui; do
  [[ -L $l ]] && ln -sfn "$KINETIC_HOME/shell/kinetic" "$l"
done
[[ -f $KINETIC_CONFIG/wall.toml ]] || install -m644 "$KINETIC_HOME/modules/wall/integration/wall.toml.example" "$KINETIC_CONFIG/wall.toml"
[[ -f $KINETIC_STATE/signals/wall ]] || echo off >"$KINETIC_STATE/signals/wall"

# ---------- the launcher, the menu, Hyprland, Omarchy's hooks ----------
step "Adding Kinetic to the launcher and the Omarchy menu"
mkdir -p "$HOME/.local/share/applications"
sed "s|@KINETIC@|$KINETIC_BIN/kinetic|" "$KINETIC_HOME/integration/kinetic.desktop" > "$HOME/.local/share/applications/.kinetic.desktop.tmp"
mv -f "$HOME/.local/share/applications/.kinetic.desktop.tmp" "$HOME/.local/share/applications/kinetic.desktop"
if [[ -f $MENU ]]; then
  python3 "$KINETIC_HOME/integration/menu.py" add "$MENU" "$KINETIC_HOME/integration/menu.jsonc"
fi
# The app's window floats (checked by Hyprland before it is written)
( hypr_toggle_write kinetic-app "$(cat "$KINETIC_HOME/integration/kinetic-app.lua")" ) || true
install -Dm755 "$KINETIC_HOME/integration/post-update" "$HOOKS/post-update.d/kinetic-bar"
# Omarchy writes the theme's terminal files afresh on a theme change: the see-through
# terminal backgrounds go back in
install -Dm755 "$KINETIC_HOME/integration/theme-set" "$HOOKS/theme-set.d/kinetic-glass"

# ---------- the pill bar ----------
# A part of the pill that no longer fits this Omarchy's bar is left out; if none fits, the
# previous build stays. Either way the rest is set up, so the update that follows Omarchy can.
step "Building the pill bar from Omarchy's bar"
python3 "$KINETIC_HOME/modules/bar/build.py" --sync || true
"$KINETIC_BIN/kinetic-bar-blur" off >/dev/null 2>&1 || true   # the bar asks again if it wants blur

# ---------- the Hyprland plugin: glass behind windows and the selection light ----------
step "Building the Hyprland plugin (window glass and the light)"
if [[ -f ${KINETIC_LIB:-$HOME/.local/lib/kinetic}/kinetic-glass.so ]]; then
  "$KINETIC_HOME/kinetic" glass plugin sync || echo "    it did not build: window glass and the light keep the previous build (kinetic glass plugin build)"
else
  "$KINETIC_HOME/kinetic" glass plugin build \
    || echo "    it did not build: window glass and the light stay off until it does (kinetic glass plugin build)"
fi

# ---------- start ----------
if (( START_SERVICE )); then
  if (( first )); then
    step "Starting the wallpaper engine"
    systemctl --user enable --now kinetic-wall.service
  elif (( restart_engine )); then
    step "Restarting the wallpaper engine"
    systemctl --user start kinetic-wall.service || true
  fi
fi
# Motion stays as it was: off until you turn it on (kinetic motion preset parallax). A
# choice made before is applied again, so its Hyprland file matches this version.
if [[ -f $KINETIC_CONFIG/motion.json ]]; then
  python3 "$KINETIC_HOME/modules/motion/motion.py" apply || true
fi
omarchy-shell -q shell rescanPlugins >/dev/null 2>&1 || true

finished=1
exec 9>&- # the lock first: the app reads setup.json as it changes, and a lock still held reads as running
KINETIC_PLUGIN_DIR="$KINETIC_PLUGINS/$KINETIC_PLUGIN_ID" S done
was=$(jq -r '.installedVersion // ""' <<<"$before")
echo "Kinetic $KINETIC_VERSION is set up.$([[ -n $was && $was != "$KINETIC_VERSION" ]] && echo " (It was $was.)")"
if (( NOTIFY )) && ! (( first )) && [[ -n $was && $was != "$KINETIC_VERSION" ]]; then
  notify "Kinetic updated" "Now $KINETIC_VERSION"
fi
exit 0
