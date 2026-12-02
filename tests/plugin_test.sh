#!/bin/bash
# Kinetic as an Omarchy plugin, end to end, in a scratch home: install.sh over a Kinetic
# 0.1 install (moved over: the bar widget keeps its place under the new id), what setup
# puts where, setup's states (ready, outdated, needed) and what the app does with them,
# Omarchy's validator, and removal (the plugin's folder gone: the cleanup takes every
# part with it). systemd, the shell and Hyprland are stand-ins that only note what they
# were asked; the real engine and pill bar are built. Nothing outside the scratch home
# is read or written but this repository.
set -euo pipefail
cd "$(dirname "$0")/.."
REPO=$PWD
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fail() { echo "plugin test: $*" >&2; exit 1; }

ID=$(jq -r .id manifest.json)
export HOME=$T/home XDG_RUNTIME_DIR=$T/run KINETIC_NO_VERIFY=1 PYTHONDONTWRITEBYTECODE=1
unset XDG_CONFIG_HOME XDG_STATE_HOME XDG_DATA_HOME XDG_CACHE_HOME KINETIC_HOME KINETIC_BIN KINETIC_FACTS \
      HYPRLAND_INSTANCE_SIGNATURE WAYLAND_DISPLAY KINETIC_YES KINETIC_MODULES_USER
mkdir -p "$HOME" "$XDG_RUNTIME_DIR" "$T/bin"
PLUGINS=$HOME/.config/omarchy/plugins
DATA=$HOME/.local/share/kinetic
P=$PLUGINS/$ID
CALLS=$T/calls

# ---------- stand-ins: each notes its arguments ----------
stub() { # stub <name> [body]
  printf '#!/bin/bash\necho "%s $*" >> %q\n%s\n' "$1" "$CALLS" "${2:-exit 0}" > "$T/bin/$1"
  chmod +x "$T/bin/$1"
}
stub systemctl 'case "$*" in *is-active*|*is-enabled*) exit 3 ;; esac; exit 0'
stub systemd-run
stub omarchy-shell 'case "$*" in *listPlugins*) echo "[{\"id\": \"'"$ID"'\", \"enabled\": true}]" ;; *) echo ok ;; esac'
for s in omarchy-restart-hyprctl omarchy-restart-shell omarchy-restart-terminal notify-send omarchy-bar Hyprland; do stub "$s"; done
stub hyprctl 'case "$*" in *"plugin list"*) exit 0 ;; *) echo ok ;; esac'
# the Hyprland plugin's compiler: an empty library, quickly (its real build is checked in run.sh)
stub g++ 'while (( $# )); do [[ $1 == -o ]] && { : > "$2"; exit 0; }; shift; done'
export PATH="$T/bin:$PATH"
called() { grep -q -- "$1" "$CALLS" 2>/dev/null; }

# ---------- Omarchy's validator, on what a clone of this repository holds ----------
if command -v omarchy-plugin-validate >/dev/null; then
  mkdir "$T/export"
  git ls-files -z --cached --others --exclude-standard | while IFS= read -r -d '' f; do
    [[ -e $f ]] && { mkdir -p "$T/export/$(dirname "$f")"; cp -p "$f" "$T/export/$f"; }
  done
  omarchy-plugin-validate "$T/export" || fail "Omarchy's validator refuses the repository as a plugin"
  [[ -z $(find "$T/export" -type l) ]] || fail "the repository holds symlinks, which plugins may not"
fi
[[ -f README.md && -f LICENSE ]] || fail "the marketplace asks for a README and a LICENSE"

# ---------- Kinetic 0.1, as its install.sh left it ----------
mkdir -p "$PLUGINS/kinetic" "$PLUGINS/kinetic.app" "$DATA/lib" "$DATA/shell" "$HOME/.config/omarchy/extensions" "$HOME/.local/bin"
echo '{"schemaVersion": 1, "id": "kinetic", "name": "Kinetic", "version": "0.1.3-dev", "kinds": ["bar-widget"], "entryPoints": {"barWidget": "Panel.qml"}}' > "$PLUGINS/kinetic/manifest.json"
echo '{"schemaVersion": 1, "id": "kinetic.app", "name": "Kinetic app", "version": "0.1.3-dev", "kinds": ["service"], "entryPoints": {"service": "App.qml"}}' > "$PLUGINS/kinetic.app/manifest.json"
echo '{"version": "0.1.3-dev", "source": "https://example.invalid/Kinetic.git", "branch": "dev", "commit": null}' > "$DATA/install.json"
ln -s "$DATA/kinetic" "$HOME/.local/bin/kinetic"   # 0.1's command: a link into its copy
cat > "$HOME/.config/omarchy/shell.json" <<'JSON'
{"version": 1, "bar": {"id": "kinetic.bar", "background": "pill", "pill": {"style": "glass"},
 "layout": {"left": [{"id": "omarchy.workspaces"}], "right": [{"id": "omarchy.clock"}, {"id": "kinetic"}, {"id": "omarchy.tray"}]}},
 "plugins": [{"id": "kinetic.app"}, {"id": "someone.else"}], "dock": {"position": "bottom"}}
JSON
printf '{\n  "keep.me": {"label": "Mine"}\n}\n' > "$HOME/.config/omarchy/extensions/omarchy-menu.jsonc"

# ---------- install.sh from this working copy ----------
./install.sh > "$T/install.log" 2>&1 || { cat "$T/install.log"; fail "install.sh failed"; }
[[ -d $P/.git && ! -L $P ]] || fail "the plugin should be a git checkout of its own"
[[ $(git -C "$P" rev-parse HEAD) == "$(git rev-parse HEAD)" ]] || fail "the checkout is not at this copy's commit"
for f in $(git ls-files --modified --others --exclude-standard); do
  [[ -e $f ]] && { cmp -s "$f" "$P/$f" || fail "the copy's own change to $f did not come along"; }
done
[[ -z $(find "$P" -name __pycache__ -o -path "$P/modules/wall/build") ]] || fail "something was built or cached inside the plugin's folder"
if command -v omarchy-plugin-validate >/dev/null; then omarchy-plugin-validate "$P" || fail "the installed plugin does not validate"; fi

# what setup put outside the plugin
[[ $("$HOME/.local/bin/kinetic" version) == "kinetic $(sed -n 's/^KINETIC_VERSION=//p' lib/kinetic.sh)" ]] || fail "the kinetic command does not run the plugin"
[[ ! -L $HOME/.local/bin/kinetic ]] || fail "0.1's link is still the kinetic command"
for f in .local/bin/kinetic-wall .local/bin/kinetic-wall-pick .local/bin/kinetic-bar-blur .local/bin/kinetic-window-blur .local/bin/kinetic-wall-weather \
         .local/share/kinetic/uninstall/uninstall.sh .local/share/kinetic/uninstall/present .local/share/kinetic/uninstall/menu.py \
         .local/share/kinetic/wallpapers/aurora/wallpaper.toml .local/share/applications/kinetic.desktop \
         .config/omarchy/hooks/post-update.d/kinetic-bar .config/omarchy/hooks/theme-set.d/kinetic-glass \
         .local/state/omarchy/toggles/hypr/kinetic-app.lua .local/state/omarchy/toggles/hypr/kinetic-plugin.lua \
         .local/lib/kinetic/kinetic-glass.so.source .config/omarchy/plugins/kinetic.bar/Bar.qml .config/kinetic/wall.toml; do
  [[ -e $HOME/$f ]] || fail "setup did not put $f in place"
done
grep -qx "ExecCondition=$HOME/.local/share/kinetic/uninstall/present" "$HOME/.config/systemd/user/kinetic-wall.service" \
  || fail "the engine's service does not check for the plugin"
grep -qx "ExecStart=$HOME/.local/bin/kinetic-wall daemon" "$HOME/.config/systemd/user/kinetic-wall.service" \
  || fail "the engine's service does not start the installed engine"
grep -q "\"$HOME/.local/bin/kinetic\"" "$PLUGINS/kinetic.bar/KineticEnv.js" || fail "the pill bar does not find the kinetic command"
grep -q '"appearance.kinetic"' "$HOME/.config/omarchy/extensions/omarchy-menu.jsonc" || fail "no menu rows"
called "systemctl --user enable --now kinetic-wall.service" || fail "the first setup did not start the engine"
[[ $(jq -r .home "$DATA/install.json") == "$(realpath "$P")" ]] || fail "install.json does not name the plugin's folder"
[[ $(jq -r .source "$DATA/install.json") == "$(git remote get-url origin 2>/dev/null || echo "$REPO")" ]] || fail "install.json lost where Kinetic came from"
[[ $(kinetic() { "$HOME/.local/bin/kinetic" "$@"; }; kinetic setup status --json | jq -r .state) == ready ]] || fail "setup is not ready after install"

# Kinetic 0.1 moved over: its plugins and copy gone, the widget's place kept under the new id
[[ ! -e $PLUGINS/kinetic && ! -e $PLUGINS/kinetic.app && ! -e $DATA/lib && ! -e $DATA/shell ]] || fail "0.1's plugins or copy are left"
S=$HOME/.config/omarchy/shell.json
[[ $(jq -c '[.bar.layout.right[] | .id]' "$S") == "[\"omarchy.clock\",\"$ID\",\"omarchy.tray\"]" ]] || fail "the widget's place: $(jq -c .bar.layout.right "$S")"
[[ $(jq -c '[.plugins[] | .id]' "$S") == '["someone.else"]' ]] || fail "plugins[]: $(jq -c .plugins "$S")"
[[ $(jq -r '.bar.id, .bar.background, .bar.pill.style, .dock.position' "$S" | paste -sd' ') == "kinetic.bar pill glass bottom" ]] \
  || fail "the rest of shell.json changed: $(jq -c . "$S")"

# ---------- setup's states, and what the app does with them ----------
K=$HOME/.local/bin/kinetic
: > "$CALLS"
"$K" setup --yes > /dev/null 2>&1 || fail "setup again failed"
! grep -qE "systemctl --user (start|stop|restart|enable|disable)" "$CALLS" || fail "setting up the same files again touched the engine: $(cat "$CALLS")"
"$K" setup auto || fail "auto, ready: $?"
called "systemd-run .*--unit=kinetic-sync" || fail "auto, ready: no sync of the bar and the Hyprland plugin"
echo "# an update" >> "$P/integration/theme-set"
[[ $("$K" setup status --json | jq -r .state) == outdated ]] || fail "a changed plugin should be outdated"
: > "$CALLS"; "$K" setup auto || fail "auto, outdated: $?"
called "systemd-run .*--unit=kinetic-setup .*setup --yes" || fail "auto, outdated: setup did not start by itself"
"$K" setup --yes >/dev/null 2>&1 && [[ $("$K" setup status --json | jq -r .state) == ready ]] || fail "setup after an update"
# a plugin never set up asks once: the app opens on its Setup page the first time only
mv "$DATA/install.json" "$T/install.json"
rc=0; "$K" setup auto || rc=$?; [[ $rc == 3 ]] || fail "auto, needed: $rc (3 opens the Setup page)"
rc=0; "$K" setup auto || rc=$?; [[ $rc == 0 ]] || fail "auto, needed, asked already: $rc"
"$K" setup </dev/null >/dev/null 2>&1 && fail "the first setup ran without a yes"
mv "$T/install.json" "$DATA/install.json"

# ---------- removal ----------
"$DATA/uninstall/present" || fail "present: the plugin is there, the engine may start"
"$DATA/uninstall/uninstall.sh" --if-removed || fail "the cleanup with the plugin still there"
[[ -f $DATA/install.json && -x $HOME/.local/bin/kinetic-wall ]] || fail "the cleanup removed things while the plugin was there"
rm -rf "$P"   # as omarchy plugin remove does, after unloading it
: > "$CALLS"
"$DATA/uninstall/present" && fail "present: the plugin is gone, the engine must not start"
called "systemd-run .*--unit=kinetic-cleanup .*--if-removed" || fail "present: no cleanup scheduled"
"$DATA/uninstall/uninstall.sh" --if-removed > /dev/null || fail "the cleanup failed"
for f in .local/bin/kinetic .local/bin/kinetic-wall .local/bin/kinetic-bar-blur .local/bin/kinetic-window-blur .local/bin/kinetic-wall-weather .local/bin/kinetic-wall-pick \
         .config/systemd/user/kinetic-wall.service .local/share/kinetic .local/lib/kinetic .config/omarchy/plugins/kinetic.bar \
         .local/share/applications/kinetic.desktop .config/omarchy/hooks/post-update.d/kinetic-bar .config/omarchy/hooks/theme-set.d/kinetic-glass \
         .local/state/omarchy/toggles/hypr/kinetic-app.lua .local/state/omarchy/toggles/hypr/kinetic-plugin.lua .cache/kinetic; do
  [[ ! -e $HOME/$f ]] || fail "the cleanup left $f"
done
! grep -q kinetic "$HOME/.config/omarchy/extensions/omarchy-menu.jsonc" || fail "the cleanup left menu rows"
[[ $(jq -r '.bar.id // "none", .bar.background' "$S" | paste -sd' ') == "none glassy" ]] || fail "the bar is not Omarchy's again: $(jq -c .bar "$S")"
[[ $(jq -c '[.bar.layout[][]? | .id] | index("'"$ID"'")' "$S") == null ]] || fail "the widget is still on the bar"
[[ -d $HOME/.config/kinetic && -d $HOME/.local/state/kinetic ]] || fail "settings went with a plain removal"

# ---------- kinetic uninstall: the plugin itself too ----------
./install.sh > "$T/install2.log" 2>&1 || { cat "$T/install2.log"; fail "installing again failed"; }
"$P/kinetic" uninstall </dev/null >/dev/null 2>&1 && fail "uninstalled without a yes"
"$P/kinetic" uninstall --yes --purge > /dev/null || fail "kinetic uninstall failed"
[[ ! -e $P && ! -e $HOME/.config/kinetic && ! -e $HOME/.local/state/kinetic && ! -e $HOME/.local/bin/kinetic ]] \
  || fail "kinetic uninstall --purge left the plugin or settings"
# ---------- ./install.sh --link: a working copy linked in, and nothing written into it ----------
if [[ -d $T/export ]]; then
  find "$T/export" -printf '%P %s %T@\n' | sort > "$T/before"
  "$T/export/install.sh" --link > "$T/install3.log" 2>&1 || { cat "$T/install3.log"; fail "install.sh --link failed"; }
  [[ -L $P && $(realpath "$P") == "$(realpath "$T/export")" ]] || fail "--link did not link the copy in"
  find "$T/export" -printf '%P %s %T@\n' | sort > "$T/after"
  cmp -s "$T/before" "$T/after" || fail "setup wrote into the plugin's folder: $(diff "$T/before" "$T/after" | head -5)"
  rm "$P"   # omarchy plugin remove unlinks it
  "$DATA/uninstall/present" && fail "present: a linked plugin that is gone must not start the engine"
  "$DATA/uninstall/uninstall.sh" --if-removed > /dev/null || fail "the cleanup after unlinking failed"
  [[ ! -e $HOME/.local/bin/kinetic && ! -e $DATA ]] || fail "the cleanup after unlinking left Kinetic behind"
  [[ -d $T/export/lib ]] || fail "the cleanup touched the linked working copy"
fi
echo "the plugin: validated, installed over 0.1 and linked, set up, followed and removed without a trace (scratch home)"
