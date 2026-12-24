# e2e_session.sh — for the end-to-end scripts, in a throwaway virtual machine with LordOS installed: people who have a session because they signed in
# (tests/remote_signin.py), and programs known by their number. "." it as root, with $T the folder it is in.
SPASS='e2e only 7'
session_of() { for p in $(pgrep -u "$1" -x lord-server); do [ "$(cat "/proc/$(ps -o ppid= -p "$p" | tr -d ' ')/comm" 2>/dev/null)" = lord-sessreap ] && echo "$p"; done; }
sign_in() {
    echo "$1:$SPASS" | chpasswd
    su "$1" -c 'mkdir -p ~/.config/lordos; [ -e ~/.config/lordos/settings.json ] || echo "{\"language\":\"en\",\"languages\":[\"en\"],\"welcomeShown\":true,\"schema\":1,\"desktopChosen\":true}" > ~/.config/lordos/settings.json'
    if ! grep -qs '^enabled=1' /etc/lordos/remote/config; then
        mkdir -p /etc/lordos/remote; printf 'enabled=1\nport=5673\nallow=all\nnet=lan\n' > /etc/lordos/remote/config; systemctl reload lordos
        for i in $(seq 100); do grep -qs '"running":true' /run/lordos/status.json && break; sleep 0.1; done
    fi
    python3 -I "$T/remote_signin.py" "$1" "$SPASS" || return 1
    [ -n "$(session_of "$1")" ]
}
# a program of the test's in the background, known by its number: bg NAME command…; its number is in $(num NAME)
bg() { n_=$1; shift; "$@" & echo $! > "/tmp/e2e-$n_.pid"; }
num() { cat "/tmp/e2e-$1.pid" 2>/dev/null; }
runs() { [ -n "$(num "$1")" ] || return 1; case $(sed "s/.*) //" "/proc/$(num "$1")/stat" 2>/dev/null) in "" | Z*) return 1 ;; esac; }      # (one that ended and nobody has collected isn't running)
stop() { kill "-${2:-TERM}" "$(num "$1")" 2>/dev/null; for i in $(seq 50); do runs "$1" || break; sleep 0.1; done; }
# somebody's program with a file open: hold NAME FILE [private]; it says its own number, for su stays in front of it, and only one has the file open
hold() {
    [ -e "/tmp/e2e-$1.pid" ] && unlink "/tmp/e2e-$1.pid"
    ${3:+unshare -m --propagation private} su "$U" -c "exec sh -c 'echo \$\$ > /tmp/e2e-$1.pid; exec sleep 600' < '$2'" &
    for i in $(seq 30); do [ -s "/tmp/e2e-$1.pid" ] && break; sleep 0.1; done; sleep 0.5
}
