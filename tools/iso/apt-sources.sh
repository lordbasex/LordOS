# apt-sources.sh — the package sources an image ships, over HTTPS (GitHub #637), for the PC ISO, the Raspberry Pi image and
# the immutable prototype; sourced by their build scripts. An image is built from $MIRROR, which can be the builder's own
# mirror or cache over HTTP: every list and package is checked by its signature, and a new system has no ca-certificates
# to speak HTTPS with. What the image ships doesn't come from there: it is always Debian's own servers, over HTTPS.
# apt names its stored lists without the http:// or https://, so the lists of the build stay good.
#
#   write_sources <root> <suite> <components…>       /etc/apt/sources.list, once ca-certificates is in <root>
#   write_rpi_source <root> <suite>                  /etc/apt/sources.list.d/raspberrypi.list
#   packaging/migrations/021-0.8.10.6-https-sources.sh   the same for the systems installed before
DEBIAN_HTTPS=https://deb.debian.org/debian
DEBIAN_SECURITY_HTTPS=https://security.debian.org/debian-security
RPI_HTTPS=https://archive.raspberrypi.com/debian

have_ca() {
    [ -s "$1/etc/ssl/certs/ca-certificates.crt" ] || { echo "apt-sources.sh: no ca-certificates in $1: apt and the Store could download nothing over HTTPS" >&2; return 1; }
}

write_sources() {
    have_ca "$1" || return 1
    _root=$1; _suite=$2; shift 2
    cat > "$_root/etc/apt/sources.list" <<LIST
deb $DEBIAN_HTTPS $_suite $*
deb $DEBIAN_HTTPS $_suite-updates $*
deb $DEBIAN_SECURITY_HTTPS $_suite-security $*
LIST
}

write_rpi_source() {
    have_ca "$1" || return 1
    echo "deb [signed-by=/etc/apt/keyrings/raspberrypi.pgp] $RPI_HTTPS $2 main" > "$1/etc/apt/sources.list.d/raspberrypi.list"
}
