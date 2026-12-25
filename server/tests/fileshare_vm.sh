#!/bin/sh
# fileshare_vm.sh — folder sharing for real, on a throw-away Debian 13 machine (GitHub #528; docs/FOLDER-SHARING.md section
# 17): the real actions (build/fileshare-cli), lord-sharemount as root, the unit in its full sandbox on port 445, Debian's
# Samba installed from its packages, and smbclient, the kernel's cifs and other network namespaces as clients.
#
# NOT part of make test, and never on a computer somebody uses: it adds accounts, installs Samba, makes file systems on
# FILESHARE_DISK and changes systemd. It refuses to start without /etc/lordos-throwaway-vm.
#
#   FILESHARE_DISK=/dev/vdb sh fileshare_vm.sh <folder with fileshare-cli, lord-sharemount, the unit and the sysusers file> <folder with samba's .deb files>
[ -e /etc/lordos-throwaway-vm ] && [ "$(id -u)" = 0 ] || { echo "only as root on a throw-away machine (touch /etc/lordos-throwaway-vm there)" >&2; exit 2; }
B=$1 DEBS=$2 DISK=${FILESHARE_DISK:-}
export LC_ALL=C.UTF-8
ok=0 bad=0
yes() { if [ "$2" = "$3" ]; then ok=$((ok + 1)); else bad=$((bad + 1)); printf 'FAIL %s\n   wanted [%s]\n   got    [%s]\n' "$1" "$3" "$2"; fi; }
like() { case $2 in *"$3"*) ok=$((ok + 1)) ;; *) bad=$((bad + 1)); printf 'FAIL %s\n   wanted *%s*\n   got    [%s]\n' "$1" "$3" "$2" ;; esac; }
unlike() { case $2 in *"$3"*) bad=$((bad + 1)); printf 'FAIL %s\n   unwanted %s in [%s]\n' "$1" "$3" "$2" ;; *) ok=$((ok + 1)) ;; esac; }
part() { echo "== $1"; }
A() { u=$1; shift; "$B/fileshare-cli" "$u" "$@"; }                # an action of that administrator's: all its lines
R() { A "$@" | grep -E '^(OK|ERR) ' | tail -1; }                   # only its answer
smb() { timeout 25 smbclient "$@" 2>&1; }
port() { ss -ltnH | grep -c ':445 '; }
mounts() { grep -c ' /run/lordos-fileshare/s/' /proc/self/mountinfo; }
state() { systemctl is-active lordos-fileshare.service; }
P=/home/ana/Photos
again() { systemctl reset-failed lordos-fileshare lordos-fileshare.path 2>/dev/null; systemctl restart lordos-fileshare; for _ in 1 2 3 4 5 6 7 8 9 10; do systemctl is-active -q lordos-fileshare && break; sleep 0.3; done; }
new() { date +%N > /tmp/new; }

part "the machine"
install -D -m 755 "$B/lord-sharemount" /usr/lib/lordos/bin/lord-sharemount
install -D -m 755 "$B/lord-sharenet" /usr/lib/lordos/bin/lord-sharenet
for u in lordos-fileshare.service lordos-fileshare-net.service lordos-fileshare.path; do install -D -m 644 "$B/$u" /usr/lib/systemd/system/$u; done
install -D -m 644 "$B/lordos-fileshare.conf" /usr/lib/sysusers.d/lordos-fileshare.conf
systemd-sysusers /usr/lib/sysusers.d/lordos-fileshare.conf 2>/dev/null
systemctl daemon-reload
for u in ana bob carla; do id $u >/dev/null 2>&1 || useradd -m -s /bin/bash $u; echo "$u:login-of-$u" | chpasswd; chmod 700 /home/$u; done
U() { u=$1; shift; setpriv --reuid $u --regid $u --init-groups env HOME=/home/$u sh -c "cd /home/$u && { $*; }"; }
U ana 'mkdir -p Photos/in Handouts Btr .ssh Machines; echo hello > Photos/a.txt; echo h > Handouts/h.txt; ln -sfn /etc/passwd Photos/link; echo k > .ssh/k'
echo secret > $P/bob600; echo public > $P/bob644; chown bob:bob $P/bob6*; chmod 600 $P/bob600; chmod 644 $P/bob644
U bob 'mkdir -p Work; echo w > Work/w.txt'
if [ -n "$DISK" ]; then mountpoint -q /home/ana/Btr || { mkfs.btrfs -q -f "$DISK" && mount "$DISK" /home/ana/Btr && chown ana:ana /home/ana/Btr; }; fi
mkdir -p /etc/lordos
snap() { { find /etc /var/lib/lordos* /run/lordos-fileshare /etc/systemd -xdev -not -path '/etc/ld.so.cache' 2>/dev/null | sort; systemctl list-unit-files --no-legend | grep -v 'scope ' | sort; cut -d: -f1 /etc/passwd | sort; findmnt -rno TARGET | sort; ss -ltnH; } 2>/dev/null; }
snap > /tmp/before

part "nothing there yet"
yes "status without anything" "$(A ana fileshare-status | grep -c '^LOG share')" 0
like "status says not installed" "$(A ana fileshare-status)" '"installed":false,"on":false,"active":false,"broken":false'
yes "on without Samba" "$(R ana fileshare-set on)" "ERR fileshare.notInstalled"

part "another Samba is never touched"
printf '[Unit]\nDescription=mine\n[Service]\nExecStart=/bin/true\n' > /etc/systemd/system/smbd.service
yes "somebody's own smbd.service" "$(R ana fileshare-prepare)" "ERR fileshare.otherSamba"
yes "and it stays" "$(grep -c mine /etc/systemd/system/smbd.service)" 1
rm -f /etc/systemd/system/smbd.service
python3 -c 'import socket,time
s=socket.socket(); s.setsockopt(1,2,1); s.bind(("127.0.0.1",445)); s.listen(); time.sleep(30)' & L=$!
sleep 1
yes "something else on port 445" "$(R ana fileshare-prepare)" "ERR fileshare.otherSamba"
kill $L; wait $L 2>/dev/null
yes "no mask was made" "$(ls /etc/systemd/system | grep -c 'smbd\|nmbd\|winbind\|samba')" 0

part "prepare, then Debian's packages: port 445 never opens"
yes "an argument is refused" "$(R ana fileshare-prepare x)" "ERR admin.invalidArgument"
yes "prepare" "$(R ana fileshare-prepare)" "OK fileshare.saved"
yes "prepare again" "$(R ana fileshare-prepare)" "OK fileshare.saved"
yes "four masks" "$(find /etc/systemd/system -maxdepth 1 -lname /dev/null -name '*bd.service' -o -maxdepth 1 -lname /dev/null -name winbind.service -o -maxdepth 1 -lname /dev/null -name samba-ad-dc.service | wc -l)" 4
( while [ ! -e /tmp/installed ]; do ss -ltnH | grep -q ':445 \|:139 ' && echo open >> /tmp/opened; sleep 0.05; done ) & W=$!
DEBIAN_FRONTEND=noninteractive dpkg --skip-same-version -i "$DEBS"/*.deb > /tmp/dpkg.log 2>&1; yes "samba installed" "$?" 0
: > /tmp/installed; wait $W
yes "445 and 139 stayed closed" "$(cat /tmp/opened 2>/dev/null)" ""
yes "no smbd nor nmbd runs" "$(pgrep -c 'smbd|nmbd')" 0
yes "prepare after installing" "$(R ana fileshare-prepare)" "OK fileshare.saved"

part "folders and passwords"
F() { u=$1; shift; R "$u" fileshare-folder "$@"; }
yes "on without a folder" "$(R ana fileshare-set on)" "ERR fileshare.needsFolder"
yes "the home" "$(F ana 'set\nHome\n/home/ana\nrw\n\n0')" "ERR fileshare.folderHome"
yes "a hidden folder" "$(F ana 'set\nKeys\n/home/ana/.ssh\nrw\n\n0')" "ERR admin.invalidArgument"
yes "somebody else's" "$(F ana 'set\nW\n/home/bob/Work\nrw\n\n0')" "ERR fileshare.folderHome"
yes "machines" "$(F ana 'set\nM\n/home/ana/Machines\nrw\n\n0')" "ERR fileshare.folderProtected"
yes "the system" "$(F ana 'set\nE\n/etc\nro\n\n0')" "ERR fileshare.folderHome"
U ana 'ln -sfn Photos plink; ln -sfn /home/bob/Work blink; mkdir -p shm'
yes "a link" "$(F ana 'set\nL\n/home/ana/plink\nrw\n\n0')" "ERR fileshare.folderGone"
yes "a link out" "$(F ana 'set\nL\n/home/ana/blink\nrw\n\n0')" "ERR fileshare.folderGone"
mount -t ramfs x /home/ana/shm; chown ana:ana /home/ana/shm
yes "a file system that is not on the list" "$(F ana 'set\nS\n/home/ana/shm\nrw\n\n0')" "ERR fileshare.folderFs"
umount /home/ana/shm
yes "a name that is configuration" "$(F ana 'set\n[global]\n/home/ana/Photos\nrw\n\n0')" "ERR fileshare.badName"
yes "nobody of that name" "$(F ana 'set\nPhotos\n/home/ana/Photos\nrw\nzoe:ro\n0')" "ERR users.invalid"
yes "an account of the system" "$(F ana 'set\nPhotos\n/home/ana/Photos\nrw\nlordos-share:ro\n0')" "ERR users.invalid"
yes "guests who write" "$(F ana 'set\nPhotos\n/home/ana/Photos\nrw\n\n1')" "ERR admin.invalidArgument"
yes "ana shares" "$(F ana 'set\nPhotos\n/home/ana/Photos\nrw\nbob:ro\n0')" "OK fileshare.saved"
yes "bob can't take the name" "$(F bob 'set\nphotos\n/home/bob/Work\nrw\n\n0')" 'ERR fileshare.nameTaken name=photos'
yes "bob can't remove it" "$(F bob 'remove\nPhotos')" "ERR admin.invalidArgument"
yes "bob shares" "$(F bob 'set\nWork\n/home/bob/Work\nrw\n\n0')" "OK fileshare.saved"
yes "a folder for guests" "$(F ana 'set\nHandouts\n/home/ana/Handouts\nro\n\n1')" "OK fileshare.saved"
[ -n "$DISK" ] && yes "one on btrfs" "$(F ana 'set\nBtr\n/home/ana/Btr\nrw\n\n0')" "OK fileshare.saved"
yes "on without a password" "$(R ana fileshare-set on)" "ERR fileshare.needsPassword name=ana"
W() { printf 'set\n%s\n%s\n' "$1" "$2" | A ana fileshare-password - | grep -E '^(OK|ERR)'; }
yes "short" "$(W ana short)" "ERR fileshare.passwordShort count=10"
yes "the login password" "$(W ana login-of-ana)" "ERR fileshare.sameAsLogin"
yes "root" "$(W root long-enough-1)" "ERR users.invalid"
yes "ana's" "$(W ana 'sharing % ana ñ')" "OK fileshare.saved"
yes "bob's" "$(W bob sharing-of-bob)" "OK fileshare.saved"
yes "nothing of it in the journal" "$(journalctl --no-pager | grep -c 'sharing % ana\|sharing-of-bob')" 0
yes "guessing the login password is limited" "$(for i in 1 2 3 4 5 6; do W carla guess-number-$i; done | sort | uniq -c | tr -s ' ' | sed 's/seconds=.*/seconds/' | tr '\n' ';')" " 1 ERR users.verifyLocked seconds; 5 OK fileshare.saved;"
yes "carla's is taken away" "$(R ana fileshare-password 'remove\ncarla')" "OK fileshare.saved"
yes "the database is the account's" "$(stat -c '%U %a' /var/lib/lordos-fileshare)" "lordos-share 700"

part "on"
yes "on, and it says where" "$(R ana fileshare-set on)" "OK fileshare.onWired"
yes "active, one port, its mounts" "$(state) $(ss -ltnH | grep -c smbd) $(ss -ltnpH | grep smbd | grep -vc ':445 ')" "active 0 0"
yes "listens" "$(port)" 2
M=$(systemctl show -p MainPID --value lordos-fileshare.service)
yes "not root, one capability" "$(grep -E '^(Uid|CapPrm|CapEff|CapBnd|CapAmb|NoNewPrivs)' /proc/$M/status | tr -s '\t\n' '  ' | sed "s/$(id -u lordos-share)/N/g")" "Uid: N N N N CapPrm: 0000000000000400 CapEff: 0000000000000400 CapBnd: 0000000000000400 CapAmb: 0000000000000400 NoNewPrivs: 1 "
yes "no home in its view" "$(nsenter -t $M -m ls /home | wc -l)" 0
yes "announced" "$(grep -c '_smb._tcp' /etc/avahi/services/lordos-fileshare.service)" 1
S=$(A ana fileshare-status)
like "status" "$S" '"on":true,"active":true,"broken":false,"devices":"recent","passwords":["ana","bob"]'
like "mine with its path" "$S" '"name":"Photos","owner":"ana","mine":true,"access":"rw","guests":false,"state":"ok","path":"/home/ana/Photos","people":{"bob":"ro"}'
like "bob's without one" "$S" '"name":"Work","owner":"bob","mine":false'
unlike "no path of bob's" "$S" "/home/bob"

part "a client"
AN='ana%sharing % ana ñ' BO='bob%sharing-of-bob' H=127.0.0.1
new
like "list" "$(smb -L $H -U "$AN")" "Photos          Disk"
like "read" "$(smb //$H/Photos -U "$AN" -c 'get a.txt -')" hello
O=$(smb //$H/Photos -U "$AN" -c 'put /tmp/new new.txt; mkdir d; put /tmp/new d/x; put /tmp/new a.txt; rename new.txt ren.txt; put /tmp/new gone; del gone')
unlike "write, folder, overwrite, rename, delete" "$O" NT_STATUS
yes "the files are ana's, not executable" "$(stat -c '%U:%G %a' $P/ren.txt $P/d/x $P/a.txt | sort -u)" "ana:ana 644"
yes "what was written" "$(cat $P/a.txt)" "$(cat /tmp/new)"
like "another person's private file" "$(smb //$H/Photos -U "$AN" -c 'get bob600 -')" ACCESS_DENIED
like "a link" "$(smb //$H/Photos -U "$AN" -c 'get link -')" STOPPED_ON_SYMLINK
like "bob reads" "$(smb //$H/Photos -U "$BO" -c 'get bob644 -')" public
like "bob doesn't write" "$(smb //$H/Photos -U "$BO" -c 'put /tmp/new b')" ACCESS_DENIED
like "ana isn't on bob's" "$(smb //$H/Work -U "$AN" -c ls)" ACCESS_DENIED
like "the login password" "$(smb //$H/Photos -U 'ana%login-of-ana' -c ls)" LOGON_FAILURE
like "nobody" "$(smb //$H/Photos -N -c ls)" ACCESS_DENIED
like "a guest reads" "$(smb //$H/Handouts -N -c 'get h.txt -')" "h"
like "a guest doesn't write" "$(smb //$H/Handouts -N -c 'put /tmp/new g')" ACCESS_DENIED
like "nor ana there" "$(smb //$H/Handouts -U "$AN" -c 'put /tmp/new g')" ACCESS_DENIED
like "SMB 2.1 with recent" "$(smb //$H/Photos -U "$AN" -m SMB2_10 -c ls)" NOT_SUPPORTED
like "mount options" "$(findmnt -rno OPTIONS /run/lordos-fileshare/s/1)" "nosuid,nodev,noexec"
yes "guests' folder is mounted read only" "$(grep ' /run/lordos-fileshare/s/3 ' /proc/self/mountinfo | cut -d' ' -f6 | cut -d, -f1)" ro
yes "bob can't pass through the mounts" "$(U bob 'cat /run/lordos-fileshare/s/1/a.txt 2>&1 | grep -c denied')" 1
if [ -n "$DISK" ]; then
    n=$(ls /run/lordos-fileshare/s | tail -1)
    unlike "btrfs: write" "$(smb //$H/Btr -U "$AN" -c 'put /tmp/new n.txt; put /tmp/new n.txt; mkdir d')" NT_STATUS
    yes "btrfs: ana's" "$(stat -c %U /home/ana/Btr/n.txt)" ana
fi

part "who has an account here: nobody is told"
useradd -M dana; rpc() { u=$1; shift; timeout 20 rpcclient -U "$u" $H -c "$*" 2>&1; }
yes "the program that would tell is where the unit says" "$(test -x /usr/libexec/samba/rpcd_lsad && echo y)" y
for c in enumdomusers querydispinfo querydispinfo2 querydominfo getdompwinfo "lookupsids S-1-22-1-$(id -u ana) S-1-22-1-$(id -u dana)" "lookupnames ana dana" "samlookuprids domain 1000 1001" "queryuser 1000" lsaenumsid "enumalsgroups builtin"; do
    for u in % "$AN"; do o=$(rpc "$u" "$c"); like "${c%% *}, as '${u%%%*}': refused" "$o" ACCESS_DENIED; o=$(echo "$o" | grep -v "$c"); unlike "${c%% *}: no name of ana's" "$o" ana; unlike "${c%% *}: nor dana's" "$o" dana; done
done
userdel dana
like "the list of shares, without a password" "$(smb -L $H -N)" "Photos          Disk"
like "and as a person" "$(smb -L $H -U "$BO")" "Work            Disk"
if [ -x "$B/build/lan-list" ]; then     # Files' own reader (lord-lan)
    like "Files lists them without a password" "$(cd "$B"; build/lan-list $H 445 --guest 2>&1)" Photos
fi

part "accounts named as something Samba knows"
# "network" is also the group of everybody who signed in from the network, and "lordos" the name of the accounts' domain: a
# name in smb.conf must mean the account and nobody else
for u in network lordos; do id $u >/dev/null 2>&1 || useradd -M -s /usr/sbin/nologin $u; W $u "sharing-of-$u" >/dev/null; done
yes "ana lets network and lordos in" "$(F ana 'set\nNames\n/home/ana/Photos/in\nro\nnetwork:ro,lordos:rw\n0')" "OK fileshare.saved"
echo named > $P/in/n.txt; chown ana:ana $P/in/n.txt
like "network reads" "$(smb //$H/Names -U network%sharing-of-network -c 'get n.txt -')" named
like "but doesn't write" "$(smb //$H/Names -U network%sharing-of-network -c 'put /tmp/new z')" ACCESS_DENIED
like "lordos reads" "$(smb //$H/Names -U lordos%sharing-of-lordos -c 'get n.txt -')" named
unlike "and writes" "$(smb //$H/Names -U lordos%sharing-of-lordos -c 'put /tmp/new z; del z')" NT_STATUS
like "bob isn't on it" "$(smb //$H/Names -U "$BO" -c 'get n.txt -')" ACCESS_DENIED
F ana 'remove\nNames' >/dev/null; rm -f $P/in/n.txt
for u in network lordos; do R ana fileshare-password "remove\n$u" >/dev/null; userdel $u; done
rm -f /run/lordos/same-as-login.*

part "the Passwords vault's folder"
served() { U ana "$B/fileshare-cli served $1" 2>/dev/null; }      # what lord-server asks before the vault goes in a folder
chmod 711 /root; chmod 755 "$B"
yes "an open share, asked as ana" "$(served $P) $(served $P/in) $(served /home/ana/Free)" "yes yes no"
yes "and from a program with mounts of its own" "$(unshare -m --propagation slave sh -c "setpriv --reuid ana --regid ana --init-groups $B/fileshare-cli served $P")" yes
U ana 'mkdir -p Keys/deep Vaulted .local/share/lordos/vault; echo db > Keys/v.kdbx; printf "lordos-vault-place 1\nkind kdbx\npath /home/ana/Keys/v.kdbx\n" > .local/share/lordos/vault/place'
yes "the vault's folder isn't shared" "$(F ana 'set\nK\n/home/ana/Keys\nro\n\n0')" "ERR fileshare.folderVault"
yes "one inside it is: nothing above is seen" "$(F ana 'set\nK\n/home/ana/Keys/deep\nro\n\n0')" "OK fileshare.saved"
F ana 'remove\nK' >/dev/null
yes "a folder that will have it" "$(F ana 'set\nVaulted\n/home/ana/Vaulted\nrw\n\n0')" "OK fileshare.saved"
U ana 'mv Keys/v.kdbx Vaulted/; sed -i s,Keys/v.kdbx,Vaulted/v.kdbx, .local/share/lordos/vault/place'
again
like "it has it: left out at the next start" "$(A ana fileshare-status | grep Vaulted)" '"state":"vault"'
unlike "and it isn't served" "$(smb //$H/Vaulted -U "$AN" -c 'get v.kdbx -')" "db"
like "the others are" "$(smb //$H/Photos -U "$AN" -c 'get bob644 -')" public
F ana 'remove\nVaulted' >/dev/null; U ana 'rm -r .local/share/lordos/vault Vaulted Keys'

part "the rest of what LordOS trusts (docs/FOLDER-SHARING.md 7.1)"
try() { F ana "set\\nTry\\n/home/ana/$1\\nrw\\n\\n0"; }
U ana 'mkdir -p .config/lordos/databases Kept/in Far/bk/deep Dest/LordOS-Backups Twin; ln -s /home/ana/Far/bk Dest/LordOS-Backups/pc-ana'
U ana 'echo "{\"terminalConfigPath\":\"~/Kept/t.json\"}" > .config/lordos/settings.json'
yes "the Terminal's configuration" "$(try Kept)" "ERR fileshare.folderProtected"
U ana 'echo "{}" > .config/lordos/settings.json; echo "{\"dest\":\"/home/ana/Dest\"}" > .config/lordos/backup.json'
yes "the folder of the backups" "$(try Dest)" "ERR fileshare.folderProtected"
yes "where a link in it leads, above and below" "$(try Far) $(try Far/bk/deep)" "ERR fileshare.folderProtected ERR fileshare.folderProtected"
U ana 'rm .config/lordos/backup.json'
# the folder a disk of the backups leaves in /media until it is opened: root's, closed and empty
mkdir -p /media/ana/BK; chown root:ana /media/ana; chmod 750 /media/ana; chmod 700 /media/ana/BK
U ana 'mkdir -p Plain; echo pub > Plain/p.txt; echo "{\"dest\":\"/media/ana/BK\"}" > .config/lordos/backup.json'
yes "the disk isn't open: a plain folder is shared" "$(try Plain)" "OK fileshare.saved"
again; like "and served after a start" "$(smb //$H/Try -U "$AN" -c 'get p.txt -')" pub
mkdir /media/ana/BK/LordOS-Backups; yes "a folder in it: it can't be told" "$(try Plain)" "ERR fileshare.folderProtected"; rmdir /media/ana/BK/LordOS-Backups
chmod 710 /media/ana/BK; chgrp bob /media/ana/BK; yes "closed in another way" "$(try Plain)" "ERR fileshare.folderProtected"; chgrp root /media/ana/BK; chmod 700 /media/ana/BK
mount --bind /media/ana/BK /media/ana/BK; yes "a mount, not a leftover" "$(try Plain)" "ERR fileshare.folderProtected"; umount /media/ana/BK
mv /media/ana/BK /media/ana/Real; ln -s Real /media/ana/BK; yes "a link to it" "$(try Plain)" "ERR fileshare.folderProtected"; rm /media/ana/BK; mv /media/ana/Real /media/ana/BK
mkdir -m 0 /home/ana/Shut; chown ana:ana /home/ana/Shut; U ana 'echo "{\"dest\":\"/home/ana/Shut\"}" > .config/lordos/backup.json'
yes "the person's own closed folder" "$(try Plain)" "ERR fileshare.folderProtected"; rmdir /home/ana/Shut
U ana 'echo "{\"dest\":\"/media/ana/BK\"}" > .config/lordos/backup.json'
yes "as before" "$(try Plain)" "OK fileshare.saved"
# the disk is opened with sharing on: the backups outside the share, and then a link in them that leads into it
again; truncate -s 64M /tmp/bk.img; mkfs.ext4 -q -F /tmp/bk.img; mount -o loop /tmp/bk.img /media/ana/BK; chown ana:ana /media/ana/BK
U ana 'mkdir -p /media/ana/BK/LordOS-Backups/pc'
like "opened, its backups elsewhere: still served" "$(smb //$H/Try -U "$AN" -c 'get p.txt -')" pub
again; like "and after a start" "$(smb //$H/Try -U "$AN" -c 'get p.txt -')" pub
yes "and Backups may use the disk" "$(U ana "$B/fileshare-cli holds /media/ana/BK/LordOS-Backups")" no
U ana 'ln -s /home/ana/Plain /media/ana/BK/LordOS-Backups/way'
like "a link to the shared folder: known limit, served until the next start" "$(smb //$H/Try -U "$AN" -c 'get p.txt -')" pub
yes "Backups knows at once, and doesn't use it" "$(U ana "$B/fileshare-cli holds /media/ana/BK/LordOS-Backups")" yes
again; like "left out at the next start" "$(A ana fileshare-status | grep Try)" '"state":"protected"'
unlike "and not served" "$(smb //$H/Try -U "$AN" -c 'get p.txt -')" pub
yes "nor shared again" "$(try Plain)" "ERR fileshare.folderProtected"
F ana 'remove\nTry' >/dev/null; umount /media/ana/BK; rmdir /media/ana/BK; rm -f /tmp/bk.img; U ana 'rm -r .config/lordos/backup.json Plain'
mount --bind /home/ana/Kept /home/ana/Twin
U ana 'echo "{\"version\":1,\"favorites\":[{\"tls\":{\"ca\":\"~/Twin/in/ca.pem\"}}]}" > .config/lordos/databases/favorites.json'
yes "a certificate authority, by the other name of its folder" "$(try Kept) $(try Twin/in)" "ERR fileshare.folderProtected ERR fileshare.folderProtected"
yes "a folder beside them" "$(try Far)" "OK fileshare.saved"
# saved after the folder was shared: left out at the next start
U ana 'echo "{\"version\":1,\"favorites\":[{\"tls\":{\"ca\":\"Far/ca.pem\"}}]}" > .config/lordos/databases/favorites.json'
again; like "one put there afterwards: left out at the next start" "$(A ana fileshare-status | grep Try)" '"state":"protected"'
F ana 'remove\nTry' >/dev/null; umount /home/ana/Twin; U ana 'rm -r .config/lordos Kept Far Dest Twin'
for _ in 1 2 3 4 5 6; do systemctl is-active -q lordos-fileshare && break; sleep 0.5; done

part "safes"
U ana 'truncate -s 32M Photos/s.safe; cp Photos/bob644 Photos/T.SAFE; mkdir -p Bound'
unlike "a safe's file isn't seen from outside" "$(smb //$H/Photos -U "$AN" -c ls)" ".safe"
unlike "in any case" "$(smb //$H/Photos -U "$AN" -c ls)" ".SAFE"
like "nor read" "$(smb //$H/Photos -U "$AN" -c 'get s.safe -')" NT_STATUS_OBJECT_NAME
like "nor written over" "$(smb //$H/Photos -U "$AN" -c 'put /tmp/new s.safe')" NT_STATUS
like "nor deleted" "$(smb //$H/Photos -U "$AN" -c 'del s.safe')" NT_STATUS
yes "it is whole" "$(stat -c %s $P/s.safe)" 33554432
if command -v dmsetup >/dev/null; then
    # an open safe as safe-open leaves it (disk/safedm.h): its name in the kernel, its mount, and closing it
    L=$(losetup -f --show $P/s.safe); mkfs.ext4 -q "$L"; I=$(stat -c %i $P/s.safe)
    opened() { echo "0 $(blockdev --getsz "$L") linear $L 0" | dmsetup create lordos-safe-t --uuid "LORDSAFE-$(id -u ana)-8.1.$I"; dmsetup mknodes; mkdir -p /media/ana/Secret; mount -o nosuid,nodev /dev/mapper/lordos-safe-t /media/ana/Secret; chown ana:ana /media/ana/Secret; }
    opened
    yes "an open safe isn't shared" "$(F ana 'set\nSafe\n/media/ana/Secret\nro\n\n0')" "ERR fileshare.folderHome"
    mount --bind /media/ana/Secret /home/ana/Bound
    yes "nor by another path" "$(F ana 'set\nSafe\n/home/ana/Bound\nro\n\n0')" "ERR fileshare.folderFs"
    umount /home/ana/Bound
    # sharing must never keep a safe from closing: opened before the services started, and while they run
    again; systemctl restart lordos-fileshare-net; sleep 3; yes "sharing is on" "$(state)" active
    umount /media/ana/Secret; yes "opened before sharing: it closes" "$(dmsetup remove --retry lordos-safe-t 2>&1)" ""
    opened; sleep 1; umount /media/ana/Secret; yes "opened while sharing: it closes" "$(dmsetup remove --retry lordos-safe-t 2>&1)" ""
    opened; umount -l /media/ana/Secret; yes "closed for certain, as at a sign-out" "$(dmsetup remove --retry lordos-safe-t 2>&1)" ""
    losetup -d "$L"; rmdir /media/ana/Secret
else echo "   (no dmsetup here: an open safe wasn't tried)"; fi
rm -f $P/s.safe $P/T.SAFE; rmdir /home/ana/Bound

part "what is mounted later, and links swapped"
U ana 'mkdir -p Photos/usb'
mount -t tmpfs x $P/usb; echo inside > $P/usb/f
like "a disk mounted later inside is an empty folder" "$(smb //$H/Photos -U "$AN" -c 'get usb/f -')" NOT_FOUND
umount $P/usb
# a program of ana's swaps the folder for a link to somebody else's while the service starts again and again
U ana 'mkdir -p race/real race2; echo r > race/real/r; mv race/real race/x'
chmod 755 /home/bob; chmod 755 /home/bob/Work
U ana 'cd race; ln -s /home/bob/Work l; while [ ! -e /tmp/stop-race ]; do mv -T x real; mv -T real x; mv -T l real; mv -T real l; done' 2>/dev/null & RC=$!
got=0
for i in $(seq 40); do F ana 'set\nRace\n/home/ana/race/real\nrw\n\n0' | grep -q OK && got=$((got + 1)); done
echo "   (accepted $got of 40 while it was swapped)"
wrong=0
for i in $(seq 25); do again; for m in /run/lordos-fileshare/s/*; do [ -e "$m/w.txt" ] && [ "$(stat -c %i "$m")" = "$(stat -c %i /home/bob/Work)" ] && [ "$m" != "/run/lordos-fileshare/s/2" ] && wrong=$((wrong + 1)); done; done
: > /tmp/stop-race; wait $RC
yes "never bob's folder" "$wrong" 0
chmod 700 /home/bob
U ana 'mv Handouts H2; mkdir Handouts'
again
like "a folder that was replaced is left out" "$(A ana fileshare-status | grep Handouts)" '"state":"moved"'
like "and says so in the journal" "$(journalctl -u lordos-fileshare --no-pager -n 40)" "is left out: moved"
U ana 'rmdir Handouts; mv H2 Handouts'
F ana 'remove\nRace' >/dev/null
again
like "back" "$(A ana fileshare-status | grep Handouts)" '"state":"ok"'

part "older devices, restart, crash"
yes "older" "$(R ana fileshare-devices older)" "OK fileshare.saved"
unlike "SMB 2.1 now" "$(smb //$H/Photos -U "$AN" -m SMB2_10 -c 'get a.txt -')" NT_STATUS
if [ -x "$B/build/lan-list" ]; then like "Files' reader, signed in (it speaks up to SMB 2.1)" "$(cd "$B"; LAN_PW='sharing % ana ñ' build/lan-list $H 445 ana 2>&1)" Work; fi
like "SMB 1 never" "$(smb //$H/Photos -U "$AN" --option='client min protocol=NT1' -m NT1 -c ls)" NT_STATUS
yes "recent" "$(R ana fileshare-devices recent)" "OK fileshare.saved"
yes "anything else" "$(R ana fileshare-devices smb1)" "ERR admin.invalidArgument"
for _ in 1 2 3 4; do kill -9 "$(systemctl show -p MainPID --value lordos-fileshare.service)"; sleep 3; done
yes "smbd killed, four times in twelve seconds: it comes back" "$(state)" active
like "with its folders" "$(smb //$H/Photos -U "$AN" -c 'get bob644 -')" public
yes "each mounted once" "$(mounts)" "$(ls /run/lordos-fileshare/s | wc -l)"

part "a change left halfway: off, and put right by the next one"
echo 'password bob' > /etc/lordos/fileshare/pending; chmod 600 /etc/lordos/fileshare/pending
systemctl restart lordos-fileshare-net; sleep 3; yes "it doesn't start" "$(state) $(port)" "inactive 0"
like "status" "$(A ana fileshare-status)" '"on":false,"active":false,"broken":true'
yes "the next action" "$(R ana fileshare-prepare)" "OK fileshare.saved"
yes "off, and bob's password is gone" "$(state) $(systemctl is-enabled lordos-fileshare-net) $(A ana fileshare-status | grep -o '"passwords":[^ ]*\]')" 'inactive disabled "passwords":["ana"]'
yes "bob's again" "$(sleep 2; W bob sharing-of-bob)" "OK fileshare.saved"
yes "and on" "$(R ana fileshare-set on)" "OK fileshare.onWired"
like "works" "$(smb //$H/Photos -U "$BO" -c 'get bob644 -')" public

part "taking access away while the service is on its way"
# the service in each state it can be in, and then a person, a folder or a password is taken away: the old access must be
# refused at once and must not come back a few seconds later
D=/etc/systemd/system/lordos-fileshare.service.d; mkdir -p $D
U ana 'mkdir -p Gone; echo g > Gone/g.txt'
back() { rm -f $D/slow.conf /run/lordos/same-as-login.*; systemctl daemon-reload; F ana 'set\nPhotos\n/home/ana/Photos\nrw\nbob:ro\n0' >/dev/null; F ana 'set\nGone\n/home/ana/Gone\nrw\nbob:ro\n0' >/dev/null; sleep 2; W bob sharing-of-bob >/dev/null
    systemctl is-active -q lordos-fileshare || R ana fileshare-set on >/dev/null; }
drop() { printf '%s\n' "$1" > $D/slow.conf; systemctl daemon-reload; }
into() { case $1 in                     # leaves the service in that state, with bob let in
    running) ;;
    starting) drop '[Service]
ExecStartPre=/bin/sleep 6'; systemctl --no-block restart lordos-fileshare; sleep 1; yes "it is starting" "$(state)" activating ;;
    waiting) drop '[Service]
ExecStartPre=/bin/sleep 4'; systemctl restart lordos-fileshare; kill -9 "$(systemctl show -p MainPID --value lordos-fileshare)"; sleep 0.5; echo "   (killed: it is $(systemctl show -p SubState --value lordos-fileshare); its .path unit brings it back)" ;;
    path)                                       # its own .path unit, and somebody starting it again and again
        ( while [ ! -e /tmp/stop-path ]; do systemctl start --no-block lordos-fileshare 2>/dev/null; sleep 0.05; done ) & PP=$! ;;
    esac; }
out() { case $1 in path) : > /tmp/stop-path; wait $PP; rm -f /tmp/stop-path; ;; esac; }
refused() {                             # NAME share file: bob, now and after everything that was on its way is through
    for w in 0 8; do sleep $w; o=$(smb //$H/$2 -U "$BO" -c "get $3 -"); case $o in *public*|*"getting file"*) bad=$((bad + 1)); printf 'FAIL %s: still there after %s s\n   %s\n' "$1" "$w" "$o" ;; *) ok=$((ok + 1)) ;; esac; done; }
for s in running starting waiting path; do
    back; like "$s: bob is in" "$(smb //$H/Photos -U "$BO" -c 'get bob644 -')" public
    into $s; yes "$s: bob is taken off the folder" "$(F ana 'set\nPhotos\n/home/ana/Photos\nrw\n\n0')" "OK fileshare.saved"; refused "$s, a person" Photos bob644; out $s
    unlike "$s: ana isn't" "$(smb //$H/Photos -U "$AN" -c ls)" NT_STATUS
    back; into $s; yes "$s: the folder is no longer shared" "$(F ana 'remove\nGone')" "OK fileshare.saved"; refused "$s, a folder" Gone g.txt; out $s
    back; into $s; yes "$s: bob's password goes" "$(R ana fileshare-password 'remove\nbob')" "OK fileshare.saved"; refused "$s, a password" Photos bob644; out $s
    back; into $s; yes "$s: off" "$(R ana fileshare-set off)" "OK fileshare.off"; refused "$s, off" Photos bob644; yes "$s: stays off" "$(systemctl show -p ActiveState --value lordos-fileshare | sed s/failed/inactive/) $(port)" "inactive 0"; out $s
    R ana fileshare-set on >/dev/null
done
back
( echo 'get bob644 /tmp/c1'; sleep 5; echo 'get bob644 /tmp/c2' ) | timeout 20 smbclient //$H/Photos -U "$BO" > /tmp/conn 2>&1 & C=$!
sleep 2; yes "connected: bob is taken off" "$(F ana 'set\nPhotos\n/home/ana/Photos\nrw\n\n0')" "OK fileshare.saved"; wait $C
yes "his open connection reads nothing more" "$([ -s /tmp/c1 ] && echo before) $([ -s /tmp/c2 ] && echo after)" "before "
part "two actions at once"
back
for i in $(seq 8); do F ana "set\nPhotos\n/home/ana/Photos\nrw\n$([ $((i % 2)) = 0 ] && echo bob:ro)\n0" > /tmp/par$i & R bob fileshare-devices recent > /tmp/parb$i & done; wait
yes "each one whole" "$(cat /tmp/par[1-8] /tmp/parb[1-8] | sort | uniq -c | tr -s ' ')" " 16 OK fileshare.saved"
yes "no note left, and it runs" "$(ls /etc/lordos/fileshare | grep -c pending) $(state)" "0 active"
back
F ana 'remove\nGone' >/dev/null; rm -f $D/slow.conf; rmdir $D; systemctl daemon-reload

rm -f /run/lordos/same-as-login.*
part "networks"
# something talks to that router, as anything on the computer does with the network it uses; without it the kernel doesn't
# know its hardware address and the network isn't recognised (docs/FOLDER-SHARING.md section 11.2, "Limits")
talk() { python3 -c 'import socket,sys; socket.socket(2,2).sendto(b"x",(sys.argv[1],9))' $1; sleep 1; }
snet() { cut -d' ' -f1-3 /run/lordos-fileshare-net/state 2>/dev/null | sort | tr '\n' ';'; }
seen() { awk '$2 == "new" { printf "\\n%s", $4 }' /run/lordos-fileshare-net/state; }     # the ids of what is on the screen
here_too() { R ana fileshare-set "on$(seen)"; }
wait_for() { for _ in $(seq 40); do [ "$(eval "$2")" = "$3" ] && break; sleep 0.25; done; yes "$1" "$(eval "$2")" "$3"; }
W=$(systemctl show -p MainPID --value lordos-fileshare-net)
yes "lord-sharenet: nobody, no capability" "$(grep -E '^(CapPrm|CapEff|CapBnd|CapAmb|NoNewPrivs)' /proc/$W/status | tr -s '\t\n' '  ') $(awk '/^Uid/ { print ($2 > 60000 && $2 < 65535) ? "own" : $2 }' /proc/$W/status)" "CapPrm: 0000000000000000 CapEff: 0000000000000000 CapBnd: 0000000000000000 CapAmb: 0000000000000000 NoNewPrivs: 1  own"
yes "no home, no list but the one it is given" "$(nsenter -t $W -m sh -c 'ls /home | wc -l') $(ls -ld /run/lordos-fileshare-net | cut -c1-10)" "0 drwxr-xr-x"
yes "the state" "$(snet)" "here 1;wired known -;"
yes "it says no address" "$(grep -ciE '([0-9]+\.){3}|fe80|52:?54:?00|52:?55:?0a' /run/lordos-fileshare-net/state)" 0
yes "the list is root's" "$(stat -c '%U %a' /etc/lordos/fileshare/networks)" "root 600"
kill -9 $W; sleep 0.4; yes "it dies: smbd stops with it" "$(port)" 0
wait_for "and comes back with it" state active
echo garbage > /etc/lordos/fileshare/networks; systemctl restart lordos-fileshare-net; sleep 3
yes "a list that can't be read: paused" "$(state) $(snet)" "inactive here 0;wired new -;"
systemctl start lordos-fileshare 2>/dev/null; yes "and it can't be started by hand" "$(state)" inactive
yes "without saying which network" "$(R ana fileshare-set on)" "ERR fileshare.networkChanged"
yes "share here" "$(here_too)" "OK fileshare.onWired"; yes "it is on" "$(state)" active
ip route del default; ip neigh flush all 2>/dev/null
wait_for "no router any more: paused" state inactive
wait_for "it says why" snet "here 0;wired router -;"
yes "and can't be turned on" "$(R ana fileshare-set on)" "ERR fileshare.networkUnknown"
yes "which leaves it as it was: on, paused" "$(systemctl is-enabled lordos-fileshare-net) $(state)" "enabled inactive"
networkctl renew "$(ip -o link | grep -i 52:54:00:52:80:01 | cut -d: -f2 | tr -d ' ')" 2>/dev/null; systemctl restart systemd-networkd
wait_for "the router is back: on by itself" state active
if [ "$FILESHARE_LINKS" = 1 ]; then     # the host plugs a second card in and out: it waits for a word from here
    ask() { echo "ASK $1" > /dev/ttyS0; echo "ASK $1" >> /tmp/asked; }
    ask "nicb on"; wait_for "a cable to another network: paused" state inactive; yes "within" "$(port)" 0
    wait_for "its router isn't known until something talks to it" snet "here 0;wired known -;wired router -;"; talk 10.71.0.2; wait_for "both are told" snet "here 0;wired known -;wired new -;"
    OLD=$(seen); yes "share here too" "$(sleep 2; here_too)" "OK fileshare.onWired"; yes "on in both" "$(state) $(snet)" "active here 1;wired known -;wired known -;"
    ask "nicb off"; sleep 3; yes "unplugged: still on" "$(state)" active
    ask "nicc on"; wait_for "a third one: paused" state inactive
    talk 10.72.0.2; wait_for "it is told" snet "here 0;wired known -;wired new -;"
    yes "the button of an older notice, about the other one" "$(R ana fileshare-set "on$OLD")" "ERR fileshare.networkChanged"
    yes "nothing was approved" "$(state) $(snet)" "inactive here 0;wired known -;wired new -;"
    ask "nicc off"; wait_for "unplugged: on by itself" state active
    ask "nicb on"; sleep 4; talk 10.71.0.2; wait_for "the second one again: on" state active
    ask "nicb off"; sleep 2
    R ana fileshare-set off >/dev/null; R ana fileshare-set on >/dev/null
    ask "nicb on"; wait_for "turned off and on without it: it isn't known any more" state inactive
    ask "nicb off"; wait_for "back" state active
fi

part "Wi-Fi: a real access point and a copied name (mac80211_hwsim)"
if modprobe mac80211_hwsim radios=2 2>/dev/null && command -v hostapd >/dev/null; then
    sleep 1
    systemctl stop wpa_supplicant 2>/dev/null
    PH=$(ls /sys/class/ieee80211 | tail -1); AP=$(ls /sys/class/ieee80211/$PH/device/net); ST=$(ls /sys/class/net | grep '^wlan' | grep -v "^$AP$" | head -1)
    ip netns add ap; iw phy $PH set netns name ap; ip netns exec ap ip link set $AP up
    # ap NAME BRIDGE-MAC security…: the access point comes up with that name, that router
    apup() { ip netns exec ap ip link set $AP down; ip netns exec ap ip link set $AP address $2; { printf 'interface=%s\ndriver=nl80211\nssid=%s\nhw_mode=g\nchannel=1\n' $AP "$1"; shift 2; printf '%s\n' "$@"; } > /tmp/ap.conf
        ip netns exec ap hostapd -B -P /tmp/ap.pid /tmp/ap.conf > /tmp/ap.log 2>&1; ip netns exec ap ip addr replace 192.168.77.1/24 dev $AP; }
    apdown() { kill "$(cat /tmp/ap.pid)" 2>/dev/null; sleep 1; }
    join() { { printf 'network={\n ssid="%s"\n scan_ssid=1\n' "$1"; shift; printf ' %s\n' "$@"; echo '}'; } > /tmp/st.conf; wpa_supplicant -B -i $ST -c /tmp/st.conf -P /tmp/st.pid > /tmp/st.log 2>&1
        for _ in $(seq 40); do iw dev $ST link | grep -q Connected && break; sleep 0.5; done; ip addr replace 192.168.77.2/24 dev $ST; ip route replace default via 192.168.77.1 dev $ST metric 3000; talk 192.168.77.1; iw dev $ST link | grep -c Connected; }
    leave() { kill "$(cat /tmp/st.pid)" 2>/dev/null; sleep 1; ip addr flush dev $ST; ip link set $ST down; }
    WPA2='wpa=2 wpa_key_mgmt=WPA-PSK rsn_pairwise=CCMP wpa_passphrase=the-home-key'
    wait_for "on before it" state active
    apup Home 02:00:00:aa:00:01 $WPA2; yes "joined Home" "$(join Home 'psk="the-home-key"')" 1
    wait_for "a Wi-Fi with a password, new: paused" state inactive; wait_for "told by its name" "snet | grep -c 'wifi new 486f6d65'" 1
    yes "share here too" "$(here_too)" "OK fileshare.onWifi name=Home"; yes "on" "$(state)" active
    leave; apdown; sleep 1
    apup Home 02:00:00:aa:00:01; yes "the same name and router, open" "$(join Home key_mgmt=NONE)" 1
    wait_for "paused" state inactive; wait_for "it is not the same" "snet | grep -c 'wifi open 486f6d65'" 1
    yes "nor can it be turned on" "$(R ana fileshare-set on)" "ERR fileshare.networkOpen name=Home"
    leave; apdown; sleep 1
    apup Home 02:00:00:aa:00:01 'wpa=2 wpa_key_mgmt=WPA-PSK rsn_pairwise=CCMP wpa_passphrase=another-key'; yes "the same name with a password that isn't it: never connected" "$(join Home 'psk="the-home-key"')" 0
    leave; apdown; sleep 1
    apup Home 02:00:00:bb:00:02 $WPA2; yes "the name, the password and another router" "$(join Home 'psk="the-home-key"')" 1
    wait_for "paused" state inactive
    leave; apdown; sleep 1; wait_for "gone: on" state active
    apup Home 02:00:00:aa:00:01 $WPA2; yes "home again" "$(join Home 'psk="the-home-key"')" 1
    sleep 4; yes "on, with nobody asking" "$(state) $(snet | grep -c "wifi known 486f6d65")" "active 1"
    leave; apdown; ip netns del ap; sleep 1; rmmod mac80211_hwsim 2>/dev/null
else echo "   (no mac80211_hwsim or hostapd here: not tried)"; fi

part "ten wrong passwords"
for i in $(seq 10); do smb //$H/Work -U bob%wrong$i -c ls >/dev/null; done
like "blocked with the right one" "$(smb //$H/Work -U "$BO" -c ls)" LOCKED_OUT
unlike "ana isn't" "$(smb //$H/Photos -U "$AN" -c ls)" NT_STATUS
yes "a new password" "$(sleep 1; W bob another-of-bob)" "OK fileshare.saved"
unlike "lifts the block" "$(smb //$H/Work -U bob%another-of-bob -c ls)" NT_STATUS

part "addresses"
ip netns add c; ip link add v0 type veth peer name v1 netns c; ip link set v0 up; ip netns exec c ip link set v1 up
for n in 10.9.0 203.0.113; do ip addr add $n.1/24 dev v0; ip netns exec c ip addr add $n.2/24 dev v1; done
ip -6 addr add 2001:db8:9::1/64 dev v0 nodad; ip netns exec c ip -6 addr add 2001:db8:9::2/64 dev v1 nodad
sleep 1
N() { ip netns exec c timeout 15 smbclient "//$1/Photos" -U "$AN" -t 4 -c 'get bob644 -' 2>&1; }
like "a private address" "$(N 10.9.0.1)" public
like "a public one" "$(N 203.0.113.1)" TIMEOUT
like "a public IPv6 one" "$(N 2001:db8:9::1)" TIMEOUT
mkdir -p /tmp/cifs
printf 'username=ana\npassword=sharing %% ana ñ\n' > /tmp/cred; chmod 600 /tmp/cred
if mount -t cifs -o "credentials=/tmp/cred,vers=3.1.1,seal,iocharset=utf8" //127.0.0.1/Photos /tmp/cifs 2>/dev/null; then
    yes "the kernel's client, encrypted" "$(cat /tmp/cifs/bob644; dd if=/dev/zero of=/tmp/cifs/big bs=1M count=64 2>/dev/null; stat -c '%s %U' $P/big)" "public
67108864 ana"
    umount /tmp/cifs
else echo "   (no cifs client in this kernel)"; fi

ip link del v0; ip netns del c

part "accounts that go"
yes "carla is on ana's" "$(W carla sharing-of-carla >/dev/null; F ana 'set\nPhotos\n/home/ana/Photos\nrw\nbob:ro,carla:rw\n0')" "OK fileshare.saved"
BU=$(id -u bob); userdel -r bob 2>/dev/null
"$B/fileshare-cli" ana user-gone "$BU" bob >/dev/null; yes "bob's things go" "$?" 0
S=$(A ana fileshare-status)
unlike "no share of bob's" "$S" '"owner":"bob"'
unlike "nor his name on ana's" "$S" '"bob"'
useradd -m -u "$BU" -s /bin/bash bob
like "a new bob has no password" "$(smb //$H/Photos -U bob%another-of-bob -c ls)" NT_STATUS
yes "ana's still work" "$(smb //$H/Photos -U "$AN" -c 'get bob644 -' | head -1)" public

part "off"
( sleep 5 ) | timeout 10 smbclient //$H/Photos -U "$AN" >/tmp/o 2>&1 & sleep 1
yes "off with somebody connected" "$(R ana fileshare-set off)" "OK fileshare.off"
yes "no port, no mount, no announcement" "$(port) $(mounts) $(ls /etc/avahi/services | grep -c fileshare) $(systemctl is-enabled lordos-fileshare-net 2>&1)" "0 0 0 disabled"
yes "the folders are whole" "$(ls $P | tr '\n' ' ')" "a.txt big bob600 bob644 d in link ren.txt usb "
yes "on again: folders and passwords were kept" "$(R ana fileshare-set on)" "OK fileshare.onWired"
like "works" "$(smb //$H/Photos -U "$AN" -c 'get bob644 -')" public
yes "removing the last folders turns it off" "$(F ana 'remove\nPhotos'; F ana 'remove\nHandouts'; [ -n "$DISK" ] && F ana 'remove\nBtr' >/dev/null; state)" "OK fileshare.saved
OK fileshare.saved
inactive"

part "gone"
F ana 'set\nPhotos\n/home/ana/Photos\nrw\n\n0' >/dev/null; R ana fileshare-set on >/dev/null
# what a break-in to smbd could leave in its own folder
setpriv --reuid lordos-share --regid lordos-share --clear-groups sh -c 'mkdir -p /var/lib/lordos-fileshare/a/b; ln -s /home/ana /var/lib/lordos-fileshare/a/b/home; ln -s /etc /var/lib/lordos-fileshare/etc'
yes "removed with Samba still here: its masks stay" "$(R ana fileshare-remove)" "OK fileshare.removedKept"
yes "masked" "$(systemctl is-enabled smbd 2>&1)" masked
yes "nothing outside was touched" "$(ls $P | wc -l) $(test -e /etc/passwd && echo y)" "9 y"
dpkg --purge samba samba-common-bin >/dev/null 2>&1
yes "removed" "$(R ana fileshare-remove)" "OK fileshare.removed"
umount /run/netns 2>/dev/null; snap > /tmp/after
diff /tmp/before /tmp/after | grep -v 'samba\|/ucf\|smb\|nmb\|winbind\|passwd\|shadow\|group\|subuid\|subgid\|gshadow\|/etc$\|^---\|^[0-9]' > /tmp/left
yes "the machine is as it was" "$(cat /tmp/left)" ""
[ -s /tmp/left ] || true
echo "fileshare_vm: $ok checks passed, $bad failed"
[ $bad = 0 ]
