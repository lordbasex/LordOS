#!/bin/sh
# loginonce_headless.sh — what starts with the session starts once (QA 0.8.10.3 R3: every theme switch opened the "Open at
# Login" apps again), against a headless lord-server with the real Flow and Classic (tests/theme_switch_scene.mjs login).
# Run from server/ or anywhere. Exit 77 when something it needs is missing, 1 on a failure.
#   1. the login: the login app opens, the machine that starts with the session starts, vm-kvm is asked for once;
#   2. a theme switch, with one more app and one more machine turned on meanwhile: nothing starts; nor on a language change;
#   3. lord-server killed (a crash) and started again in the same login: nothing starts;
#   4. the session ended (SIGTERM, as a log out ends it) and a new one: all of them start;
#   5. windows that come back at the login and are also in Open at Login: each app once, however late its turn is.
# Its folder is left for the caller to remove ($TMPDIR; tests/run_suites.sh gives its own, which it removes).
cd "$(dirname "$0")/.." || exit 1
[ -x build/lord-server ] || { echo "needs build/lord-server"; exit 77; }
command -v node >/dev/null 2>&1 || { echo "needs node"; exit 77; }
S=$(mktemp -d "${TMPDIR:-/tmp}/lonce.XXXXXX") || exit 1
chmod 700 "$S"
P=
trap '[ -n "$P" ] && kill $P 2>/dev/null' EXIT
R=0
mkdir -p "$S/home/.config/lordos"
node tests/theme_switch_scene.mjs "$S/themes" login >"$S/scene.log" 2>&1 || { echo "needs node with esbuild (npm install)"; tail -3 "$S/scene.log"; exit 77; }
SET=$S/home/.config/lordos/settings.json
LOG=$S/home/.cache/lordos/shell.log
BASE='"schema": 9, "desktopChosen": true, "welcomeShown": true, "language": "en"'
printf '{%s, "theme": "default", "sessionRestore": "off", "loginApps": ["app:calculator"], "machinesAtLogin": ["m-one"]}\n' "$BASE" >"$SET"

run_server() {   # $1: the theme
    env -u WAYLAND_DISPLAY -u DISPLAY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
        XDG_RUNTIME_DIR="$S" HOME="$S/home" LORD_GPU=0 LANG=en_US.UTF-8 \
        ./build/lord-server --headless 640x480 --theme "$S/themes/$1/theme.bundle.js" --timeout 150 >>"$S/server.log" 2>&1 &
    P=$!
}
wait_for() { n=0; while [ $n -lt 240 ] && ! grep -q "SCENE login $1 " "$LOG" 2>/dev/null; do sleep 0.5; n=$((n + 1)); done; }
line() { grep "SCENE login $1 " "$LOG" 2>/dev/null | tail -1 | sed 's/.*SCENE login //'; }
expect() {   # $1: the line's name; $2: what it must be after it; $3: what that says
    got=$(line "$1")
    if [ "$got" = "$1 $2" ]; then echo "ok   $3"; else echo "FAIL $3: got '$got', want '$1 $2'"; R=1; fi
}
end() { kill "$1" $P 2>/dev/null; wait $P 2>/dev/null; P=; }

run_server default
wait_for step0
expect step0 "theme=default calculator=1 clock=0 vms=m-one kvm=1" "the login starts them"
wait_for step1
expect step1 "theme=classic calculator=0 clock=0 vms= kvm=0" "a theme switch starts nothing again, nor what was turned on meanwhile"
wait_for language
expect language "theme=classic calculator=0 clock=0 vms= kvm=0" "a language change neither"
F=$S/lordos/login-started
[ -f "$F" ] && [ "$(stat -c %a "$F")" = 600 ] && echo "ok   the session's mark, the person's alone" || { echo "FAIL no mark in the runtime folder"; R=1; }

end -KILL
run_server classic
wait_for step2
expect step2 "theme=classic calculator=0 clock=0 vms= kvm=0" "the interface back after a crash: nothing starts again"
end -TERM
[ ! -e "$F" ] && echo "ok   the session ended: its mark is gone" || { echo "FAIL the mark outlived the session"; R=1; }

echo 3 >"$S/home/.scene-step"
run_server classic
wait_for step3
expect step3 "theme=classic calculator=1 clock=1 vms=m-one,m-two kvm=1" "the next session starts them"
end -TERM

# 8 windows come back 450 ms apart from 1.5 s on: the Calculator's turn is after Open at Login's 3 s
W=
for a in settings files clock monitor characters fonts cleaner calculator; do W="$W${W:+, }{\"id\": \"app:$a\", \"f\": {\"x\": 40, \"y\": 60, \"w\": 300, \"h\": 300}}"; done
printf '{%s, "theme": "classic", "sessionRestore": "always", "loginApps": ["app:calculator", "app:clock"], "sessionSaved": {"clean": true, "windows": [%s]}}\n' "$BASE" "$W" >"$SET"
echo 4 >"$S/home/.scene-step"
run_server classic
wait_for step4
expect step4 "theme=classic calculator=1 clock=1 vms= kvm=1" "a window that comes back isn't opened twice"
end -TERM
[ $R = 0 ] || grep -e SCENE -e rror "$LOG" | tail -20
exit $R
