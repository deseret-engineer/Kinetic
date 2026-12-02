#!/bin/bash
# kinetic update and kinetic settings, against a scratch repository made from this one:
# the plugin's folder a checkout (as `omarchy plugin add` leaves it) or a copy (as
# install.sh leaves one from a folder), checking, branches, every status, applying (with
# a stand-in for setup), what it refuses, rolling back, and the lock. KINETIC_HOME always
# points into the scratch folder: this working copy is never fetched into or checked out.
set -euo pipefail
cd "$(dirname "$0")/.."
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fail() { echo "update test: $*" >&2; exit 1; }
export XDG_CONFIG_HOME=$T/config XDG_STATE_HOME=$T/state XDG_CACHE_HOME=$T/cache XDG_DATA_HOME=$T/data
export GIT_CONFIG_GLOBAL=/dev/null GIT_AUTHOR_NAME=t GIT_AUTHOR_EMAIL=t@t GIT_COMMITTER_NAME=t GIT_COMMITTER_EMAIL=t@t
export PYTHONDONTWRITEBYTECODE=1 KINETIC_UPDATE_VALIDATE=true
unset KINETIC_YES
export KINETIC_HOME=$T/plugin
up() { python3 lib/update.py "$@"; }
set_() { python3 lib/settings.py "$@"; }
st() { jq -r "$1" "$T/state/kinetic/update.json"; }
installed() { mkdir -p "$T/data/kinetic"; jq -n --arg s "$1" --arg b "$2" --arg c "$3" \
  '{version: "0.2.0", source: $s, branch: $b, commit: $c, dirty: false}' > "$T/data/kinetic/install.json"; }

# a remote made of this repository's files: dev three commits on, main one behind it,
# and old, a Kinetic from before it was an Omarchy plugin (no manifest.json)
mkdir "$T/work"
git ls-files -z --cached --others --exclude-standard | while IFS= read -r -d '' f; do
  [[ -e $f ]] && { mkdir -p "$T/work/$(dirname "$f")"; cp -p "$f" "$T/work/$f"; }
done
git init -q -b dev "$T/work"
for n in 1 2 3; do
  sed -i "s/^KINETIC_VERSION=.*/KINETIC_VERSION=0.2.$n/" "$T/work/lib/kinetic.sh"
  git -C "$T/work" add -A && git -C "$T/work" commit -qm "change $n"
  [[ $n == 2 ]] && git -C "$T/work" branch main
done
git -C "$T/work" checkout -q -b old main~1 && git -C "$T/work" rm -q manifest.json && git -C "$T/work" commit -qm "before the plugin"
git -C "$T/work" checkout -q dev
git clone -q --bare "$T/work" "$T/remote.git"
c1=$(git -C "$T/work" rev-parse dev~2) c3=$(git -C "$T/work" rev-parse dev)
plugin() { # the plugin's folder, a checkout of the remote at a commit of dev
  rm -rf "$T/plugin"; git clone -q -b dev "$T/remote.git" "$T/plugin"; git -C "$T/plugin" reset -q --hard "$1"; }

# ---------- a checkout, as `omarchy plugin add` leaves it ----------
plugin "$c1"
# settings: the branch defaults to the one checked out
[[ $(set_ get updateBranch) == '"dev"' ]] || fail "the branch should default to the checked-out one: $(set_ get updateBranch)"
[[ $(set_ get updateCheck) == true ]] || fail "checking should default to on"
set_ set updateBranch '../x' 2>/dev/null && fail "a bad branch name was taken"
set_ set updateCheck maybe 2>/dev/null && fail "a bad bool was taken"
set_ set updateCheck off && [[ $(set_ get updateCheck) == false ]] || fail "updateCheck off"
set_ unset updateCheck && [[ $(set_ get updateCheck) == true ]] || fail "unset"

[[ $(up branches --json | jq -c .) == '["main","dev","old"]' ]] || fail "branches: $(up branches --json)"
up check >/dev/null; [[ $(st .status) == available && $(st .behind) == 2 && $(st .latestVersion) == 0.2.3 ]] \
  || fail "behind dev: $(st .status) $(st .behind) $(st .latestVersion)"
[[ $(st '.changes | join(",")') == "change 3,change 2" ]] || fail "changes: $(st '.changes')"
[[ $(git -C "$T/plugin" rev-parse HEAD) == "$c1" && -z $(git -C "$T/plugin" status --porcelain) ]] \
  || fail "checking changed the plugin's files"
set_ set updateBranch main; up check >/dev/null; [[ $(st .status) == available ]] || fail "main from c1: $(st .status)"
set_ set updateBranch gone; up check >/dev/null || true
[[ $(st .status) == error && $(st .error) == "there is no branch gone" ]] || fail "missing branch: $(st .error)"
set_ unset updateBranch

# apply: the checkout moves to the branch's tip, setup runs in it, the state says so
KINETIC_UPDATE_SETUP="sh -c 'pwd > \"$T/ran\"; echo setting-up'" up apply --yes >/dev/null || fail "apply failed: $(st .error)"
[[ $(git -C "$T/plugin" rev-parse HEAD) == "$c3" && $(git -C "$T/plugin" rev-parse --abbrev-ref HEAD) == dev ]] || fail "the checkout is not at dev's tip"
[[ $(cat "$T/ran") == "$T/plugin" ]] || fail "setup did not run in the plugin's folder"
[[ $(cat "$T/state/kinetic/update.log") == setting-up ]] || fail "setup's output was not logged"
[[ $(st .status) == current ]] || fail "after apply: $(st .status)"
[[ $(KINETIC_UPDATE_SETUP=false up apply --yes) == *"up to date"* ]] || fail "applied with nothing new"
set_ set updateBranch main; up check >/dev/null; [[ $(st .status) == ahead ]] || fail "dev ahead of main: $(st .status)"
set_ unset updateBranch
# a failed setup is a failed update, with the new files in place
plugin "$c1"
KINETIC_UPDATE_SETUP=false up apply --yes >/dev/null 2>&1 && fail "a failed setup reported success"
[[ $(st .status) == failed ]] || fail "after a failed setup: $(st .status)"
# refusals: changes of its own, a validator's no (rolled back), a branch from before the plugin, no yes
plugin "$c1"; echo "# mine" >> "$T/plugin/lib/kinetic.sh"
KINETIC_UPDATE_SETUP=true up apply --yes >/dev/null 2>&1 && fail "updated over the folder's own changes"
[[ $(st .error) == *"changes of its own"* && $(git -C "$T/plugin" rev-parse HEAD) == "$c1" ]] || fail "own changes: $(st .error)"
plugin "$c1"
KINETIC_UPDATE_VALIDATE=false KINETIC_UPDATE_SETUP=true up apply --yes >/dev/null 2>&1 && fail "updated past the validator"
[[ $(st .error) == *"plugin check refused"* && $(git -C "$T/plugin" rev-parse HEAD) == "$c1" ]] \
  || fail "the validator's no was not rolled back: $(st .error) $(git -C "$T/plugin" rev-parse HEAD)"
[[ $(git -C "$T/plugin" rev-parse --abbrev-ref HEAD) == dev ]] || fail "the rollback left another branch checked out"
set_ set updateBranch old
KINETIC_UPDATE_SETUP=true up apply --yes >/dev/null 2>&1 && fail "updated to a Kinetic from before the plugin"
[[ $(st .error) == *"before it was an Omarchy plugin"* ]] || fail "pre-plugin branch: $(st .error)"
set_ unset updateBranch
up apply </dev/null >/dev/null 2>&1 && fail "applied without --yes and no terminal"
[[ $(st .error) == *"needs --yes"* ]] || fail "a refused apply should say why: $(st .error)"
# one update at a time
exec 9>"$T/state/kinetic/update.lock"; flock -n 9
out=$(KINETIC_UPDATE_SETUP=true up apply --yes 2>&1) && fail "a second update ran"
[[ $out == *"already running"* ]] || fail "lock: $out"
exec 9>&-
# through the plugin's own kinetic, as the app runs it: --yes comes off and travels as KINETIC_YES=1
plugin "$c1"
KINETIC_UPDATE_SETUP=true "$T/plugin/kinetic" update apply --yes </dev/null >/dev/null || fail "kinetic update apply --yes did not update"
[[ $(st .status) == current && $(git -C "$T/plugin" rev-parse HEAD) == "$c3" ]] || fail "through kinetic: $(st .status)"

# ---------- a copy, as install.sh leaves one from a folder ----------
rm -rf "$T/plugin"; git -C "$T/work" archive "$c1" | (mkdir "$T/plugin" && tar -x -C "$T/plugin")
installed "$T/remote.git" dev "$c1"
[[ $(set_ get updateBranch) == '"dev"' ]] || fail "a copy's branch comes from install.json"
up check >/dev/null; [[ $(st .status) == available && $(st .behind) == 2 ]] || fail "copy, behind dev: $(st .status)"
[[ ! -d $T/plugin/.git ]] || fail "checking turned the copy into a checkout"
KINETIC_UPDATE_SETUP="sh -c 'pwd > \"$T/ran\"'" up apply --yes >/dev/null || fail "copy: apply failed: $(st .error)"
[[ -d $T/plugin/.git && $(git -C "$T/plugin" rev-parse HEAD) == "$c3" ]] || fail "the copy did not become a checkout of dev's tip"
[[ $(cat "$T/ran") == "$T/plugin" ]] || fail "copy: setup did not run in the new checkout"
[[ -z $(find "$T" -maxdepth 1 -name '.plugin.*') ]] || fail "the swap left a folder behind"
# refusals: no source, and a source that is not a repository address
rm -rf "$T/plugin"; git -C "$T/work" archive "$c1" | (mkdir "$T/plugin" && tar -x -C "$T/plugin")
installed "" dev "$c1"; up check >/dev/null 2>&1 && fail "checked with no source"
[[ $(st .error) == *"did not come from a git repository"* ]] || fail "no source: $(st .error)"
installed "--upload-pack=touch $T/pwned" dev "$c1"; up check >/dev/null 2>&1 && fail "an option as a source"
[[ ! -e $T/pwned ]] || fail "a source ran a command"
echo "updates: checked, applied in place (a checkout, a copy made one), refused, rolled back and locked against a scratch repository"
