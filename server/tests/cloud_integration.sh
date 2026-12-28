#!/bin/sh
# cloud_integration.sh — lord-server's cloud code (build/cloud-harness, the same src/cloud) against a local WebDAV server
# that rclone itself serves on loopback (docs/CLOUD.md 16). Needs fuse3 and python3; runs as a normal user in a
# throwaway home, never touches ~/Cloud.
#
#   sh tests/cloud_integration.sh <build dir> <rclone binary>
# (the stand-in server lists with --dir-cache-time 1s: changes made on its side show at once, as on a real server)
#
# Checks: rclone rcd has no TCP listener, the rc folder is 0700 and the socket only the user's, no password on any
# command line or in the environment, calls without the credentials are refused (config/dump, core/command), another
# local user can't connect (when sudo works without a password), rclone.conf holds no secret; then add an account,
# mount, read, Free Up Space while not open, refused while open, write → queue → server, Pause and Resume, Keep on This
# Computer, links unsupported on WebDAV, Restart and a crash restarted by itself, rename, remove.
set -u
B=${1:?build dir}
RC=${2:?rclone binary}
case $B in /*) ;; *) B=$(pwd)/$B ;; esac
case $RC in /*) ;; *) RC=$(pwd)/$RC ;; esac
[ -x "$B/cloud-harness" ] || { echo "no $B/cloud-harness (make build/cloud-harness)"; exit 2; }
[ -x "$RC" ] || { echo "no rclone at $RC"; exit 2; }
T=$(mktemp -d "${TMPDIR:-/tmp}/cloud-int.XXXXXX") || exit 1
H=$T/home R=$T/run S=$T/srv
mkdir -p "$H" "$R" "$S/Projects"
chmod 700 "$R"
pass=0 fail=0
ok()  { pass=$((pass + 1)); printf '  ok    %s\n' "$1"; }
bad() { fail=$((fail + 1)); printf '  FAIL  %s%s\n' "$1" "${2:+: $2}"; }
check() { n=$1; shift; if "$@"; then ok "$n"; else bad "$n" "$(printf '%s' "${r:-}" | cut -c1-300)"; fi; }

cleanup() {
    exec 3>&- 2>/dev/null
    [ -n "${HP:-}" ] && kill "$HP" 2>/dev/null
    [ -n "${DAV:-}" ] && kill -CONT "$DAV" 2>/dev/null; [ -n "${DAV:-}" ] && kill "$DAV" 2>/dev/null
    for p in ${EXTRA:-}; do kill "$p" 2>/dev/null; done
    for m in "$H"/Cloud/*; do [ -d "$m" ] && fusermount3 -u -z "$m" 2>/dev/null; done
    pkill -f "$R/lordos/cloud/rc.sock" 2>/dev/null
    sleep 0.5
    rm -rf "$T"
}
trap cleanup EXIT INT TERM

# the "cloud": a local WebDAV server with its own user
head -c 5000000 /dev/urandom >"$S/Projects/big.bin"
echo hello >"$S/notes.txt"
echo bye >"$S/gone.txt"
echo "the original" >"$S/conflict.txt"
echo "offline original" >"$S/offc.txt"
mkdir -p "$S/Gone/Inner"; echo a >"$S/Gone/a.txt"; echo b >"$S/Gone/Inner/b.txt"
PORT=$(python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1])')
"$RC" serve webdav "$S" --addr "127.0.0.1:$PORT" --user dav --pass davpass --dir-cache-time 1s >"$T/dav.log" 2>&1 &
DAV=$!
sleep 1

mkfifo "$T/in" "$T/out"
ASSETS=$(cd "$(dirname "$0")/../../assets" 2>/dev/null && pwd)
# the harness is lord-server's cloud side; started again later on the same home, as a new session would
start_harness() {
    env -i HOME="$H" XDG_RUNTIME_DIR="$R" PATH=/usr/bin:/bin LORDOS_CLOUD_RCLONE="$RC" LORDOS_ASSETS="$ASSETS" "$B/cloud-harness" <"$T/in" >"$T/out" 2>>"$T/harness.log" &
    HP=$!
    exec 3>"$T/in" 4<"$T/out"
}
start_harness
# one command, its one line (lines about opened pages are skipped)
cmd() { echo "$*" >&3; while IFS= read -r L <&4; do case $L in '{"opened"'*) continue ;; esac; break; done; printf '%s' "$L"; }
has() { case $1 in *"$2"*) return 0 ;; esac; return 1; }
rcd_pid() { pgrep -u "$(id -u)" -f "rcd --rc-addr unix://$R/lordos/cloud/rc.sock" | head -1; }

echo "== Cloud integration ($(uname -m), $("$RC" version 2>/dev/null | head -1))"
r=$(cmd providers)
check "providers: rclone started and asked (17.2 item 1)" sh -c 'case "$1" in "["*"\"kind\":"*) exit 0;; esac; exit 1' x "$r"
r2=$(cmd wait '"running":true' 20)
for k in webdav sftp s3 dropbox drive crypt nextcloud; do
    check "providers has $k" has "$r" "\"kind\":\"$k\""
done
for k in alias union local memory http cache chunker combine compress hasher archive tardigrade; do
    check "providers leaves out $k" sh -c 'case "$1" in *"\"kind\":\"$2\""*) exit 1;; esac; exit 0' x "$r" "$k"
done
check "providers: rclone's own name WebDAV" has "$r" '"label":"WebDAV"'
check "providers: rclone's own name SSH/SFTP" has "$r" '"label":"SSH/SFTP"'
check "providers: the drive variant Nextcloud is ours" has "$r" '"kind":"nextcloud","label":"Nextcloud"' 
check "providers: groups derived (dropbox oauth, s3 object, webdav server)" sh -c 'case "$1" in *"\"kind\":\"s3\",\"label\""*"\"group\":\"object\""*) exit 0;; esac; exit 1' x "$r"
check "providers: verified from assets/cloud/providers.json (webdav)" sh -c 'echo "$1" | grep -q "\"kind\":\"webdav\",[^{]*\"verified\":true"' x "$r"
check "providers: a kind not verified says so (dropbox)" sh -c 'echo "$1" | grep -q "\"kind\":\"dropbox\",[^{]*\"verified\":false"' x "$r"
r=$(cmd providers)
check "providers asked again: still the list" has "$r" '"kind":"webdav"'

P=$(rcd_pid)
check "rcd is running" test -n "$P"
check "no TCP listener of rcd" sh -c "! ss -ltnpH 2>/dev/null | grep -q 'pid=$P,'"
check "no listener of rcd at all but its socket" sh -c "! ss -lnpH 2>/dev/null | grep 'pid=$P,' | grep -qv 'rc.sock'"
check "rc folder 0700" test "$(stat -c %a "$R/lordos/cloud")" = 700
check "rc socket for the user only" sh -c "m=\$(stat -c %a '$R/lordos/cloud/rc.sock'); [ \$((0\$m & 077)) -eq 0 ]"
check "no rc password or user on rcd's command line" sh -c "! tr '\\0' ' ' </proc/$P/cmdline | grep -Eq -- '--rc-pass|--rc-user|--rc-no-auth'"
check "rc credentials only through a memfd htpasswd" sh -c "tr '\\0' ' ' </proc/$P/cmdline | grep -q -- '--rc-htpasswd /proc/self/fd/3'"
check "no RCLONE_RC_ variable in rcd's environment" sh -c "! tr '\\0' '\\n' </proc/$P/environ | grep -q '^RCLONE_RC'"
check "in-memory configuration (--config \"\")" sh -c "tr '\\0' '|' </proc/$P/cmdline | grep -q -- '|--config||'"
NOAUTH=$(python3 - "$R/lordos/cloud/rc.sock" <<'EOF'
import socket, sys
out = []
for m in ("config/dump", "core/command", "operations/list"):
    s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1])
    s.sendall(("POST /%s HTTP/1.0\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}" % m).encode())
    d = b""
    while True:
        c = s.recv(4096)
        if not c: break
        d += c
    out.append(d.split(b" ")[1].decode())
print(" ".join(out))
EOF
)
check "calls without the credentials refused (config/dump, core/command, operations/list: $NOAUTH)" test "$NOAUTH" = "401 401 401"
if sudo -n true 2>/dev/null; then
    if sudo -n -u nobody python3 -c "import socket,sys; s=socket.socket(socket.AF_UNIX); s.connect(sys.argv[1])" "$R/lordos/cloud/rc.sock" 2>/dev/null
    then bad "another local user can't connect"; else ok "another local user can't connect"; fi
else echo "  skip  another local user (sudo needs a password)"; fi

r=$(cmd add webdav Work "{\"url\":\"http://127.0.0.1:$PORT\",\"user\":\"dav\",\"pass\":\"davpass\",\"nosuch\":\"x\"}")
check "add refuses a field the provider doesn't have" has "$r" '"field":"nosuch"'
r=$(cmd add webdav ../Work "{\"url\":\"http://127.0.0.1:$PORT\"}")
check "add refuses a name that isn't a folder name" has "$r" 'cloud.badName'
# B5: an option that runs a program is never accepted (4.2): sftp's `ssh` is rclone's external ssh command
r=$(cmd add sftp Evil "{\"host\":\"127.0.0.1\",\"user\":\"x\",\"ssh\":\"sh -c \\\"id > $T/pwned\\\"\"}")
check "add sftp with ssh= is refused (cloud.badField)" has "$r" '"error":"cloud.badField","field":"ssh"'
r=$(cmd add sftp Evil2 "{\"host\":\"127.0.0.1\",\"user\":\"x\",\"key_file\":\"$H/.ssh/id_ed25519\"}")
check "add sftp with key_file= is refused" has "$r" '"field":"key_file"'
r=$(cmd add webdav Evil3 "{\"url\":\"http://127.0.0.1:$PORT\",\"bearer_token_command\":\"touch $T/pwned\"}")
check "add webdav with bearer_token_command= is refused" has "$r" 'cloud.badField'
sleep 2
check "nothing was run (no file written)" test ! -e "$T/pwned"
r=$(cmd state)
check "and no account was made" sh -c 'case "$1" in *Evil*) exit 1;; esac; exit 0' x "$r"
r=$(cmd providers)
printf '%s' "$r" > "$T/providers.json"
check "no kind offers an option that runs a program or names a local file (all kinds)" python3 - "$T/providers.json" <<'PY'
import json, re, sys
bad = re.compile(r'(_command|_file|_path|_socket|_dir|_cmd|_exec|_agent)$|^(ssh|server_command|key_use_agent|unix_socket|known_hosts_file|env_auth|use_msi|use_az|socks_proxy|http_proxy)$|^config_')
l = json.load(open(sys.argv[1]))
hits = [(p['kind'], f['name']) for p in l for f in p['fields'] if bad.search(f['name'])]
print(len(l), 'kinds', sum(len(p['fields']) for p in l), 'fields', hits)
sys.exit(1 if hits or len(l) < 50 else 0)
PY

# B4: a new account must answer before it counts
r=$(cmd add webdav Wrong "{\"url\":\"http://127.0.0.1:$PORT\",\"user\":\"dav\",\"pass\":\"nottheone\"}")
check "add with a wrong password: cloud.authFailed" has "$r" 'cloud.authFailed'
NP=$(python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1])')
r=$(cmd add webdav Nowhere "{\"url\":\"http://127.0.0.1:$NP\",\"user\":\"dav\",\"pass\":\"davpass\"}")
check "add with nothing listening: cloud.unreachable" has "$r" 'cloud.unreachable'
r=$(cmd add webdav BadUrl "{\"url\":\"http://127.0.0.1:99999\",\"user\":\"dav\",\"pass\":\"davpass\"}")
check "add with a port that can't be: cloud.badAddress" has "$r" 'cloud.badAddress'
r=$(cmd state)
check "none of them left an account" sh -c 'case "$1" in *Wrong*|*Nowhere*|*BadUrl*) exit 1;; esac; exit 0' x "$r"
check "nor a folder, a keyring item or a line in accounts.json" sh -c "[ ! -e '$H/Cloud/Wrong' ] && [ ! -e '$H/Cloud/Nowhere' ] && ! grep -q Wrong '$H/.config/lordos/cloud/accounts.json' 2>/dev/null && [ -z \"\$(ls '$H/.harness-keyring' 2>/dev/null | grep -v LOCKED)\" ]"

r=$(cmd add webdav Work "{\"url\":\"http://127.0.0.1:$PORT\",\"user\":\"dav\",\"pass\":\"davpass\"}")
ID=$(printf '%s' "$r" | sed -n 's/.*"id":"\([a-z0-9]*\)".*/\1/p')
check "add an account: $ID" test -n "$ID"
r=$(cmd wait '"mounted":true' 30)
check "mounted at ~/Cloud/Work" has "$r" '"ok"'
M=$H/Cloud/Work
check "the mount is a FUSE rclone mount" sh -c "grep -q ' $M fuse.rclone ' /proc/self/mounts"
check "rclone.conf 0600" test "$(stat -c %a "$H/.config/lordos/cloud/rclone.conf")" = 600
check "rclone.conf holds no secret" sh -c "! grep -Eq '^pass|davpass|^token' '$H/.config/lordos/cloud/rclone.conf' && grep -q 'url = http://127.0.0.1:$PORT' '$H/.config/lordos/cloud/rclone.conf'"
r=$(cmd secret "$ID")
check "the password is in the keyring (stand-in), obscured by rclone" sh -c 'case "$1" in *"\"pass\":"*) case "$1" in *davpass*) exit 1;; esac; exit 0;; esac; exit 1' x "$r"
check "no password in accounts.json" sh -c "! grep -q davpass '$H/.config/lordos/cloud/accounts.json'"
check "nothing secret in any file of ~/.config/lordos/cloud" sh -c "! grep -rq davpass '$H/.config/lordos/cloud'"

# rclone's own questions (17.2 item 3): Jottacloud's setup asks which kind of sign-in, then for a login token
r=$(cmd add jottacloud Jotta '{}')
check "add answers rclone's question (Jottacloud: config_type)" sh -c 'case "$1" in *"\"question\":"*"\"name\":\"config_type\""*"\"value\":\"standard\""*) exit 0;; esac; exit 1' x "$r"
QS=$(printf '%s' "$r" | sed -n 's/.*"state":"\([^"]*\)".*/\1/p')
check "the question's state names the account" sh -c 'case "$1" in c*:*) exit 0;; esac; exit 1' x "$QS"
r2=$(cmd state)
check "the account shows while it is being set up" has "$r2" '"configuring":true'
r=$(cmd answer "$QS" standard)
check "answer: rclone's next question" has "$r" '"question":'
QS2=$(printf '%s' "$r" | sed -n 's/.*"state":"\([^"]*\)".*/\1/p')
r=$(cmd answer "$QS2" not-a-real-login-token)
check "a wrong answer ends with an error" has "$r" '"error":'
r=$(cmd state)
check "and the half-made account is gone" sh -c 'case "$1" in *Jotta*) exit 1;; esac; exit 0' x "$r"
r=$(cmd answer "$QS2" again)
check "answering a question that's gone is refused" has "$r" '"error":'

# Sign In Again for a server account: add with the same name is an update of that account
OLD=$(cmd secret "$ID")
r=$(cmd add webdav work "{\"url\":\"http://127.0.0.1:$PORT\",\"user\":\"dav\",\"pass\":\"davpass\"}")
check "add with an existing account's name: the same account" has "$r" "\"id\":\"$ID\""
r=$(cmd add s3 Work "{}")
check "an existing name of another kind is refused" has "$r" 'cloud.nameTaken'
for i in $(seq 40); do NEW=$(cmd secret "$ID"); [ "$NEW" != "$OLD" ] && break; sleep 0.25; done
check "new credentials saved in the keyring" test "$NEW" != "$OLD"
r=$(cmd wait '"mounted":true' 30)
check "still one account, mounted again" sh -c 'case "$1" in *"\"id\":\"c"*"\"id\":\"c"*) exit 1;; *"\"mounted\":true"*) exit 0;; esac; exit 1' x "$(cmd state)"
check "read through the mount" test "$(cat "$M/notes.txt")" = hello
want=$(sha256sum <"$S/Projects/big.bin" | cut -c1-64)
check "a 5 MB file comes down whole" test "$(sha256sum <"$M/Projects/big.bin" | cut -c1-64)" = "$want"
sleep 12                                    # past rclone's handle hold and our margin
r=$(cmd status "$M/Projects/big.bin")
check "status: on this computer" has "$r" '"st":"here"'
r=$(cmd status "$M/notes.txt")
check "status: notes on this computer" has "$r" '"st":"here"'
r=$(cmd free "$M/Projects/big.bin")
check "Free Up Space while not open" sh -c 'case "$1" in *"\"freed\":0,"*) exit 1;; *"\"freed\":"*) exit 0;; esac; exit 1' x "$r"
check "its cached copy is gone" test ! -e "$H/.cache/lordos/cloud/vfs/$ID/Projects/big.bin"
r=$(cmd status "$M/Projects/big.bin")
check "status: in the cloud" has "$r" '"st":"cloud"'
check "read again after freeing: same bytes" test "$(sha256sum <"$M/Projects/big.bin" | cut -c1-64)" = "$want"

exec 5<"$M/Projects/big.bin"
head -c 1000 <&5 >/dev/null
r=$(cmd free "$M/Projects/big.bin")
check "Free Up Space refused while open" has "$r" '"reason":"open"'
check "its cached copy stays while open" test -e "$H/.cache/lordos/cloud/vfs/$ID/Projects/big.bin"
exec 5<&-
sleep 12
r=$(cmd free "$M/Projects/big.bin")
check "and allowed once closed" sh -c 'case "$1" in *"\"reason\":\"open\""*) exit 1;; esac; exit 0' x "$r"

echo "changed here" >"$M/notes.txt"
r=$(cmd status "$M/notes.txt")
check "status after a write: going up" has "$r" '"st":"up"'
r=$(cmd free "$M/notes.txt")
check "Free Up Space refuses a file waiting to go up" has "$r" '"reason":"pending"'
check "its cached copy stays" test -e "$H/.cache/lordos/cloud/vfs/$ID/notes.txt"
r=$(cmd wait '"up":{"files":0' 20)
for i in $(seq 120); do [ "$(cat "$S/notes.txt")" = "changed here" ] && break; sleep 0.5; done   # a slow or busy machine: up to 60 s
check "the write reached the server" test "$(cat "$S/notes.txt")" = "changed here"

r=$(cmd pause "$ID")
r=$(cmd wait '"state":"paused"' 10)
check "Pause: the account says paused" has "$r" '"ok"'
echo "made while paused" >"$M/paused.txt"
sleep 11
check "Pause holds the upload back (11 s, WriteBack 5 s)" test ! -e "$S/paused.txt"
r=$(cmd status "$M/paused.txt")
check "status while paused: going up" has "$r" '"st":"up"'
r=$(cmd free "$M/paused.txt")
check "Free Up Space refuses it: waiting to go up" has "$r" '"reason":"pending"'
r=$(cmd wait '"up":{"files":1' 10)
check "rclone's queue holds it" has "$r" '"ok"' 
check "#408: a file held back by Pause keeps its only copy here" test -s "$H/.cache/lordos/cloud/vfs/$ID/paused.txt"
r=$(cmd resume "$ID")
for i in $(seq 40); do [ -e "$S/paused.txt" ] && break; sleep 0.5; done
check "Resume lets it go up" test "$(cat "$S/paused.txt" 2>/dev/null)" = "made while paused"
# #408: the account is used only in the cloud (nothing kept): what went up through the mount leaves this computer once
# its upload has ended, and reads back from the cloud
for i in $(seq 80); do [ ! -e "$H/.cache/lordos/cloud/vfs/$ID/paused.txt" ] && break; sleep 0.5; done
check "#408: once up, its copy here is freed by itself" test ! -e "$H/.cache/lordos/cloud/vfs/$ID/paused.txt"
r=$(cmd status "$M/paused.txt")
check "#408: status: in the cloud" has "$r" '"st":"cloud"'
check "#408: and it reads back from the cloud" test "$(cat "$M/paused.txt")" = "made while paused"
# #408: a folder of six files copied in (the issue's own steps)
mkdir -p "$T/six"; for n in 1 2 3 4 5 6; do head -c $((n * 70000)) /dev/urandom >"$T/six/photo$n.jpg"; done
cp -r "$T/six" "$M/Six"
for i in $(seq 120); do
    left=0; for n in 1 2 3 4 5 6; do [ -e "$H/.cache/lordos/cloud/vfs/$ID/Six/photo$n.jpg" ] && left=$((left + 1)); done
    [ "$left" = 0 ] && break; sleep 0.5
done
check "#408: a copied folder's six files all freed here once up ($left left)" test "$left" = 0
same=0; for n in 1 2 3 4 5 6; do cmp -s "$T/six/photo$n.jpg" "$S/Six/photo$n.jpg" && same=$((same + 1)); done
check "#408: and all six are whole in the cloud" test "$same" = 6
r=$(cmd status "$M/Six/photo3.jpg")
check "#408: each one says in the cloud" has "$r" '"st":"cloud"'
check "#408: and reads back whole" cmp -s "$T/six/photo6.jpg" "$M/Six/photo6.jpg"
# #408: a file still open once its upload ended stays until it is closed
echo "held open" >"$M/held.txt"
exec 7<"$M/held.txt"
for i in $(seq 60); do [ "$(cat "$S/held.txt" 2>/dev/null)" = "held open" ] && break; sleep 0.5; done
sleep 6
check "#408: up, but open: its copy stays" test -e "$H/.cache/lordos/cloud/vfs/$ID/held.txt"
exec 7<&-
for i in $(seq 80); do [ ! -e "$H/.cache/lordos/cloud/vfs/$ID/held.txt" ] && break; sleep 0.5; done
check "#408: and goes once closed" test ! -e "$H/.cache/lordos/cloud/vfs/$ID/held.txt"

r=$(cmd link "$M/notes.txt" 7d)
check "a link on WebDAV: unsupported" has "$r" 'unsupported'
r=$(cmd links "$ID")
check "links list empty" test "$r" = "[]"
r=$(cmd website "$ID")
check "Open Website: none for an http address" test "$r" = "null"

# Delete in the cloud (17.2 item 6): through the mount, never outside an account
r=$(cmd delete "$M/gone.txt")
check "delete a file: done" has "$r" '"ok":true'
for i in $(seq 20); do [ ! -e "$S/gone.txt" ] && break; sleep 0.5; done
check "the file is gone on the server" test ! -e "$S/gone.txt"
r=$(cmd delete "$M/Gone")
check "delete a folder with what is in it" sh -c 'case "$1" in *"\"ok\":true"*"\"deleted\":"*) exit 0;; esac; exit 1' x "$r"
for i in $(seq 20); do [ ! -e "$S/Gone" ] && break; sleep 0.5; done
check "the folder is gone on the server" test ! -e "$S/Gone"
check "no .Trash folder made in the cloud" sh -c "! ls -a '$S' | grep -q '^\.Trash'"
echo keep >"$H/outside.txt"
r=$(cmd delete "$H/outside.txt")
check "delete refuses a path outside ~/Cloud" has "$r" 'cloud.badPath'
check "and leaves it" test -e "$H/outside.txt"
r=$(cmd delete "$M")
check "delete refuses the account's own folder" has "$r" 'cloud.badPath'
r=$(cmd delete "$M/../Work/notes.txt")
check "delete refuses .." has "$r" 'cloud.badPath'
check "notes.txt still there" test -e "$S/notes.txt"

# the conflict rule (7.2): changed in the cloud and here since it came down: ours is kept beside it
cat "$M/conflict.txt" >/dev/null                # it comes down: rclone keeps what the cloud's object was
sleep 1
echo "changed on the server, longer" > "$S/conflict.txt"
echo "mine" > "$M/conflict.txt"
for i in $(seq 60); do [ "$(cat "$S/conflict.txt")" = mine ] && break; sleep 0.5; done
check "conflict: the cloud's version kept as 'conflict (cloud copy).txt'" test "$(cat "$S/conflict (cloud copy).txt" 2>/dev/null)" = "changed on the server, longer"
check "conflict: ours went up under the name" test "$(cat "$S/conflict.txt")" = mine
r=$(cmd state)
check "conflict: State.conflicts says so" sh -c 'case "$1" in *"\"conflicts\":[{\"path\":"*"conflict.txt\",\"kept\":"*"conflict (cloud copy).txt\""*) exit 0;; esac; exit 1' x "$r"
echo "again mine" > "$M/notes.txt"
for i in $(seq 40); do [ "$(cat "$S/notes.txt")" = "again mine" ] && break; sleep 0.5; done
check "no conflict: a file changed only here goes up under its name" test "$(cat "$S/notes.txt")" = "again mine"
check "N5: and no spurious cloud copy of a file we uploaded before" test ! -e "$S/notes (cloud copy).txt"
echo "changed here" > "$M/notes.txt"
for i in $(seq 40); do [ "$(cat "$S/notes.txt")" = "changed here" ] && break; sleep 0.5; done

# U5: Get Info's message is text, never a server's HTML
r=$(cmd addid "$ID" webdav Work "{\"url\":\"http://127.0.0.1:$PORT\",\"user\":\"dav\",\"pass\":\"nottheone2\"}")
check "an error message carries no HTML" sh -c 'case "$1" in *"<"*) exit 1;; esac; exit 0' x "$r"
r=$(cmd wait '"mounted":true' 30)

# B4 for an existing account: wrong new credentials are reported and the account stays as it was
r=$(cmd addid "$ID" webdav Work "{\"url\":\"http://127.0.0.1:$PORT\",\"user\":\"dav\",\"pass\":\"nottheone\"}")
check "new credentials that don't work: cloud.authFailed" has "$r" 'cloud.authFailed'
r=$(cmd wait '"mounted":true' 30)
check "the account is still there and mounted" has "$r" '"ok"'
check "and still reads with its old password" test "$(cat "$M/notes.txt")" = "changed here"

# B3: Recents and search never walk into a cloud mount, even one whose server doesn't answer
kill -STOP "$DAV"
OUT=$(cd "$B/.." && HOME="$H" timeout 20 "$B/fs-walk" recent 2>&1); rc=$?
check "Recents come back at once with the server frozen" sh -c '[ "$1" = 0 ] && ms=$(echo "$2" | sed -n "s/^hits .* ms //p") && [ -n "$ms" ] && [ "$ms" -lt 3000 ]' x "$rc" "$OUT"
check "and list nothing from ~/Cloud" sh -c 'case "$1" in *"/Cloud/"*) exit 1;; esac; exit 0' x "$OUT"
OUT=$(HOME="$H" timeout 20 "$B/fs-walk" search notes 2>&1); rc=$?
check "search comes back at once with the server frozen" sh -c '[ "$1" = 0 ] && ms=$(echo "$2" | sed -n "s/^hits .* ms //p") && [ -n "$ms" ] && [ "$ms" -lt 3000 ]' x "$rc" "$OUT"
check "and finds nothing inside ~/Cloud" sh -c 'case "$1" in *"/Cloud/"*) exit 1;; esac; exit 0' x "$OUT"
echo "local recent" > "$H/local-recent.txt"
OUT=$(HOME="$H" timeout 20 "$B/fs-walk" recent 2>&1)
check "while a file in the home folder is still found" has "$OUT" "$H/local-recent.txt"
kill -CONT "$DAV"

# B10: the server down (refused): a cold read fails within seconds, and the account says offline
cat "$M/offc.txt" >/dev/null                    # B18: it came down before the server went away
sleep 1
kill "$DAV"; sleep 0.5
echo "mine, offline" > "$M/offc.txt"            # changed here while the server is down: rclone's tries fail
r=$(cmd free "$M/Projects")
t0=$(date +%s%N); timeout 60 head -c 10 "$M/Projects/big.bin" >/dev/null 2>&1; t1=$(date +%s%N)
ms=$(( (t1 - t0) / 1000000 ))
check "a file not on this computer, server down: fails in under 15 s ($ms ms)" test "$ms" -lt 15000
r=$(cmd retry "$ID")
r=$(cmd wait '"state":"offline"' 40)
check "the account says offline" has "$r" '"ok"'
r=$(cmd state)
check "with cloud.unreachable" has "$r" '"error":"cloud.unreachable"'
sleep 12                                        # past rclone's own retry (10 s): it must not have gone up anyway
echo "the server's own edit, while we were offline" > "$S/offc.txt"
"$RC" serve webdav "$S" --addr "127.0.0.1:$PORT" --user dav --pass davpass --dir-cache-time 1s >"$T/dav2.log" 2>&1 &
DAV=$!; sleep 1
r=$(cmd wait '"mounted":true,"state":"ok"' 60)
check "and ok again once the server is back" has "$r" '"ok"'
for i in $(seq 60); do [ "$(cat "$S/offc.txt")" = "mine, offline" ] && break; sleep 0.5; done
check "B18: the server's edit made while we were offline is kept as 'offc (cloud copy).txt'" test "$(cat "$S/offc (cloud copy).txt" 2>/dev/null)" = "the server's own edit, while we were offline"
check "B18: ours went up under the name once the server answered" test "$(cat "$S/offc.txt")" = "mine, offline"
r=$(cmd state)
check "B18: State.conflicts names it" has "$r" 'offc (cloud copy).txt'

# Empty Trash and Measure (17.2 items 4 and 5)
r=$(cmd state)
check "WebDAV: no trash to empty (trashSupported false)" has "$r" '"trashSupported":false'
r=$(cmd trash "$ID")
check "Empty Trash on WebDAV: unsupported" has "$r" 'unsupported'
r=$(cmd measure "$ID")
check "Measure on WebDAV: bytes and count" sh -c 'case "$1" in *"\"bytes\":"[1-9]*"\"count\":"[1-9]*) exit 0;; esac; exit 1' x "$r"
r=$(cmd state)
check "the measure is in about.used, with measuredAt" sh -c 'case "$1" in *"\"about\":{\"used\":"[1-9]*"\"measuredAt\":"*) exit 0;; esac; exit 1' x "$r"

r=$(cmd free "$M/Projects")
r=$(cmd keep "$M/Projects")
for i in $(seq 60); do r=$(cmd status "$M/Projects/big.bin"); has "$r" '"st":"kept"' && break; sleep 0.5; done
check "Keep on This Computer brings it down: kept" has "$r" '"st":"kept"'
# #206: the kept row's own size comes from the VFS cache (lord.fs.du answers 0 on the FUSE mount); measured after the
# keeper's pass and every minute
for i in $(seq 70); do r=$(cmd state); case $r in *'"keptSizes":['[1-9]*) break ;; esac; sleep 1; done
check "#206: keptSizes gives the kept folder's bytes on this computer" sh -c 'case "$1" in *"\"keptSizes\":["[1-9]*) exit 0;; esac; exit 1' x "$r"
r=$(cmd free "$M/Projects")
check "Free Up Space leaves kept files" has "$r" '"reason":"kept"'
echo "made in a kept folder" >"$M/Projects/kept-new.txt"
for i in $(seq 60); do [ "$(cat "$S/Projects/kept-new.txt" 2>/dev/null)" = "made in a kept folder" ] && break; sleep 0.5; done
sleep 8
check "#408: what goes up into a kept folder stays on this computer" test -e "$H/.cache/lordos/cloud/vfs/$ID/Projects/kept-new.txt"
r=$(cmd unkeep "$M/Projects")
# #598: no longer kept, its copies stay until freed; a copy whose record doesn't read (rclone is writing it) isn't freed
VM=$H/.cache/lordos/cloud/vfsMeta/$ID/Projects; VD=$H/.cache/lordos/cloud/vfs/$ID/Projects
check "#598: Stop Keeping alone drops nothing" test -s "$VD/big.bin"
sleep 11                                    # nothing open any more (HANDLE_HOLD_S)
cp "$VM/kept-new.txt" "$T/meta.keep"; : >"$VM/kept-new.txt"
r=$(cmd free "$M/Projects")
check "#598: a copy whose record is being written stays, and is said" sh -c '[ -s "$2" ] && case "$1" in *kept-new.txt*"\"reason\":\"pending\""*) exit 0;; esac; exit 1' x "$r" "$VD/kept-new.txt"
check "#598: the rest is freed" sh -c '[ ! -e "$1" ] && case "$2" in *"\"freed\":0"*) exit 1;; esac; exit 0' x "$VD/big.bin" "$r"
# the same for a while: nobody will finish that record. It is never freed, and Files says why
check "a record being written: the file is going up, no alarm" sh -c 'case "$1" in *"\"st\":\"up\""*) exit 0;; esac; exit 1' x "$(: >"$VM/kept-new.txt"; cmd status "$M/Projects/kept-new.txt")"
touch -d '1 minute ago' "$VM/kept-new.txt"
r=$(cmd status "$M/Projects/kept-new.txt")
check "a record that stays unreadable: the file needs attention, with its reason ($r)" sh -c 'case "$1" in *"\"st\":\"error\""*cloud.recordUnread*) exit 0;; esac; exit 1' x "$r"
r=$(cmd free "$M/Projects")
check "and Free Up Space leaves it and says so" sh -c '[ -s "$2" ] && case "$1" in *kept-new.txt*"\"reason\":\"unread\""*) exit 0;; esac; exit 1' x "$r" "$VD/kept-new.txt"
cat "$T/meta.keep" >"$VM/kept-new.txt"
# #602: Refresh. A file put on the server by somebody else shows in the folder at once, not after rclone's hour
ls "$M/Projects" >/dev/null; echo "from outside" >"$S/Projects/from-outside.txt"
check "#602: something new on the server isn't in the listing yet" sh -c "! ls '$M/Projects' | grep -q from-outside"
L1=$(cmd state | sed -n 's/.*"listed":\([0-9]*\).*/\1/p')
r=$(cmd refresh "$M/Projects")
for i in $(seq 20); do L2=$(cmd state | sed -n 's/.*"listed":\([0-9]*\).*/\1/p'); [ "$L2" != "$L1" ] && break; sleep 0.3; done
check "#602: Refresh: Files is told ($L1 → $L2) and it is there" sh -c "[ '$L2' -gt '$L1' ] && ls '$M/Projects' | grep -q from-outside"
echo again >"$S/Projects/from-outside-2.txt"
r=$(cmd refresh "$M/Projects"); sleep 1.5
L3=$(cmd state | sed -n 's/.*"listed":\([0-9]*\).*/\1/p')
check "#602: again within 5 seconds: Files is told, the server isn't asked" sh -c "[ '$L3' -gt '$L2' ] && ! ls '$M/Projects' | grep -q from-outside-2"

# rclone deletes, as it mounts, a cached file whose record doesn't read: it goes to Recovered Files first (cloud/vfsrescue.c)
WANT=$(cat "$VD/kept-new.txt"); : >"$VM/kept-new.txt"; touch -d '1 minute ago' "$VM/kept-new.txt"
P1=$(rcd_pid)
exec 6<"$M/notes.txt"                       # a file open in the mount: the folder is busy when it is unmounted
r=$(cmd restart)
r=$(cmd wait '"restarts":1' 30)
r2=$(cmd wait '"mounted":true' 30)
P2=$(rcd_pid)
check "Restart: a new rclone, mounted again" sh -c "[ '$r' != '${r#*ok}' ] && [ -n '$P2' ] && [ '$P1' != '$P2' ]"
REC=$(find "$H/Recovered Files" -type f -name kept-new.txt)
check "a file whose record didn't read was saved before the mount" test -n "$WANT" -a "$(cat "$REC" 2>/dev/null)" = "$WANT"
check "and the state says so, for the notice" sh -c 'case "$1" in *"\"recovered\":{\"files\":1,"*"Recovered Files"*) exit 0;; esac; exit 1' x "$(cmd state)"
check "files read after the restart" test "$(cat "$M/notes.txt")" = "changed here"
check "a busy folder was unmounted anyway: one mount there, not two" test "$(grep -c " $M fuse.rclone " /proc/self/mounts)" = 1
exec 6<&-
exec 6<"$M/notes.txt"                       # open again across a crash: the old mount answers ENOTCONN
kill -9 "$P2"
r=$(cmd wait '"restarts":2' 30)
r2=$(cmd wait '"mounted":true' 30)
P3=$(rcd_pid)
check "a crash is restarted by itself" sh -c "[ -n '$P3' ] && [ '$P3' != '$P2' ] && [ '$r' != '${r#*ok}' ]"
check "files read after the crash" test "$(cat "$M/notes.txt")" = "changed here"
check "the dead mount was cleared: one mount there" test "$(grep -c " $M fuse.rclone " /proc/self/mounts)" = 1
exec 6<&-

# a locked keyring (as after an automatic login): the account says so while rclone runs, and connects when it opens
r=$(cmd lock)
r=$(cmd restart)
r=$(cmd wait '"state":"locked"' 30)
check "keyring locked: the account says locked" has "$r" '"ok"'
r=$(cmd state)
check "with the keyring's error, not the service's" sh -c 'case "$1" in *"\"running\":true"*"\"error\":\"cloud.keyringLocked\""*) exit 0;; esac; exit 1' x "$r"
r=$(cmd measure "$ID")
check "an action on it says the keyring is locked" has "$r" 'cloud.keyringLocked'
r=$(cmd delete "$M/notes.txt")
check "delete on it says the keyring is locked (nothing removed)" sh -c 'case "$1" in *cloud.keyringLocked*) [ -e "$2" ] && exit 0;; esac; exit 1' x "$r" "$S/notes.txt"
r=$(cmd unlock)
r=$(cmd retry all)
r=$(cmd wait '"mounted":true' 30)
check "unlocked and retried: connected without a restart" has "$r" '"ok"'
check "files read after unlocking" test "$(cat "$M/notes.txt")" = "changed here"
check "still no TCP listener" sh -c "! ss -ltnpH 2>/dev/null | grep -q 'pid=$P3,'"

exec 6<"$M/notes.txt"                       # renamed while a file is open there: the old folder is busy
r=$(cmd rename "$ID" Office)
r=$(cmd wait '"name":"Office"' 20)
r2=$(cmd wait '"mounted":true' 20)
sleep 1
check "rename: mounted at ~/Cloud/Office" grep -q " $H/Cloud/Office fuse.rclone " /proc/self/mounts
check "rename: the old folder unmounted and gone, even busy" sh -c "! grep -q ' $M fuse.rclone ' /proc/self/mounts && [ ! -e '$M' ]"
exec 6<&-
M=$H/Cloud/Office

# U7: rclone crashing again and again: every account says the service is down, and Restart brings it back
for i in 1 2 3 4 5 6; do
    p=$(rcd_pid); [ -n "$p" ] && kill -9 "$p"
    for k in $(seq 40); do q=$(rcd_pid); [ -n "$q" ] && [ "$q" != "$p" ] && break; sleep 0.25; done
done
r=$(cmd wait '"running":false,' 30)
r=$(cmd state)
check "after crashes: the service is down with its error (cloud.crashed or startFailed)" sh -c 'case "$1" in *"\"running\":false"*"\"error\":\"cloud.crashed\""*|*"\"running\":false"*"\"error\":\"cloud.startFailed\""*) exit 0;; esac; exit 1' x "$r"
check "and the account is in error with the service's error, not syncing" sh -c 'case "$1" in *"\"accounts\":[{"*"\"state\":\"error\","*"\"error\":\"cloud.crashed\""*|*"\"accounts\":[{"*"\"state\":\"error\","*"\"error\":\"cloud.startFailed\""*) exit 0;; esac; exit 1' x "$r"
r=$(cmd restart)
r=$(cmd wait '"mounted":true,"state":"ok"' 40)
check "Restart after the crashes: mounted again" has "$r" '"ok"'

# a new session: the account comes back from accounts.json; the same kind and name, in any case, is still that account
exec 6<"$M/notes.txt"                       # B11: a file still open when the session ends
r=$(cmd quit)
exec 3>&- 4<&-
wait "$HP" 2>/dev/null
check "no mark after a session with a file open" test ! -e "$H/.cache/lordos/cloud/ended/$ID"
check "rclone ended with the first session" test -z "$(rcd_pid)"
check "logout: no cloud mount left behind, even busy (B11)" sh -c "! grep -q ' $H/Cloud/' /proc/self/mounts"
exec 6<&-
start_harness
r=$(cmd wait '"mounted":true' 30)
check "next session: the renamed account mounted again" has "$r" '"ok"'
# a good end is marked, so the next mount needn't compare every copy with its record (cloud/vfsrescue.h); not with a file left open
EM=$H/.cache/lordos/cloud/ended/$ID
check "nor while it is mounted" test ! -e "$EM"
r=$(cmd quit)
exec 3>&- 4<&-
wait "$HP" 2>/dev/null
check "rclone ended by itself: marked" test -e "$EM"
start_harness
r=$(cmd wait '"mounted":true' 30)
check "mounted again: the mark goes" sh -c "[ ! -e '$EM' ] && [ '$r' != '${r#*ok}' ]"
# (no providers() first: add asks rclone for the list itself)
r=$(cmd add webdav office "{\"url\":\"http://127.0.0.1:$PORT\",\"user\":\"dav\",\"pass\":\"davpass\"}")
check "after a rename and a new session: same kind, other case updates it (no nameTaken)" has "$r" "\"id\":\"$ID\""
r=$(cmd wait '"mounted":true' 30)
r=$(cmd addid "$ID" webdav AnyName "{\"url\":\"http://127.0.0.1:$PORT\",\"user\":\"dav\",\"pass\":\"davpass\"}")
check "new settings by the account's id, whatever the name" has "$r" "\"id\":\"$ID\""
r=$(cmd wait '"mounted":true' 30)
r=$(cmd add s3 OFFICE '{}')
check "another kind with that name is still refused" has "$r" 'cloud.nameTaken'
r=$(cmd addid c00000000 webdav X '{}')
check "an unknown account id is refused" has "$r" 'cloud.notFound'
r=$(cmd state)
check "still one account, still named Office" sh -c 'case "$1" in *"\"id\":\"c"*"\"id\":\"c"*) exit 1;; *"\"name\":\"Office\""*) exit 0;; esac; exit 1' x "$r"
check "files read in the new session" test "$(cat "$M/notes.txt")" = "changed here"

# N2: search inside a cloud folder, off the interface's thread
r=$(cmd search "$M" notes)
check "search in a cloud folder finds notes.txt" has "$r" "\"path\":\"$M/notes.txt\""
check "and says it was complete" has "$r" '"complete":true'
r=$(cmd search "$H/outside" notes)
check "search outside ~/Cloud is refused" has "$r" 'cloud.badPath'

# B7: rename and move inside a cloud mount (FUSE takes no RENAME_NOREPLACE)
r=$("$B/fs-walk" rename "$M/notes.txt" "$M/notes-moved.txt")
check "rename in the mount: done" test "$r" = ok
for i in $(seq 40); do [ -e "$S/notes-moved.txt" ] && break; sleep 0.5; done
check "the rename reached the server" sh -c "[ -e '$S/notes-moved.txt' ] && [ ! -e '$S/notes.txt' ]"
r=$("$B/fs-walk" rename "$M/notes-moved.txt" "$M/Projects/notes.txt")
check "move into a folder in the mount: done" test "$r" = ok
echo other > "$M/clash.txt"
r=$("$B/fs-walk" rename "$M/Projects/notes.txt" "$M/clash.txt")
check "rename onto an existing name is refused (fs.exists), nothing replaced" sh -c '[ "$1" = fs.exists ] && [ "$(cat "$2")" = other ]' x "$r" "$M/clash.txt"
r=$("$B/fs-walk" rename "$M/Projects/notes.txt" "$M/notes.txt")

# B9: an SFTP server's host key is shown before the account is made, kept, and checked
ssh-keygen -q -t ed25519 -N "" -f "$T/hk1" && ssh-keygen -q -t ed25519 -N "" -f "$T/hk2"
mkdir -p "$T/sftp"; echo s > "$T/sftp/s.txt"
SP=$(python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1])')
"$RC" serve sftp "$T/sftp" --addr "127.0.0.1:$SP" --user su --pass spass --key "$T/hk1" >"$T/sftp.log" 2>&1 &
SFTP=$!; EXTRA="$SFTP"; sleep 1.5
r=$(cmd add sftp Box "{\"host\":\"127.0.0.1\",\"port\":\"$SP\",\"user\":\"su\",\"pass\":\"spass\"}")
check "SFTP: the host key is asked about first (question kind hostKey)" sh -c 'case "$1" in *"\"kind\":\"hostKey\""*"\"fingerprint\":\"ED25519 SHA256:"*) exit 0;; esac; exit 1' x "$r"
want=$(ssh-keygen -lf "$T/hk1.pub" | cut -d" " -f2)
check "the fingerprint shown is the server's key" has "$r" "$want"
QS=$(printf '%s' "$r" | sed -n 's/.*"state":"\([^"]*\)".*/\1/p')
r=$(cmd answer "$QS" trust)
SID=$(printf '%s' "$r" | sed -n 's/.*"id":"\([a-z0-9]*\)".*/\1/p')
check "trusted: the account is made" test -n "$SID"
check "its known_hosts is ours, 0600" test "$(stat -c %a "$H/.config/lordos/cloud/known_hosts/$SID" 2>/dev/null)" = 600
r=$(cmd wait '"name":"Box"' 10)
r=$(cmd wait '"mounted":true' 30)
check "SFTP files read" test "$(cat "$H/Cloud/Box/s.txt" 2>/dev/null)" = s
check "rclone checks the host key (no 'No host key validation' in its log)" sh -c "! grep -q 'No host key validation' '$H/.cache/lordos/cloud.log'"
# N1: a second account on the same server takes the key the first one trusts, without asking
r=$(cmd add sftp Box3 "{\"host\":\"127.0.0.1\",\"port\":\"$SP\",\"user\":\"su\",\"pass\":\"spass\"}")
B3ID=$(printf '%s' "$r" | sed -n 's/.*"id":"\([a-z0-9]*\)".*/\1/p')
check "another account on the same server: no question, the known key used" test -n "$B3ID"
# B15: Sign In Again with only the password: the kept host, port and user are used
r=$(cmd addid "$SID" sftp Box '{"pass":"spass"}')
check "update with only the password: done (no cloud.badAddress)" has "$r" "\"id\":\"$SID\""
r=$(cmd wait '"name":"Box"' 10)
r=$(cmd wait '"mounted":true' 30)
kill "$SFTP"; sleep 0.5
"$RC" serve sftp "$T/sftp" --addr "127.0.0.1:$SP" --user su --pass spass --key "$T/hk2" >"$T/sftp2.log" 2>&1 &
SFTP=$!; EXTRA="$SFTP"; sleep 1.5
new=$(ssh-keygen -lf "$T/hk2.pub" | cut -d" " -f2)
r=$(cmd add sftp Box4 "{\"host\":\"127.0.0.1\",\"port\":\"$SP\",\"user\":\"su\",\"pass\":\"spass\"}")
check "a new account whose server's key differs from another account's: asked, with a warning" sh -c 'case "$1" in *"\"kind\":\"hostKey\""*"\"warning\":\"cloud.hostKeyOther\""*) exit 0;; esac; exit 1' x "$r"
QS=$(printf '%s' "$r" | sed -n 's/.*"state":"\([^"]*\)".*/\1/p')
r=$(cmd answer "$QS" refuse)
check "refusing the key: cloud.notTrusted, no account" sh -c 'case "$1" in *cloud.notTrusted*) case "$2" in *Box4*) exit 1;; esac; exit 0;; esac; exit 1' x "$r" "$(cmd state)"
r=$(cmd addid "$SID" sftp Box '{"pass":"spass"}')
check "the owner's update after the key changed: a hostKeyChanged question with both fingerprints" sh -c 'case "$1" in *"\"kind\":\"hostKeyChanged\""*"\"old\":"*"$2"*"\"new\":"*"$3"*) exit 0;; esac; exit 1' x "$r" "$want" "$new"
QS=$(printf '%s' "$r" | sed -n 's/.*"state":"\([^"]*\)".*/\1/p')
r=$(cmd answer "$QS" trust)
check "trusting the new key: the account works again" has "$r" "\"id\":\"$SID\""
check "the kept key is the new one now" sh -c "ssh-keygen -lf '$H/.config/lordos/cloud/known_hosts/$SID' | grep -q '$new' && ! ssh-keygen -lf '$H/.config/lordos/cloud/known_hosts/$SID' | grep -q '$want'"
check "State: an SFTP account carries its server (host, port)" sh -c 'case "$1" in *"\"name\":\"Box\""*"\"host\":\"127.0.0.1\",\"port\":$2,"*) exit 0;; esac; exit 1' x "$(cmd state)" "$SP"
check "N4: the other account on that server got the new key too" sh -c "ssh-keygen -lf '$H/.config/lordos/cloud/known_hosts/$B3ID' | grep -q '$new'"
r=$(cmd wait '"name":"Box3","kind":"sftp"' 10)
for i in $(seq 40); do st=$(cmd state); case "$st" in *'"name":"Box3"'*'"mounted":true'*) break;; esac; sleep 0.5; done
check "N4: and works again without being asked" test -e "$H/Cloud/Box3/s.txt"
r=$(cmd remove "$B3ID")
r=$(cmd wait '"mounted":true' 30)
r=$(cmd remove "$SID")
kill "$SFTP"

# B18 on other kinds: the server really stopped (its sessions too), an edit on each side, the server back
newport() { python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1])'; }
offc_case() {   # KIND NAME DIR FILE(rel) START-COMMAND FIELDS
    ock=$1 ocn=$2 ocd=$3 ocf=$4 ocstart=$5 ocfields=$6   # (check() uses n)
    sh -c "$ocstart" & OP_PID=$!; EXTRA="$OP_PID"; sleep 1.5
    r=$(cmd add "$ock" "$ocn" "$ocfields")
    case "$r" in *'"question"'*) QS=$(printf '%s' "$r" | sed -n 's/.*"state":"\([^"]*\)".*/\1/p'); r=$(cmd answer "$QS" trust) ;; esac
    ocid=$(printf '%s' "$r" | sed -n 's/.*"id":"\([a-z0-9]*\)".*/\1/p')
    check "B18 $ock: added" test -n "$ocid"
    r=$(cmd wait "\"name\":\"$ocn\"" 10)
    for i in $(seq 60); do [ -e "$H/Cloud/$ocn/$ocf" ] && break; sleep 0.5; done
    cat "$H/Cloud/$ocn/$ocf" >/dev/null 2>&1; sleep 1
    pkill -P "$OP_PID" 2>/dev/null; kill "$OP_PID" 2>/dev/null; sleep 0.5
    echo "mine, offline" > "$H/Cloud/$ocn/$ocf"
    sleep 12
    echo "the server's own edit, while we were offline" > "$ocd/$ocf"
    sh -c "$ocstart" & OP_PID=$!; EXTRA="$OP_PID"; sleep 1.5
    r=$(cmd retry "$ocid")
    for i in $(seq 120); do [ "$(cat "$ocd/$ocf")" = "mine, offline" ] && break; sleep 0.5; done
    base=${ocf%.*}; ext=${ocf##*.}
    check "B18 $ock: the server's offline edit kept as a cloud copy" test "$(cat "$ocd/$base (cloud copy).$ext" 2>/dev/null)" = "the server's own edit, while we were offline"
    check "B18 $ock: ours went up under the name" test "$(cat "$ocd/$ocf")" = "mine, offline"
    for i in $(seq 60); do case "$(cmd state)" in *"\"name\":\"$ocn\""*'"up":{"files":0'*) break;; esac; sleep 0.5; done
    check "B18 $ock: nothing left waiting to go up" sh -c 'case "$1" in *"\"name\":\"$2\""*"\"up\":{\"files\":0"*) exit 0;; esac; exit 1' x "$(cmd state)" "$ocn"
    r=$(cmd remove "$ocid")
    pkill -P "$OP_PID" 2>/dev/null; kill "$OP_PID" 2>/dev/null; EXTRA=""
    for i in $(seq 60); do case "$(cmd state)" in *"\"name\":\"$ocn\""*) sleep 0.5;; *) break;; esac; done
    check "B18 $ock: removed afterwards ($ocid)" sh -c 'case "$1" in *"\"name\":\"$2\""*) exit 1;; esac; exit 0' x "$(cmd state)" "$ocn"
}
mkdir -p "$T/o-sftp" "$T/o-ftp" "$T/o-s3/bucket1"
echo "offline original" > "$T/o-sftp/offc.txt"; echo "offline original" > "$T/o-ftp/offc.txt"; echo "offline original" > "$T/o-s3/bucket1/offc.txt"
P1=$(newport); P2=$(newport); P3=$(newport)
offc_case sftp OffSftp "$T/o-sftp" offc.txt "exec '$RC' serve sftp '$T/o-sftp' --addr 127.0.0.1:$P1 --user ou --pass opass --key '$T/hk1' --dir-cache-time 1s >>'$T/o.log' 2>&1" "{\"host\":\"127.0.0.1\",\"port\":\"$P1\",\"user\":\"ou\",\"pass\":\"opass\"}"
offc_case ftp OffFtp "$T/o-ftp" offc.txt "exec '$RC' serve ftp '$T/o-ftp' --addr 127.0.0.1:$P2 --user ou --pass opass --dir-cache-time 1s >>'$T/o.log' 2>&1" "{\"host\":\"127.0.0.1\",\"port\":\"$P2\",\"user\":\"ou\",\"pass\":\"opass\"}"
offc_case s3 OffS3 "$T/o-s3" bucket1/offc.txt "exec '$RC' serve s3 '$T/o-s3' --addr 127.0.0.1:$P3 --auth-key checkkey,checksecret --dir-cache-time 1s >>'$T/o.log' 2>&1" "{\"provider\":\"Rclone\",\"endpoint\":\"http://127.0.0.1:$P3\",\"access_key_id\":\"checkkey\",\"secret_access_key\":\"checksecret\"}"

# B6: a certificate the system doesn't trust is shown, and trusted for that account alone
openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -keyout "$T/k1.pem" -out "$T/c1.pem" -days 2 -subj /CN=127.0.0.1 -addext subjectAltName=IP:127.0.0.1 2>/dev/null
openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -keyout "$T/k2.pem" -out "$T/c2.pem" -days 2 -subj /CN=127.0.0.1 -addext subjectAltName=IP:127.0.0.1 2>/dev/null
mkdir -p "$T/tls"; echo t > "$T/tls/t.txt"
TP=$(python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1])')
"$RC" serve webdav "$T/tls" --addr "127.0.0.1:$TP" --cert "$T/c1.pem" --key "$T/k1.pem" --user tu --pass tpass >"$T/tls.log" 2>&1 &
TLS=$!; EXTRA="$TLS"; sleep 1.5
r=$(cmd add webdav Secure "{\"url\":\"https://127.0.0.1:$TP\",\"user\":\"tu\",\"pass\":\"tpass\"}")
check "https with a self-signed certificate: a certificate question" sh -c 'case "$1" in *"\"kind\":\"certificate\""*"\"fingerprint\":"*"\"subject\":"*"\"issuer\":"*) exit 0;; esac; exit 1' x "$r"
QS=$(printf '%s' "$r" | sed -n 's/.*"state":"\([^"]*\)".*/\1/p')
r=$(cmd answer "$QS" trust)
TID=$(printf '%s' "$r" | sed -n 's/.*"id":"\([a-z0-9]*\)".*/\1/p')
check "trusted: the account is made" test -n "$TID"
check "its certificate is kept for it, 0600" test "$(stat -c %a "$H/.config/lordos/cloud/certs/$TID.pem" 2>/dev/null)" = 600
r=$(cmd wait '"name":"Secure"' 10)
r=$(cmd wait '"mounted":true' 30)
check "files read over https with that certificate" test "$(cat "$H/Cloud/Secure/t.txt" 2>/dev/null)" = t
check "no_check_certificate is never used" sh -c "! grep -rq no_check_certificate '$H/.config/lordos/cloud'"
r=$(cmd add webdav Secure2 "{\"url\":\"https://127.0.0.1:$TP\",\"user\":\"tu\",\"pass\":\"tpass\"}")
check "the same certificate isn't trusted for another account" has "$r" '"kind":"certificate"'
QS=$(printf '%s' "$r" | sed -n 's/.*"state":"\([^"]*\)".*/\1/p')
r=$(cmd answer "$QS" refuse)
# the account's state follows what its listing says: the server now wants another password
kill "$TLS"; sleep 0.5
"$RC" serve webdav "$T/tls" --addr "127.0.0.1:$TP" --cert "$T/c1.pem" --key "$T/k1.pem" --user tu --pass changed >"$T/tls2.log" 2>&1 &
TLS=$!; EXTRA="$TLS"; sleep 1.5
r=$(cmd retry "$TID")
r=$(cmd wait '"error":"cloud.authFailed"' 30)
check "a mounted account whose listing fails says so (cloud.authFailed)" has "$r" '"ok"'
kill "$TLS"; sleep 0.5
"$RC" serve webdav "$T/tls" --addr "127.0.0.1:$TP" --cert "$T/c2.pem" --key "$T/k2.pem" --user tu --pass tpass >"$T/tls3.log" 2>&1 &
TLS=$!; EXTRA="$TLS"; sleep 1.5
r=$(cmd addid "$TID" webdav Secure "{\"url\":\"https://127.0.0.1:$TP\",\"user\":\"tu\",\"pass\":\"tpass\"}")
check "a changed certificate is refused with both fingerprints" sh -c 'case "$1" in *"\"error\":\"cloud.certChanged\""*"\"old\":"*"\"new\":"*) exit 0;; esac; exit 1' x "$r"
r=$(cmd remove "$TID")
kill "$TLS"

# B8 and S3: links can't be withdrawn, and CleanUp is not a trash
mkdir -p "$T/s3/bucket1"; echo o > "$T/s3/bucket1/o.txt"
OP=$(python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1])')
"$RC" serve s3 "$T/s3" --addr "127.0.0.1:$OP" --auth-key checkkey,checksecret >"$T/s3.log" 2>&1 &
S3S=$!; EXTRA="$S3S"; sleep 1.5
r=$(cmd add s3 Bucket "{\"provider\":\"Rclone\",\"endpoint\":\"http://127.0.0.1:$OP\",\"access_key_id\":\"checkkey\",\"secret_access_key\":\"checksecret\"}")
OID=$(printf '%s' "$r" | sed -n 's/.*"id":"\([a-z0-9]*\)".*/\1/p')
check "S3 (rclone serve s3): added" test -n "$OID"
r=$(cmd add s3 BadKey "{\"provider\":\"Rclone\",\"endpoint\":\"http://127.0.0.1:$OP\",\"access_key_id\":\"ak\",\"secret_access_key\":\"wrong\"}")
check "S3 with a wrong secret: cloud.authFailed" has "$r" 'cloud.authFailed'
r=$(cmd wait '"name":"Bucket"' 10)
r=$(cmd wait '"mounted":true' 30)
r=$(cmd state)
check "S3: trashSupported is false" sh -c 'echo "$1" | grep -q "\"name\":\"Bucket\".*\"trashSupported\":false"' x "$r"
check "State: an S3 account carries its endpoint's host and port" sh -c 'echo "$1" | grep -q "\"host\":\"127.0.0.1\",\"port\":$2,"' x "$r" "$OP"
check "State: a WebDAV account carries its URL's host and port" sh -c 'echo "$1" | grep -q "\"host\":\"127.0.0.1\",\"port\":$2,"' x "$r" "$PORT"
r=$(cmd unlink "$H/Cloud/Bucket/bucket1/o.txt")
check "Stop Sharing on S3: cloud.cantRevoke" has "$r" '"error":"cloud.cantRevoke"'
r=$(cmd remove "$OID")
kill "$S3S"; EXTRA=""

r=$(cmd remove "$ID")
check "remove" has "$r" '"ok"'
r=$(cmd wait '"accounts":[]' 20)
check "the account is gone" has "$r" '"ok"'
sleep 1
check "unmounted, the folder removed" sh -c "! grep -q ' $H/Cloud/' /proc/self/mounts && [ ! -e '$H/Cloud/Office' ]"
check "its cache removed" sh -c "[ ! -e '$H/.cache/lordos/cloud/vfs/$ID' ] && [ ! -e '$H/.cache/lordos/cloud/vfsMeta/$ID' ]"
r=$(cmd secret "$ID")
check "its keyring item removed" test "$r" = "null"
check "nothing left in rclone.conf" sh -c "! grep -q '\\[$ID\\]' '$H/.config/lordos/cloud/rclone.conf'"
check "the server still has every file (nothing deleted in the cloud)" sh -c "[ -e '$S/Projects/big.bin' ] && [ -e '$S/notes.txt' ] && [ -e '$S/paused.txt' ]"
check "rclone's log in ~/.cache/lordos/cloud.log" test -e "$H/.cache/lordos/cloud.log"
r=$(cmd quit)
sleep 1
check "rclone ends with the session" test -z "$(rcd_pid)"

echo "== cloud integration: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
