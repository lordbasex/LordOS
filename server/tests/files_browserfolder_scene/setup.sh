#!/bin/sh
# setup.sh HOME — the scene's folders (tests/app_scene_headless.sh files_browserfolder_scene): a made-up Chromium's, with a profile.
H=${1:?usage: setup.sh HOME}
mkdir -p "$H/.config/chromium/NativeMessagingHosts" "$H/.config/chromium/Default" || exit 1
echo made-up >"$H/.config/chromium/Default/Preferences"
