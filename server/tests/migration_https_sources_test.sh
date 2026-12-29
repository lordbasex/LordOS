#!/bin/sh
# migration_https_sources_test.sh — packaging/migrations/021-0.8.10.6-https-sources.sh on made-up systems, and the sources the
# images ship (tools/iso/apt-sources.sh), GitHub #637. Only the exact files LordOS wrote change, only when HTTPS answers,
# never with a proxy, and the old one is kept. No network is used. Run from server/.
M=../packaging/migrations/021-0.8.10.6-https-sources.sh
# a folder of the build tree, its files written over at every run: nothing to remove afterwards
T=$PWD/build/migration-021
ok=0; bad=0
check() { if [ "$2" = "$3" ]; then ok=$((ok + 1)); else bad=$((bad + 1)); echo "FAIL $1: wanted [$3], got [$2]"; fi; }
ALL="https://deb.debian.org/debian/dists/trixie/InRelease https://deb.debian.org/debian/dists/trixie-updates/InRelease https://security.debian.org/debian-security/dists/trixie-security/InRelease https://archive.raspberrypi.com/debian/dists/trixie/InRelease"
C="main contrib non-free non-free-firmware"
LIST="deb http://deb.debian.org/debian trixie $C
deb http://deb.debian.org/debian trixie-updates $C
deb http://security.debian.org/debian-security trixie-security $C"
RPI="deb [signed-by=/etc/apt/keyrings/raspberrypi.pgp] http://archive.raspberrypi.com/debian trixie main"
https() { printf '%s\n' "$1" | sed 's#http://#https://#'; }
# a system: <name> <sources.list> [<raspberrypi.list>]
system() {
    R=$T/$1; S=$R/etc/apt/sources.list; P=$R/etc/apt/sources.list.d/raspberrypi.list; K=$R/var/lib/lordos/sources-http
    mkdir -p "$R/etc/apt/sources.list.d" "$R/var/lib/lordos"
    rm -f "$S" "$P" "$K/sources.list" "$K/raspberrypi.list" "$R/etc/environment"
    printf '%s\n' "$2" > "$S"
    [ -z "${3:-}" ] || printf '%s\n' "$3" > "$P"
}
OLD=0.8.10.5; ANSWERS=$ALL; CONF=
mig() { env -u http_proxy -u https_proxy -u HTTPS_PROXY -u all_proxy ${PROXY:+"$PROXY"} LORDOS_OLD_VERSION="$OLD" LORDOS_MIGRATION_ROOT="$R" LORDOS_MIGRATION_ANSWERS="$ANSWERS" LORDOS_MIGRATION_APTCONF="$CONF" sh -eu "$M" > "$T/log" 2>&1; RC=$?; }
stays() { mig; check "$1: finishes" "$RC" 0; check "$1: stays as it is" "$(cat "$S")" "$2"; check "$1: no copy" "$(ls "$K" 2>/dev/null)" ""; }
mkdir -p "$T"

system pc "$LIST"; mig
check "a PC: finishes" "$RC" 0
check "a PC: over HTTPS" "$(cat "$S")" "$(https "$LIST")"
check "a PC: the old file is kept" "$(cat "$K/sources.list")" "$LIST"
check "a PC: readable by apt's user" "$(stat -c %a "$S")" 644
check "a PC: nothing half written" "$(ls "$R/etc/apt")" "sources.list
sources.list.d"
mig; check "again: nothing said, nothing changed" "$RC $(cat "$T/log") $(cat "$S")" "0  $(https "$LIST")"
check "again: the kept file is still the first one" "$(cat "$K/sources.list")" "$LIST"

system pi "$LIST" "$RPI"; mig
check "a Raspberry Pi: Debian's" "$(cat "$S")" "$(https "$LIST")"
check "a Raspberry Pi: its own" "$(cat "$P")" "$(https "$RPI")"
check "a Raspberry Pi: both kept" "$(ls "$K")" "raspberrypi.list
sources.list"
ASC=$(printf '%s' "$RPI" | sed 's/\.pgp/.asc/'); system pi-asc "$LIST" "$ASC"; mig
check "an early Raspberry Pi image: its key stays the same" "$(cat "$P")" "$(https "$ASC")"
ANSWERS=${ALL% *}; system pi-half "$LIST" "$RPI"; mig
check "Raspberry Pi's server doesn't answer: only that file stays" "$(cat "$S")|$(cat "$P")" "$(https "$LIST")|$RPI"
ANSWERS=$ALL

# what isn't, whole, LordOS's own file
m() { system "own-$1" "$2"; stays "$1" "$2"; }
m mirror "$(printf '%s\n' "$LIST" | sed 's#deb.debian.org#ftp.us.debian.org#')"
m cacher "$(printf '%s\n' "$LIST" | sed 's#http://deb#http://192.168.1.5:3142/deb#')"
m one-mirror "$(printf '%s\n' "$LIST" | sed '2s#deb.debian.org#mirror.example#')"
m commented "$(printf '%s\n' "$LIST" | sed '2s/^/# /')"
m added "$LIST
deb http://deb.debian.org/debian trixie-backports main"
m comment-added "# mine
$LIST"
m removed "$(printf '%s\n' "$LIST" | sed 2d)"
m fewer-components "$(printf '%s\n' "$LIST" | sed 's/ contrib non-free / /')"
m options "$(printf '%s\n' "$LIST" | sed '1s/^deb /deb [arch=amd64] /')"
m debian-installer "$(printf '%s\n' "$LIST" | sed 's#debian trixie#debian/ trixie#')"
m other-suite "$(printf '%s\n' "$LIST" | sed 's/trixie/stable/g')"
m https-already "$(https "$LIST")"
m empty ""
system own-link "$LIST"; mv "$S" "$R/etc/apt/mine"; ln -s mine "$S"; mig
check "a link: stays a link, its file untouched" "$(readlink "$S") $(cat "$S")" "mine $LIST"
rm -f "$S" "$R/etc/apt/mine"; mig; check "no sources.list at all" "$RC $(ls "$R/etc/apt")" "0 sources.list.d"

# HTTPS doesn't answer: no network, a wrong clock, a network in between; one list missing is enough
system net "$LIST"
ANSWERS=; stays "no answer" "$LIST"
ANSWERS=${ALL#* }; stays "one list doesn't answer" "$LIST"
ANSWERS=$ALL

# apt through a proxy or a cache
for line in 'Acquire::http::Proxy "http://10.0.0.2:3142";' 'Acquire::http::Proxy::deb.debian.org "http://cache:3142";' 'Acquire::https::Proxy "http://10.0.0.2:3128";' 'Acquire::http::Proxy-Auto-Detect "/usr/bin/auto-apt-proxy";' 'Acquire::http::ProxyAutoDetect "/usr/bin/auto-apt-proxy";'; do
    system proxy "$LIST"; CONF=$T/aptconf; printf '%s\n' 'APT "";' "$line" > "$CONF"; stays "proxy $line" "$LIST"
done
printf '%s\n' 'Acquire::http::Proxy "";' 'Acquire::http::Pipeline-Depth "5";' > "$CONF"
system noproxy "$LIST"; mig; check "an empty proxy is no proxy" "$(cat "$S")" "$(https "$LIST")"
CONF=
system envfile "$LIST"; echo 'http_proxy="http://10.0.0.2:3128"' > "$R/etc/environment"; stays "a proxy in /etc/environment" "$LIST"
system env "$LIST"; PROXY=http_proxy=http://10.0.0.2:3128; stays "a proxy in the environment" "$LIST"; PROXY=

# apt with TLS settings of its own: apt would say yes with them and LordOS's own engine, which doesn't read them, would refuse
for line in 'Acquire::https::CaInfo "/etc/ssl/mine.pem";' 'Acquire::https::CAPath "/etc/ssl/mine";' 'Acquire::https::Verify-Peer "false";' 'Acquire::https::deb.debian.org::Verify-Peer "false";' 'Acquire::https::Verify-Host "false";' 'Acquire::https::SslCert "/etc/ssl/me.pem";'; do
    system tls "$LIST"; CONF=$T/aptconf; printf '%s\n' 'APT "";' "$line" > "$CONF"; stays "apt's own TLS: $line" "$LIST"
done
printf '%s\n' 'Acquire::https::CaInfo "";' 'Acquire::https::Timeout "30";' > "$CONF"
system notls "$LIST"; mig; check "an empty TLS setting is no setting" "$(cat "$S")" "$(https "$LIST")"
CONF=

# a power cut just after: both files are on the disk before the new one takes the old one's place
B=$T/bin; mkdir -p "$B"
printf '%s\n' '#!/bin/sh' 'for x; do [ -s "$x" ] && echo "${x##*/}" >> "$SYNCED"; done' 'grep -q http:// "$SOURCES" && echo "before the change" >> "$SYNCED"' 'exit ${SYNC_RC:-0}' > "$B/sync"; chmod 755 "$B/sync"
system sync "$LIST"; : > "$T/synced"
P0=$PATH; PATH=$B:$PATH; export PATH SYNCED="$T/synced" SOURCES="$S"; mig
check "written to the disk before the change" "$(cat "$T/synced")" "sources.list
sources.list.dpkg-new
before the change"
check "and then changed" "$RC $(cat "$S")" "0 $(https "$LIST")"
system syncfail "$LIST"; SOURCES=$S; SYNC_RC=1; export SYNC_RC; mig; unset SYNC_RC; PATH=$P0
check "the disk refuses: finishes, the file whole, nothing half written" "$RC $(cat "$S") $(ls "$R/etc/apt")" "0 $LIST sources.list
sources.list.d"

# what is half written can't be taken away (a folder of that name): the package is still configured
system folder "$LIST"; mkdir -p "$S.dpkg-new"; mig
check "a folder in the new file's place: finishes, file whole" "$RC $(cat "$S")" "0 $LIST"

# a new install: LordOS wrote nothing before; an administrator's file on plain Debian is not its business
system new "$LIST"; OLD=; stays "a new install" "$LIST"; OLD=0.8.10.5
# it can't be written: said, and the package is still configured
if [ "$(id -u)" != 0 ]; then
    system readonly "$LIST"; chmod 555 "$R/etc/apt"; mig; chmod 755 "$R/etc/apt"
    check "a folder that can't be written: finishes, file whole" "$RC $(cat "$S")" "0 $LIST"
fi

# ---- the sources the images ship ----
. ../tools/iso/apt-sources.sh
I=$T/image; mkdir -p "$I/etc/apt/sources.list.d" "$I/etc/ssl/certs"; rm -f "$I/etc/ssl/certs/ca-certificates.crt"
printf 'before\n' > "$I/etc/apt/sources.list"
write_sources "$I" trixie $C 2>/dev/null; check "an image without ca-certificates: refused" "$? $(cat "$I/etc/apt/sources.list")" "1 before"
echo x > "$I/etc/ssl/certs/ca-certificates.crt"
write_sources "$I" trixie $C; write_rpi_source "$I" trixie
check "a new image ships what the migration writes" "$(cat "$I/etc/apt/sources.list")" "$(https "$LIST")"
check "a new Raspberry Pi image too" "$(cat "$I/etc/apt/sources.list.d/raspberrypi.list")" "$(https "$RPI")"
# each builder writes them after its last apt-get install, and its own mirror never stays in the image
for b in ../tools/iso/build.sh ../tools/rpi/build-img.sh; do
    last=$(grep -n 'apt-get \(install\|update\)' "$b" | tail -1 | cut -d: -f1); w=$(grep -n '^write_sources "\$CH"' "$b" | cut -d: -f1)
    check "$b: the image's sources after its last package" "$([ -n "$w" ] && [ "$w" -gt "$last" ] && echo yes)" yes
done
check "the Raspberry Pi's own source too" "$(grep -c '^write_rpi_source "\$CH"' ../tools/rpi/build-img.sh)" 1
echo "migration-021-test: $ok ok, $bad failed"
[ "$bad" = 0 ]
