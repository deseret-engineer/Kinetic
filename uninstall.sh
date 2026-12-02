#!/bin/bash
# Remove Kinetic: what `kinetic setup` installed, then the plugin itself. Your settings
# stay (~/.config/kinetic, ~/.local/state/kinetic) unless you pass --purge.
#   ./uninstall.sh [--purge] [--yes]      the same as: kinetic uninstall
# (`omarchy plugin remove deseret-engineer.kinetic` does the same, keeping your settings.)
exec "$(dirname "$(readlink -f "$0")")/lib/uninstall.sh" "$@"
