#!/bin/sh
# setup.sh HOME — the icons of Settings' menus, where lord-media reads them in a build that isn't installed
mkdir -p "$1/.local/share/icons/menus" && cp "$(dirname "$0")"/../../../assets/symbols/*.svg "$1/.local/share/icons/menus/"
