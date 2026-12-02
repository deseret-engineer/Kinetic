#!/bin/bash
# Remove Kinetic: everything `kinetic setup` put outside the plugin's folder, then the
# plugin itself. Your settings, wallpapers and added modules stay unless you pass --purge.
# The bar goes back to Omarchy's own.
#
#   kinetic uninstall [--purge] [--yes]    (or ./uninstall.sh in the plugin's folder)
#   uninstall.sh --if-removed              the cleanup after `omarchy plugin remove`: only if
#                                          the plugin's folder is gone, without asking
#
# Setup keeps a copy in ~/.local/share/kinetic/uninstall (with menu.py beside it), so this
# works once the plugin's folder is gone; it reads nothing from that folder.
set -euo pipefail

PURGE=0 YES=0 IF_REMOVED=0
for a in "$@"; do
  case "$a" in
    --purge) PURGE=1 ;;
    --yes|-y) YES=1 ;;
    --if-removed) IF_REMOVED=1 YES=1 ;;
    -h|--help) sed -n '2,11p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "uninstall: unknown option: $a" >&2; exit 2 ;;
  esac
done

ID=deseret-engineer.kinetic
DATA="${XDG_DATA_HOME:-$HOME/.local/share}/kinetic"
CONFIG="${XDG_CONFIG_HOME:-$HOME/.config}/kinetic"
STATE="${XDG_STATE_HOME:-$HOME/.local/state}/kinetic"
CACHE="${XDG_CACHE_HOME:-$HOME/.cache}/kinetic"
TOGGLES="${XDG_STATE_HOME:-$HOME/.local/state}/omarchy/toggles/hypr"
BIN="$HOME/.local/bin"
PLUGINS="$HOME/.config/omarchy/plugins"
SHELL_JSON="$HOME/.config/omarchy/shell.json"
MENU="$HOME/.config/omarchy/extensions/omarchy-menu.jsonc"
HOOKS="$HOME/.config/omarchy/hooks"

home=$(jq -r '.home // empty' "$DATA/install.json" 2>/dev/null || true)
if (( IF_REMOVED )); then
  # only after the plugin is gone, and only once: install.json goes last
  [[ -n $home && ! -f $home/manifest.json ]] || exit 0
fi
[[ -n $home ]] || home="$PLUGINS/$ID"

# This script may live in the folder it removes: go on from a copy (and menu.py with it).
here=$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")" && pwd)
if [[ -z ${KINETIC_UNINSTALL_COPY:-} ]]; then
  tmp=$(mktemp -d "${TMPDIR:-/tmp}/kinetic-uninstall.XXXXXX")
  cp "${BASH_SOURCE[0]}" "$tmp/uninstall.sh"
  for m in "$here/menu.py" "$here/../integration/menu.py"; do [[ -f $m ]] && { cp "$m" "$tmp/menu.py"; break; }; done
  KINETIC_UNINSTALL_COPY=$tmp exec bash "$tmp/uninstall.sh" "$@"
fi
trap 'rm -rf "$KINETIC_UNINSTALL_COPY"' EXIT
here=$KINETIC_UNINSTALL_COPY

if (( ! YES )); then
  if [[ -t 0 ]]; then
    read -r -p "Remove Kinetic$( ((PURGE)) && echo ", with your settings, wallpapers and added modules")? [y/N] " a
    [[ $a =~ ^[Yy]([Ee][Ss])?$ ]] || { echo "left as it is"; exit 1; }
  else
    echo "uninstall: no terminal to ask: add --yes" >&2
    exit 1
  fi
fi

# One at a time: the app's cleanup and the engine's can meet
mkdir -p "$STATE"
exec 9>"$STATE/uninstall.lock"
flock 9

# not -q: quiet mode answers yes even when the shell is not running
shell_running() { command -v omarchy-shell >/dev/null && omarchy-shell shell ping >/dev/null 2>&1; }

# ---------- the engine ----------
systemctl --user disable --now kinetic-wall.service >/dev/null 2>&1 || true
rm -f "$HOME/.config/systemd/user/kinetic-wall.service"
systemctl --user daemon-reload >/dev/null 2>&1 || true
"$BIN/kinetic-wall" quit >/dev/null 2>&1 || true

# ---------- the bar, and the plugins' entries in shell.json ----------
# The bar goes back through the shell itself when it runs (kinetic.bar is a clone of
# omarchy.bar: switching it off selects Omarchy's), and shell.json is only written whole.
shell_running && omarchy-shell -q shell setPluginEnabled kinetic.bar false >/dev/null 2>&1 || true
if [[ -f $SHELL_JSON ]] && command -v omarchy-shell-config >/dev/null; then
  whole() { [[ -s $SHELL_JSON ]] && jq -e 'type == "object"' "$SHELL_JSON" >/dev/null 2>&1; }
  for _ in 1 2 3 4 5 6 7 8 9 10; do whole && break; sleep 0.3; done
  if whole; then
    (
      # shellcheck disable=SC1091
      source omarchy-shell-config
      commit "$NORMALIZE
        | if .bar.id == \"kinetic.bar\" then del(.bar.id) else . end
        | if .bar.background == \"pill\" then .bar.background = \"glassy\" else . end
        | .bar.layout |= with_entries(.value |= (if type == \"array\"
            then map(select((if type == \"object\" then .id else . end) as \$i | \$i != \$id and \$i != \"kinetic\"))
            else . end))
        | .plugins = [.plugins[] | select((if type == \"object\" then .id else . end) as \$i
                                          | \$i != \$id and \$i != \"kinetic.app\")]" --arg id "$ID"
      omarchy-bar sync-glass >/dev/null 2>&1 || true
    ) || echo "uninstall: shell.json was left as it is" >&2
  else
    echo "uninstall: $SHELL_JSON is not whole right now: left as it is (the bar may still name kinetic.bar)" >&2
  fi
fi

# ---------- Hyprland: animations, the app's window, the bar's blur, window glass, the plugin ----------
rm -f "$TOGGLES/kinetic-motion.lua" "$TOGGLES/kinetic-app.lua" "$TOGGLES/zz-kinetic-bar.lua" \
      "$TOGGLES/zz-kinetic-windows.lua" "$TOGGLES/kinetic-plugin.lua"
if [[ -n ${HYPRLAND_INSTANCE_SIGNATURE:-} ]]; then
  if command -v omarchy-restart-hyprctl >/dev/null; then omarchy-restart-hyprctl >/dev/null 2>&1 || true
  else hyprctl reload >/dev/null 2>&1 || true; fi
  hyprctl plugin unload "$HOME/.local/lib/kinetic/kinetic-glass.so" >/dev/null 2>&1 || true
fi
rm -rf "$HOME/.local/lib/kinetic"

# ---------- the terminals' see-through backgrounds, in the current theme's files ----------
changed=0
for f in alacritty.toml kitty.conf ghostty.conf foot.ini; do
  f="${XDG_STATE_HOME:-$HOME/.local/state}/omarchy/current/theme/$f"
  if [[ -f $f ]] && grep -q '^# kinetic-glass begin$' "$f"; then
    sed --follow-symlinks -i '/^# kinetic-glass begin$/,/^# kinetic-glass end$/d' "$f"
    changed=1
  fi
done
(( changed )) && command -v omarchy-restart-terminal >/dev/null && { omarchy-restart-terminal >/dev/null 2>&1 || true; }

# ---------- the launcher, the menu, Omarchy's hooks, the commands ----------
rm -f "$HOME/.local/share/applications/kinetic.desktop"
[[ -f $MENU && -f $here/menu.py ]] && { python3 -B "$here/menu.py" remove "$MENU" || true; }
rm -f "$HOOKS/post-update.d/kinetic-bar" "$HOOKS/theme-set.d/kinetic-glass"
rm -f "$BIN/kinetic" "$BIN/kinetic-wall" "$BIN/kinetic-wall-pick" "$BIN/kinetic-bar-blur" "$BIN/kinetic-window-blur" \
      "$BIN/kinetic-wall-weather"

# ---------- the shell plugins: kinetic.bar, Kinetic 0.1's, then this one ----------
ours() { [[ -f $PLUGINS/$1/manifest.json ]] && [[ $(jq -r '.id // ""' "$PLUGINS/$1/manifest.json" 2>/dev/null) == "$1" ]]; }
for p in kinetic.bar kinetic kinetic.app; do ours "$p" && rm -rf "${PLUGINS:?}/$p"; done
rm -rf "$PLUGINS"/.kinetic.bar.* "$PLUGINS/kinetic.bar.old"   # what a bar build cut short leaves
if [[ -e $home || -L $home ]]; then
  if [[ -L $home ]]; then
    rm -f "$home"                                  # a working copy, linked in: only the link goes
  elif shell_running && command -v omarchy-plugin-remove >/dev/null && [[ $home == "$PLUGINS/$ID" ]]; then
    omarchy-plugin-remove "$ID" --yes >/dev/null   # Omarchy's own way: unloads it first
  elif [[ -d $home/.git ]]; then
    rm -rf "$home"
  else
    mv "$home" "$PLUGINS/.$ID.bak.$(date -u +%Y%m%d%H%M%S)"   # a copy: set aside, as Omarchy does
  fi
fi

# ---------- what setup kept ----------
rm -rf "${DATA:?}/wallpapers" "${DATA:?}/lib" "${DATA:?}/modules" "${DATA:?}/shell" "${DATA:?}/integration" \
       "${DATA:?}/kinetic" "${DATA:?}/THIRD-PARTY.md" "${DATA:?}/uninstall"
rm -f "$DATA/install.json"
rmdir "$DATA" 2>/dev/null || true
rm -rf "$CACHE"
rm -f "$STATE/setup.json" "$STATE/setup.log" "$STATE/setup.lock" "$STATE/setup-asked"
if (( PURGE )); then
  rm -rf "$CONFIG" "$STATE" "${XDG_DATA_HOME:-$HOME/.local/share}/kinetic-modules"
fi
shell_running && { omarchy-shell -q shell rescanPlugins >/dev/null 2>&1 || true; }

if (( IF_REMOVED )); then
  command -v notify-send >/dev/null && notify-send -a Kinetic "Kinetic is removed" \
    "Its wallpaper engine, bar, glass and hooks went with the plugin. Your settings stay in ~/.config/kinetic." 2>/dev/null || true
fi
echo "Kinetic is removed.$( ((PURGE)) || echo " Settings kept in ~/.config/kinetic and ~/.local/state/kinetic, modules you added in ~/.local/share/kinetic-modules (--purge removes them).")"
exit 0
