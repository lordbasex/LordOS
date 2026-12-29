# dkms-limit.sh — sourced by the mkdeb scripts: puts what makes DKMS leave one of Debian's drivers out of a kernel it doesn't build
# on (packaging/dkms/<module>.conf) into a package (docs/PACKAGES.md, "Drivers that don't build on a newer kernel").
#
#   add_dkms_limit <package tree> <package> <module>
#
# The file goes to /etc/dkms/<module>.conf and is a conffile. dpkg puts a conffile in place only when the package is
# configured, and Debian's driver is configured before that when both arrive in one run: so the preinst writes the same
# text first, only where this package hasn't brought it yet (a person who deleted it doesn't get it back, and one who has
# a file of their own there keeps it). dpkg then finds the file it was going to write and asks nothing. An installation
# that is given up takes it away again. Purging the package removes it, as any conffile; only removing it doesn't, so a
# driver left behind still doesn't stop an update.
add_dkms_limit() {
    _t=$1 _p=$2 _m=$3 _f=packaging/dkms/$3.conf _d=/etc/dkms/$3.conf
    install -d -m 755 "$_t/etc/dkms"
    install -m 644 "$_f" "$_t$_d"
    grep -qx "$_d" "$_t/DEBIAN/conffiles" 2>/dev/null || echo "$_d" >> "$_t/DEBIAN/conffiles"
    chmod 644 "$_t/DEBIAN/conffiles"
    [ -e "$_t/DEBIAN/preinst" ] || printf '#!/bin/sh\nset -e\n' > "$_t/DEBIAN/preinst"
    {
        echo "# $_d before Debian's driver is configured (tools/iso/dkms-limit.sh)"
        echo "if { [ \"\$1\" = install ] || [ \"\$1\" = upgrade ]; } && [ ! -e $_d ] && [ ! -L $_d ] \\"
        echo "   && ! dpkg-query -W -f '\${Conffiles}\\n' $_p 2>/dev/null | grep -q '^ $_d '; then"
        echo "    mkdir -p /etc/dkms"
        echo "    cat > $_d <<'LIMIT'"
        cat "$_f"
        echo LIMIT
        echo "    chmod 644 $_d"
        echo fi
    } >> "$_t/DEBIAN/preinst"
    [ -e "$_t/DEBIAN/postrm" ] || printf '#!/bin/sh\nset -e\n' > "$_t/DEBIAN/postrm"
    sed -i '${/^exit 0$/d}' "$_t/DEBIAN/postrm"
    {
        echo "# an installation given up: $_d goes too, when it is still the text the preinst wrote"
        echo "if { [ \"\$1\" = abort-install ] || [ \"\$1\" = abort-upgrade ]; } && [ -f $_d ] \\"
        echo "   && ! dpkg-query -W -f '\${Conffiles}\\n' $_p 2>/dev/null | grep -q '^ $_d ' \\"
        echo "   && echo '$(sha256sum < "$_f" | cut -d' ' -f1)  $_d' | sha256sum -c --status 2>/dev/null; then rm -f $_d; fi"
    } >> "$_t/DEBIAN/postrm"
    chmod 755 "$_t/DEBIAN/preinst" "$_t/DEBIAN/postrm"
}
