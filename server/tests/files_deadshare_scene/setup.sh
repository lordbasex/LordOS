#!/bin/sh
# setup.sh HOME — a file as a Machines guest sends it (user.lordos.quarantine), to compare lord.fs.stat with statAsync
# the scene deletes and writes on /media/$USER/Images: only on the made-up one, inside its namespace
grep -q " /media/$USER/Images .* - fuse.rclone stuck: " /proc/self/mountinfo || { echo "stopped: run tests/files_deadshare.sh"; exit 1; }
mkdir -p "$1/Documents" && printf 'x' >"$1/marked.txt" && ln -s marked.txt "$1/link" && ln -s "/media/$USER/Images" "$1/far" || exit 1
python3 -c 'import os, sys
for k, v in (("quarantine", b"1"), ("from", b"Windows 11")): os.setxattr(sys.argv[1], "user.lordos." + k, v)' "$1/marked.txt" 2>/dev/null || true
