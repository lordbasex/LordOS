# 0.8.10.6: Debian's package sources over HTTPS on systems installed before it (GitHub #637; docs/UPDATES.md "Debian's
# sources over HTTPS"). The images wrote them as http://: the signatures protect what is installed, but anyone on the
# network could read which packages a computer downloads. A new image ships them as https:// (tools/iso/apt-sources.sh).
# Only a file that is, whole, what LordOS wrote is changed:
#   /etc/apt/sources.list                       the PC ISO's and the Raspberry Pi image's three Debian lines
#   /etc/apt/sources.list.d/raspberrypi.list    the Raspberry Pi image's line (its key was .asc once, .pgp later)
# A mirror, a line added, taken out or commented, a link, apt's newer format or a file from Debian's own installer: left
# as it is. So is every file when apt has a proxy or a cache set up (it may not pass HTTPS on), or TLS settings of its own (LordOS's
# package engine doesn't read them, so it could refuse what apt accepts). A file is changed only if
# every list it names answers now over HTTPS, asked with apt's own downloader, certificate included: with no network, a
# clock that is wrong or a network that blocks it, nothing changes and plain HTTP goes on working. The old file is kept in
# /var/lib/lordos/sources-http. Running it again changes nothing, and it never fails the package's configuration.
# Tests only (server/tests/migration_https_sources_test.sh): LORDOS_MIGRATION_ROOT, the folder of a made-up system;
# LORDOS_MIGRATION_ANSWERS, the addresses that answer; LORDOS_MIGRATION_APTCONF, a file as `apt-config dump` prints it.
R=${LORDOS_MIGRATION_ROOT:-}
say() { echo "LordOS: migration 021 (HTTPS sources): $*"; }
# a new install has nothing LordOS wrote before (an image writes its sources last, over HTTPS)
[ -n "${LORDOS_OLD_VERSION:-}" ] || exit 0

DEB=//deb.debian.org/debian
SEC=//security.debian.org/debian-security
RPI=//archive.raspberrypi.com/debian
C="main contrib non-free non-free-firmware"
debian_list() { printf '%s\n' "deb $1$DEB trixie $C" "deb $1$DEB trixie-updates $C" "deb $1$SEC trixie-security $C"; }
rpi_list() { printf '%s\n' "deb [signed-by=/etc/apt/keyrings/raspberrypi.$2] $1$RPI trixie main"; }

W=""
cleanup() { [ -z "$W" ] || { rm -f "$W/InRelease"; rmdir "$W" 2>/dev/null || true; }; }
trap cleanup EXIT

apt_conf() { if [ -n "$R" ]; then cat "${LORDOS_MIGRATION_APTCONF:-/dev/null}"; else apt-config dump 2>/dev/null || true; fi; }
proxied() {
    [ -z "${http_proxy:-}${https_proxy:-}${HTTPS_PROXY:-}${all_proxy:-}" ] || return 0
    grep -qiE '^[[:space:]]*(export[[:space:]]+)?(https?|all)_proxy=.' "$R/etc/environment" 2>/dev/null && return 0
    apt_conf | grep -qiE '^Acquire::https?::(.*::)?Proxy[^ ]* "[^"]+";'
}
# certificates or checks of apt's own: only apt would follow them
own_tls() { apt_conf | grep -qiE '^Acquire::https::(.*::)?(CaInfo|CaPath|Verify-Peer|Verify-Host|SslCert) "[^"]+";'; }

# does this InRelease come over HTTPS? With apt's own downloader, as its user, and one try: the package is waiting
answers() {
    if [ -n "$R" ]; then
        case " ${LORDOS_MIGRATION_ANSWERS:-} " in *" $1 "*) return 0 ;; *) return 1 ;; esac
    fi
    [ -x /usr/lib/apt/apt-helper ] || return 1
    if [ -z "$W" ]; then
        W=$(mktemp -d) || return 1
        chmod 755 "$W"; chown _apt "$W" 2>/dev/null || true
    fi
    rm -f "$W/InRelease"
    timeout 45 /usr/lib/apt/apt-helper -o Acquire::https::Timeout=15 -o Acquire::Retries=0 \
        download-file "$1" "$W/InRelease" >/dev/null 2>&1 </dev/null || return 1
    [ "$(head -n 1 "$W/InRelease" 2>/dev/null)" = "-----BEGIN PGP SIGNED MESSAGE-----" ]
}

# is this file, whole, that text? (a regular file, never a link)
is() { [ -f "$1" ] && [ ! -L "$1" ] && [ "$(cat "$1")" = "$2" ]; }

# <file> <its new text> <the InRelease of every list it names>
change() {
    f=$1; new=$2; shift 2
    if proxied; then say "apt goes through a proxy: $f stays as it is"; return 0; fi
    if own_tls; then say "apt has TLS settings of its own: $f stays as it is"; return 0; fi
    for u in "$@"; do
        answers "$u" || { say "$u doesn't answer now: $f stays as it is"; return 0; }
    done
    # both files are on the disk before the new one takes the old one's place: a power cut leaves one of them whole
    keep=$R/var/lib/lordos/sources-http
    if mkdir -p "$keep" && cp -p "$R$f" "$keep/${f##*/}" && printf '%s\n' "$new" > "$R$f.dpkg-new" &&
        chmod 644 "$R$f.dpkg-new" && sync "$keep/${f##*/}" "$R$f.dpkg-new" && mv -f "$R$f.dpkg-new" "$R$f"; then
        say "$f is over HTTPS now; the old one is in /var/lib/lordos/sources-http/${f##*/}"
    else
        rm -f "$R$f.dpkg-new" 2>/dev/null || true
        say "$f could not be written: it stays as it is"
    fi
}

f=/etc/apt/sources.list
if is "$R$f" "$(debian_list http:)"; then
    change $f "$(debian_list https:)" "https:$DEB/dists/trixie/InRelease" "https:$DEB/dists/trixie-updates/InRelease" "https:$SEC/dists/trixie-security/InRelease"
fi
f=/etc/apt/sources.list.d/raspberrypi.list
for key in pgp asc; do
    if is "$R$f" "$(rpi_list http: $key)"; then change $f "$(rpi_list https: $key)" "https:$RPI/dists/trixie/InRelease"; fi
done
exit 0
