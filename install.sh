#!/bin/bash
# Install this copy of Kinetic as the Omarchy plugin deseret-engineer.kinetic, then set it
# up. Nothing here needs root. (From Omarchy's plugin directory, `omarchy plugin add`
# installs the plugin and the Kinetic app asks before setting it up: the same result.)
#
#   ./install.sh               install this copy and set it up
#   ./install.sh --link        link this working copy in instead of copying it (for
#                              development: QML edits need `omarchy-shell shell reloadPlugins`)
#   ./install.sh --no-service  don't start the wallpaper engine
#
# A git working copy goes in as a git checkout of its own commit, with the copy's
# uncommitted changes on top, tracking the repository it came from, so `kinetic update`
# and `omarchy plugin update` work on it. Anything else is copied as it is.
# uninstall.sh (or `kinetic uninstall`, or `omarchy plugin remove`) reverses all of it.
set -euo pipefail
SRC=$(cd "$(dirname "$(readlink -f "$0")")" && pwd)
cd "$SRC"
export PYTHONDONTWRITEBYTECODE=1

LINK=0 SETUP_ARGS=()
for a in "$@"; do
  case "$a" in
    --link) LINK=1 ;;
    --no-service) SETUP_ARGS+=(--no-service) ;;
    -h|--help) sed -n '2,13p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "unknown option: $a" >&2; exit 2 ;;
  esac
done

ID=$(jq -r .id manifest.json)
PLUGINS="$HOME/.config/omarchy/plugins"
TARGET="$PLUGINS/$ID"
step() { printf '\033[1m==>\033[0m %s\n' "$*"; }
command -v jq >/dev/null && command -v git >/dev/null || { echo "Kinetic needs jq and git: omarchy pkg add jq git" >&2; exit 1; }

# ---------- the plugin's folder ----------
same=0
[[ -e $TARGET ]] && [[ $(realpath "$TARGET") == "$SRC" ]] && same=1
source_json=null
validate() {
  command -v omarchy-plugin-validate >/dev/null || return 0
  omarchy-plugin-validate "$1" || { echo "Omarchy does not accept $1 as a plugin (above): nothing changed" >&2; exit 1; }
}
if (( same )); then
  validate "$SRC" # run from the installed plugin (or its link): set up what is here
elif (( LINK )); then
  validate "$SRC"
  step "Linking $SRC in as the plugin $ID"
  mkdir -p "$PLUGINS"
  [[ -L $TARGET ]] && rm -f "$TARGET"
  [[ -e $TARGET ]] && mv "$TARGET" "$PLUGINS/.$ID.bak.$(date -u +%Y%m%d%H%M%S)"
  ln -s "$SRC" "$TARGET"
else
  step "Installing this copy as the plugin $ID"
  mkdir -p "$PLUGINS"
  # staged under a hidden name (the shell passes over it), then moved into place at once
  stage=$(mktemp -d "$PLUGINS/.$ID.install.XXXXXX")
  trap 'rm -rf "$stage"' EXIT
  if git -C "$SRC" rev-parse --is-inside-work-tree >/dev/null 2>&1 \
     && [[ $(git -C "$SRC" rev-parse --show-toplevel) == "$SRC" ]]; then
    # a checkout of this commit (objects shared by hard links), tracking the copy's own remote
    rmdir "$stage"
    git clone --quiet --no-checkout -- "$SRC" "$stage"
    branch=$(git -C "$SRC" rev-parse --abbrev-ref HEAD)
    if [[ $branch == HEAD ]]; then git -C "$stage" checkout --quiet --detach "$(git -C "$SRC" rev-parse HEAD)"
    else git -C "$stage" checkout --quiet -B "$branch" "$(git -C "$SRC" rev-parse HEAD)"; fi
    if origin=$(git -C "$SRC" remote get-url origin 2>/dev/null); then
      git -C "$stage" remote set-url origin "$origin"
    fi
    # the files keep the copy's times, so the engine's build in ~/.cache only redoes what changed
    git -C "$SRC" ls-files -z | while IFS= read -r -d '' f; do
      if [[ -f $stage/$f && -e $SRC/$f ]]; then touch -c -h -r "$SRC/$f" "$stage/$f"; fi
    done
    # the copy's own changes on top, against its commit (staged or not): changed and new files
    # (not ignored ones), and deletions
    { git -C "$SRC" diff -z --name-only HEAD --; git -C "$SRC" ls-files -z --others --exclude-standard; } |
      while IFS= read -r -d '' f; do
        if [[ -e $SRC/$f && ! -L $SRC/$f ]]; then mkdir -p "$stage/$(dirname "$f")"; cp -p "$SRC/$f" "$stage/$f"; fi
      done
    git -C "$SRC" diff -z --name-only --diff-filter=D HEAD -- | while IFS= read -r -d '' f; do rm -f "${stage:?}/${f:?}"; done
  else
    # not a git working copy: everything but build output
    tar -C "$SRC" --exclude=./modules/wall/build --exclude='__pycache__' --exclude=./.git -cf - . | tar -C "$stage" -xf -
    source_json='{"source": null, "branch": null, "commit": null, "dirty": false}'
  fi
  validate "$stage"
  if [[ -L $TARGET ]]; then rm -f "$TARGET"; fi
  if [[ -e $TARGET ]]; then
    old="$PLUGINS/.$ID.old.$$"
    mv "$TARGET" "$old"
    mv "$stage" "$TARGET"
    rm -rf "$old"
  else
    mv "$stage" "$TARGET"
  fi
  trap - EXIT
fi

# ---------- set it up ----------
KINETIC_SOURCE=$source_json "$TARGET/kinetic" setup --yes "${SETUP_ARGS[@]}"

# ---------- on the bar ----------
# An earlier Kinetic's bar widget took the new id where it stood (setup moved it over);
# otherwise the widget goes beside the tray. The app comes with it: one plugin.
# (not -q: quiet mode answers yes even when the shell is not running)
if command -v omarchy-shell >/dev/null && omarchy-shell shell rescanPlugins >/dev/null 2>&1; then
  for _ in $(seq 40); do
    omarchy-shell shell listPlugins 2>/dev/null | jq -e --arg id "$ID" 'any(.[]; .id == $id)' >/dev/null 2>&1 && break
    sleep 0.1
  done
  if ! omarchy-shell shell listPlugins 2>/dev/null | jq -e --arg id "$ID" 'any(.[]; .id == $id and .enabled)' >/dev/null 2>&1; then
    step "Putting Kinetic on the bar"
    omarchy-bar put "$ID" --before omarchy.tray >/dev/null 2>&1 || omarchy-bar put "$ID" >/dev/null 2>&1 \
      || echo "    could not: omarchy plugin enable $ID"
  fi
else
  echo "The Omarchy shell is not running: once it is, omarchy plugin enable $ID"
fi

echo
echo "Kinetic is installed. Try:  kinetic app  |  kinetic preset apply contours  |  kinetic motion preset parallax"
echo "If the bar does not change, run: omarchy restart shell"
