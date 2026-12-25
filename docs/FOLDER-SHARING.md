# Sharing folders on the local network (GitHub #528)

**Status: approved by the maintainer on 2026-12-22. Stages 0 to 2 are built and in development: no release has it.** It
ships in the version after 0.8.10.4. What has been tried, and on what, is in section 4.3; Windows, macOS, phones and
arm64 have not. It lives in Settings → Sharing and is handled the way SSH is there today ([REMOTE.md](REMOTE.md), "Remote
login (SSH)"). The security exception is in `AGENTS.md`, "Folder sharing (GitHub #528)"; where the two differ,
`AGENTS.md` wins.

The maintainer's four decisions (section 19): `smbd` never runs as root; the sharing password is separate from the login
password; guests only read and are off by default; and sharing pauses by itself away from the network where it was
turned on, from the first version that ships.

LordOS is already an SMB **client**: Files → Network finds shares (`lord-lan`) and mounts them (`share-mount`,
[FILES.md](FILES.md), "Network"). This is the other direction: a **server**, so that Windows, macOS, Linux and phones
open a folder of this computer.

## 1. Summary

| Question | Answer |
|---|---|
| Engine | Debian's Samba, installed on demand by the package engine. Not ksmbd, not our own |
| How it runs | LordOS's own unit, `lordos-fileshare.service`, as the unprivileged system user `lordos-share`, **never as root**. Debian's `smbd`, `nmbd` and `samba-ad-dc` stay masked |
| What it can see | Only the shared folders, each brought in as an id-mapped mount. The rest of every home is not in its view |
| Who sets it up | Administrators, as with SSH. An administrator shares only folders of their own |
| Who connects | People with an account on this computer, each with a **sharing password** that is not their login password |
| Guests | Off by default, per folder, read only |
| Protocol | SMB 3 and encryption by default; an "older devices" choice goes down to SMB 2.1, signed. Never SMB 1 |
| Network | Private and link-local addresses only, enforced by the kernel on the unit's cgroup |
| Other networks | Sharing pauses by itself away from the network where it was turned on |
| New root code | Seven closed `admin.c` actions and one small mount helper started only by the unit |
| New unprivileged code | `lord-sharenet`, which recognises the network (section 11.2) |
| New linked libraries | None |

## 2. What was asked

The request (#528) asks for: sharing from Files' context menu, a switch in Settings → Sharing, a place to manage the
folders, read-only or read and write, sign-in and optional guests, and being found by Linux and Windows computers. A
follow-up comment on the issue is about LordOS as a client (reaching other computers' shares), which works already.

Everything asked is covered, with two differences: guests can only read, and Windows' Network window doesn't list the
computer until stage 4 (typing its address works from the start).

## 3. What the person sees

All of it is in **Settings → Sharing**, after "Remote login (SSH)".

```
 Folder sharing
┌──────────────────────────────────────────────────────────────────────┐
│ Share folders on the local network                           [ off ] │
│ Other computers open the folders you choose. The first time, LordOS  │
│ installs Samba (about 9 MB).                                         │
└──────────────────────────────────────────────────────────────────────┘
```

1. **She turns it on.** With no folder chosen yet, the page asks for the folder and the password first; the switch
   goes on at the end. The first time, "Installing…" as with SSH.
2. **Add folder…** opens the file picker. A folder that can't be shared says why ("This folder holds LordOS's own
   settings", "Choose a folder inside your home, not the home itself").
3. **A sheet for the folder:**

```
┌ Share "Photos" ──────────────────────────────────────────────────────┐
│ Name on the network   [ Photos            ]                          │
│ You                   ( Read only | ● Read and write )               │
│ Other people here     Bob            ( No | ● Read only | Write )    │
│                       Carla          ( ● No | Read only | Write )    │
│ Guests, no password   [ off ]                                        │
│                                                                      │
│ Everything inside this folder is shared, hidden files too.           │
│                                             [ Cancel ]  [ Share ]    │
└──────────────────────────────────────────────────────────────────────┘
```

4. **The sharing password**, once per person, in two secret fields: "This is not the password you sign in with. Other
   computers will ask for it." The same text as the login password is refused.
5. **On:**

```
 Folder sharing
┌──────────────────────────────────────────────────────────────────────┐
│ Share folders on the local network                            [ on ] │
│                                                                      │
│ From Windows           \\192.168.1.20                                │
│ From macOS or Linux    smb://lordos-pc.local                         │
│ User name              ana                                           │
│                                                                      │
│ Shared folders                                                       │
│   Photos       ~/Pictures/Photos      read and write · Bob reads     │
│   Handouts     ~/Documents/Handouts   read only · guests             │
│                                          [ Add folder… ]             │
│                                                                      │
│ Passwords      Ana  set        [ Change ]                            │
│                Bob  not set    [ Set… ]                              │
│                                                                      │
│ Devices        ( ● Recent, encrypted | Older too )                   │
│ Connected now  192.168.1.34, 192.168.1.51                            │
│                                          [ Remove folder sharing… ]  │
└──────────────────────────────────────────────────────────────────────┘
```

6. **On another network** the switch stays on and the page says "Paused: this isn't a network where you share", with
   the network's name and **Share here too**. A notice says it once per network; a click on it opens this page, and only its
   button says yes.
7. **Files** (stage 3): "Share on the Network…" in a folder's menu only opens this page with the folder filled in. It
   changes nothing by itself, so Files gets no new power. A shared folder shows a small badge.

Someone who isn't an administrator sees the switch's state and the administrator note, as on the SSH section. All
text goes through `t()` in every language of `assets/locales`.

## 4. The engine

| | Debian's Samba | ksmbd | Our own server |
|---|---|---|---|
| Where the parser of hostile bytes runs | a user process, which we can run without root and with only the shared folders in view | the kernel ([kernel documentation](https://docs.kernel.org/filesystems/smb/ksmbd.html): file operations in the kernel, accounts and RPC in `ksmbd.mountd`) | a sandboxed process of ours |
| What a hole costs | the shared folders and the sharing password hashes | the whole computer. For example, [CVE-2025-37899](https://security-tracker.debian.org/tracker/CVE-2025-37899) was a use-after-free in its session code | the shared folders |
| Updates | Debian security (DSAs), through the Store | a kernel update and a restart | ours to find and fix |
| Compatibility | the reference outside Windows | good, narrower | years of work: leases, locking, durable handles, macOS's and Office's habits |
| Size | 8 packages, 9.2 MB to download (amd64, measured 2026-12-22, no Recommends) | small tools package | none |

**Recommendation: Debian's Samba**, unmodified and linked by nothing of LordOS, the same relation as with
OpenSSH. ksmbd is faster, but it puts this parser in the kernel. Our own server would be the largest
network-facing parser in LordOS for no gain a person would notice. NFS and WebDAV were left out: NFS has no per-person
password and Windows Home has no client; WebDAV is awkward in Windows.

Samba is not free of open issues: on 2026-12-22 Debian's tracker listed several for trixie without a DSA
([tracker](https://security-tracker.debian.org/tracker/source-package/samba)). That is why the design below assumes
`smbd` will be broken into some day and limits what that gives.

### 4.1 Why not simply turn on Debian's smbd

The SSH way (install, one drop-in, `systemctl enable`) would be wrong here:

- Debian's `smbd.service` runs **as root**, without a sandbox.
- Its default `smb.conf` shares `[homes]`, printers and lets `usershare` guests in. We would be editing a file that
  belongs to Debian and to whoever runs Samba by hand.
- The package starts `smbd` and `nmbd` when it is installed, before anything of ours is written.

So LordOS masks Debian's units before installing, and runs the same `/usr/sbin/smbd` from its own unit with its own
configuration, state and passwords. `/etc/samba` and `/var/lib/samba` are never read or written.

### 4.2 smbd without root: tried

Samba has a non-root mode, and in it one process can't become each user. Two pieces make that a gain:

- every share says `force user = lordos-share`, so all file work happens as one unprivileged user;
- each shared folder is mounted for the service with an **id-mapped mount** that swaps the owner's uid with
  `lordos-share`'s. What a visitor writes belongs to the folder's owner on disk; files of any other user in that
  folder can't be read unless everyone may read them.

Tried on 2026-12-22 on the development machine with Debian's 4.22.11 packages unpacked in a scratch folder, in a
network namespace, on port 4445, with `smbclient` as the client:

| Check | Result |
|---|---|
| `smbd` as an ordinary user, share list, read, write, overwrite, rename, delete | works |
| `pdbedit -t -a` as that user, password on standard input | works (`smbpasswd -a` refuses: it wants root) |
| Two people with their own passwords; one may only read | the second one's write is refused |
| Wrong password; nobody; a link to `/etc/passwd` | refused |
| Too many wrong passwords (`pdbedit -P`) | the account is blocked, also with the right password |
| SMB 1 | refused; no common protocol |
| A share with `smb encrypt = required` and a client that stops at SMB 2.1 | refused |
| Guest read on a guest share; guest write; guest on another share | works; refused; refused |
| Guest from a client that insists on signing | refused, as Windows 11 24H2 does |
| `guest account` the same user as `force user` | **overwriting existing files is refused** for people with a password too. `guest account = nobody` fixes it |
| Id-mapped mount (tmpfs, `mount -o X-mount.idmap`): a file written through it | belongs to the owner outside; another user's 0600 file can't be read |

The configuration of section 6.1 was run as written (paths and port aside).

A stale `smbd.pid` stopped the next start once, so lock, cache and pid folders go under `/run` and start empty.

### 4.3 On a machine: tried

On 2026-12-22, on a local virtual machine (Debian 13, kernel 6.12, systemd 257, Samba 4.22.11, amd64), with the units as
they are, port 445, ext4 and btrfs, as real root. The clients were `smbclient`, the kernel's `cifs` and Linux network
namespaces. `server/tests/fileshare_vm.sh` does all of it again on a throw-away machine: the table above through the real
actions, Debian's packages installed with port 445 staying closed, changes and revocations while the service is starting,
crashed or connected, folders swapped for links, networks plugged in and out, Wi-Fi with a copied name, accounts removed,
and the machine compared before and after.

Again on 2026-12-24 on a virtual machine of another host (Debian's cloud image with kernel 6.12.122): 257 checks passed, the Passwords vault's folder and open safes among them.
Also there, by hand: sharing back by itself after a restart, the `lordos` package's trigger after a Samba update, and its
removal with Samba installed (section 13).

It needed three corrections to the design (section 16), none of them a new privilege. It also showed that:

- systemd takes a service's run folder away a moment **after** a stop has answered, so `pdbedit` and `testparm` have a
  folder of their own for their locks;
- `pdbedit` can't add an account that is switched off: `-a` always leaves it usable. So it is the last step (section 6.2).

**Not tried:** a real Windows, macOS, phone, television or scanner; arm64; a system that isn't Debian 13.

**If stage 0 fails** on something that can't be fixed, the work stops and comes back to the maintainer. Running
`smbd` as root is not a fallback: the approval says never.

## 5. The service

`/usr/lib/systemd/system/lordos-fileshare.service` (`packaging/systemd/`), shipped by the `lordos` package, off:

```ini
[Unit]
Description=LordOS folder sharing (Settings → Sharing)
Documentation=https://github.com/lordbasex/LordOS/blob/main/docs/FOLDER-SHARING.md
# only while lord-sharenet is alive and says that every network is a known one; it is what stops this on any other
BindsTo=lordos-fileshare-net.service
After=network.target local-fs.target lordos-fileshare-net.service
# off in Settings is off: it can't be started by hand either
ConditionPathExists=/etc/systemd/system/multi-user.target.wants/lordos-fileshare-net.service
ConditionPathExists=/run/lordos-fileshare-net/here
# a change left halfway (the helper was killed, the power went): off until the next change in Settings puts it right
ConditionPathExists=!/etc/lordos/fileshare/pending
ConditionPathExists=/etc/lordos/fileshare/smb.conf
ConditionPathExists=/usr/sbin/smbd
# one that keeps crashing stays down, until the next change in Settings. The .path unit asks about three times for each start
StartLimitIntervalSec=60
StartLimitBurst=50

[Service]
Type=notify
NotifyAccess=main
User=lordos-share
Group=lordos-share
ExecStartPre=+/usr/lib/lordos/bin/lord-sharemount up
ExecStart=/usr/sbin/smbd --configfile=/etc/lordos/fileshare/smb.conf --foreground --no-process-group --debug-stdout
ExecStopPost=+/usr/lib/lordos/bin/lord-sharemount down
# no Restart=: lordos-fileshare.path starts it again as soon as it ends, and the two together would use up the limit above
StateDirectory=lordos-fileshare
StateDirectoryMode=0700
# only the locks: the shared folders are mounted beside them, in s/, and systemd's cleaning never goes there
RuntimeDirectory=lordos-fileshare/lock
RuntimeDirectoryMode=0755

AmbientCapabilities=CAP_NET_BIND_SERVICE
CapabilityBoundingSet=CAP_NET_BIND_SERVICE
NoNewPrivileges=yes
ProtectSystem=strict
ProtectHome=yes
InaccessiblePaths=-/media -/mnt -/srv -/boot -/run/dbus -/run/lordos -/var/log
# Samba answers "which accounts are there?" (SAMR, LSA, netlogon) to anybody, with no password, and "restrict anonymous"
# would take the list of shares away with it. This program is the one that answers: without it nobody asks
InaccessiblePaths=-/usr/libexec/samba/rpcd_lsad
PrivateTmp=yes
PrivateDevices=yes
PrivateIPC=yes
ProtectProc=invisible
ProtectKernelTunables=yes
ProtectKernelModules=yes
ProtectKernelLogs=yes
ProtectControlGroups=yes
ProtectClock=yes
ProtectHostname=yes
RestrictNamespaces=yes
RestrictRealtime=yes
RestrictSUIDSGID=yes
LockPersonality=yes
MemoryDenyWriteExecute=yes
RestrictAddressFamilies=AF_UNIX AF_INET AF_INET6 AF_NETLINK
SystemCallArchitectures=native
# refused calls get an answer instead of killing smbd: it asks for disk quotas (quotactl) and goes on without them
SystemCallFilter=@system-service
SystemCallFilter=~@resources @privileged @keyring
SystemCallErrorNumber=EPERM
SocketBindDeny=any
SocketBindAllow=tcp:445
IPAddressDeny=any
IPAddressAllow=127.0.0.0/8 ::1 10.0.0.0/8 172.16.0.0/12 192.168.0.0/16 169.254.0.0/16 fc00::/7 fe80::/10
TasksMax=512
MemoryHigh=512M
MemoryMax=1G
# no [Install]: lordos-fileshare.path starts it
```

It has no `[Install]`: section 11.2 says what starts it.

The shares are mounted under `/run/lordos-fileshare/s/<n>`. smbd starts its own RPC helpers
(`/usr/libexec/samba/samba-dcerpcd`, `rpcd_*`) to answer "what do you share?", so the unit can't forbid exec; they stay
in the same sandbox.

When Samba is updated, a trigger of the `lordos` package restarts the service, so a security fix is the one that runs
(Debian's own restart does nothing: its unit is masked).

`lordos-share` is a system user with no home, no shell and no other group, made by `systemd-sysusers` from a file the
package ships (`/usr/lib/sysusers.d/lordos-fileshare.conf`). A migration runs it on an update.

### 5.1 `lord-sharemount` (new root helper)

A small C program, libc only, started by the unit and by nothing else. Its one argument is `up` or `down`. It reads
only `/etc/lordos/fileshare/shares` (root's regular file, not a link, not writable by group or others).

First of all it enters PID 1's mount namespace: systemd gives a unit's `+` lines a namespace of their own, where a mount
would vanish with the process. From there on every name (the list, the homes, the folders) is looked up, checked, opened
and mounted in that one namespace. It refuses to go on while a change is halfway (section 6.2).

`up`, for each share:

1. In a child with the **owner's** uid, gid and groups, it opens the folder with `openat2`
   (`RESOLVE_NO_SYMLINKS | RESOLVE_NO_MAGICLINKS`, `O_DIRECTORY`), so root never follows a path a user controls.
2. It checks again everything in section 7: the owner, the inode recorded when it was shared, the file system and the
   deny list. A share that fails is skipped and reported as unavailable; the others go on.
3. From that descriptor: `open_tree(OPEN_TREE_CLONE)` **without** `AT_RECURSIVE` (disks mounted inside are not
   brought along, and as the mount is private neither are the ones mounted later), `mount_setattr` with the owner→`lordos-share` id map, `nosuid`, `nodev`, `noexec`, and read-only
   when nobody may write, then `move_mount` to `/run/lordos-fileshare/s/<n>`. No path is looked up twice.

`down` unmounts what is under that fixed folder. It runs no program and opens no socket.

## 6. The root actions

In a new `server/src/share/fileshare_admin.c`, table `FILESHARE_ADMIN_ACTIONS`. **Administrators only, none is
`A_ANYONE`.** Arguments are lines; a wrong count, an extra line, a NUL or an over-long line is `admin.invalidArgument`.

| Action | Argument | What it does |
|---|---|---|
| `fileshare-prepare` | none | Refuses with `fileshare.otherSamba` if Samba is already in use here (section 12). Else links `smbd`, `nmbd`, `samba-ad-dc` and `winbind` `.service` in `/etc/systemd/system` to `/dev/null` where nothing is there yet, and notes which ones it made |
| `fileshare-set` | `on` or `off`; while it is on, `on` and the ids of the networks shown (section 11.2) | on: needs smbd, at least one share and a password for its owner; writes the configuration, checks it, remembers the networks connected now (section 11.2), `systemctl enable --now` of the two units of section 11.2 and the announcement. Sent while it is on, it adds the networks connected now ("Share here too"), only if every new one is among those ids. The answer names them. off: `disable --now`, announcement removed |
| `fileshare-folder` | `set`, name, path, `ro`\|`rw`, people, `0`\|`1` (guests) — or `remove`, name | adds, changes or removes one share of the **calling** user |
| `fileshare-password` | `set`, user, password — or `remove`, user | the sharing password of a person's account (uid 1000–59999) |
| `fileshare-devices` | `recent` or `older` | section 9 |
| `fileshare-status` | none | read only: on, paused or off, the shares and whether each is available, who has a password (never a hash), the devices choice |
| `fileshare-remove` | none | section 13 |

Installing Samba is not one of them. The page calls the existing `pkg-install samba`, as SSH does, between
`fileshare-prepare` and `fileshare-set`.

**Programs, all at fixed paths with fixed arguments:** `/usr/bin/systemctl`, `/usr/bin/testparm`, `/usr/bin/pdbedit`
(as `lordos-share`, never root). No shell. The only text from the person in an argv is an account name already found
in `/etc/passwd`.

### 6.1 The configuration

`smb.conf` is built from a fixed text and the closed fields above (the notes after `;` are for this page only). No field takes free Samba syntax, and there is no
"extra options" box. After writing it, `testparm -s` must accept it, or the old file goes back.

```ini
[global]
   server role = standalone server
   server string = LordOS
   disable netbios = yes
   smb ports = 445
   server min protocol = SMB3_00          ; SMB2_10 with "older"
   server signing = mandatory
   ntlm auth = ntlmv2-only
   map to guest = Never                   ; Bad User only while a share has guests
   guest account = nobody
   passdb backend = tdbsam:/var/lib/lordos-fileshare/passdb.tdb
   private dir = /var/lib/lordos-fileshare
   state directory = /var/lib/lordos-fileshare
   lock directory = /run/lordos-fileshare/lock
   cache directory = /run/lordos-fileshare/lock
   pid directory = /run/lordos-fileshare/lock
   ncalrpc dir = /run/lordos-fileshare/lock/ncalrpc
   usershare max shares = 0
   load printers = no
   printing = bsd
   printcap name = /dev/null
   disable spoolss = yes
   multicast dns register = no
   smb3 unix extensions = no
   veto files = /*.safe/
   wide links = no
   follow symlinks = no
   log level = 1

[Photos]
   path = /run/lordos-fileshare/s/1
   valid users = ana bob
   read only = yes
   write list = ana
   force user = lordos-share
   create mask = 0644
   directory mask = 0755
   smb encrypt = required                 ; desired with "older" and on a share with guests
```

Encryption is required per share and not for the whole server on purpose: the list of shares must be readable by
clients that only sign, and `lord-lan`'s own reader is one of them. LordOS must be able to open LordOS's shares.

### 6.2 Whole or off

A change is made of several steps, and the helper can be killed, or the power can go, between any two. Every action that
changes something, one at a time on the whole computer (a lock):

1. notes it in `/etc/lordos/fileshare/pending`, on the disk. From then on nothing starts smbd: its unit has
   `ConditionPathExists=!` on that file and `lord-sharemount` looks again;
2. stops the service whatever state it seems to be in, also one that was starting or waiting to be restarted after a
   crash, and goes on only when its state is one of rest and its control group holds no process. So once a change is
   made, nobody is being served with what was there before;
3. makes the change, each file whole; the configuration is tried with `testparm` first;
4. removes the note, and starts the service again if sharing is on.

If a step fails in a way that can't be taken back, or the helper dies, sharing is **off** and the note stays. The next
action finds it, takes back or finishes what it names, and leaves sharing off for the person to turn on.

**A password** is added last, after the old one is gone and with the limit on guessing already there: `pdbedit -a` writes
the account, its password and that it may be used in one transaction, so there is nothing to finish after it. **If
anything fails, that person has no sharing password** and is told so: never the old one still working without a word,
never one half made. If even that can't be made sure of, sharing is off and the message says it.

`build/fileshare-admin-test` makes each step of each action fail, and kills the helper before each one, and looks at the
files, the database and what could start, then and after the next action.

### 6.3 What root checks

**Checks on the root side** (the page's own are only hints):

- **Name:** 1–32 characters of letters and digits in any language, space, `-`, `_` and `.`; not starting or ending
  with a space or a dot; valid UTF-8; no control or direction characters; not `global`, `homes`, `printers`, `print$`,
  `ipc$` or `admin$` in any case; not used already. This set has no `[`, `]`, `%`, `=`, `;`, `#`, `\`, `/`, `"` or
  line break, so a name can't become configuration.
- **Path:** absolute, at most 4095 bytes, already resolved, and everything in section 7. It is **never written to
  `smb.conf`**: Samba sees only `/run/lordos-fileshare/s/<n>`.
- **People:** up to 16 `name:ro` or `name:rw`, comma separated, each a person's account here and not the owner.
- **Guests** `1` is accepted only with `ro` for everyone.
- At most 32 shares.

**Files**, all written whole to a temporary file, `fsync` and `rename`:

| Path | Owner, mode | What |
|---|---|---|
| `/etc/lordos/fileshare/shares` | root, 0600 | the shares: number, owner's uid and name, name, path, inode, access |
| `/etc/lordos/fileshare/smb.conf` | root:lordos-share, 0640 | generated, never edited |
| `/etc/lordos/fileshare/networks` | root, 0600 | the networks where it is on (section 11.2) |
| `/etc/lordos/fileshare/masked` | root, 0600 | the masks LordOS made |
| `/etc/lordos/fileshare/pending` | root, 0600 | a change is halfway (section 6.2) |
| `/etc/avahi/services/lordos-fileshare.service` | root, 0644 | the announcement, only while on |
| `/var/lib/lordos-fileshare/` | lordos-share, 0700 | the password database and Samba's state |

## 7. Which folders

**May be shared:** a folder the calling administrator owns, inside their home. In stage 3, also inside their own disks
under `/media/<user>`.

**Never:**

- the home folder itself, `/`, or anything outside those places;
- a folder that is, lies in or **holds** a protected path: `fsops_protected_resolved` (`server/src/fsops.c`), the same
  answer Flatpak's folders and machines' shares use. Its table moves to a file without session state so that root
  checks the same list and not a copy of it;
- any path with a hidden component (`.ssh`, `.config`, `.local`, `.mozilla`…);
- the Machines library, wherever it was moved to;
- **a folder that holds the Passwords vault**, wherever the person keeps it, or the one from before a conversion
  ([PASSWORDS-KDBX.md](PASSWORDS-KDBX.md) 6.4), not to read either (`shf_vault_hit`, `fileshare.folderVault`). One
  *inside* the vault's folder may be shared, as with machines: nothing above it can be seen. If the vault's record can't
  be read, nothing is shared;
- **a folder that has the Terminal's configuration, the Backups folder or a database favorite's certificate authority**,
  wherever the person keeps them (`kept_hit`; section 7.1);
- **an open safe** ([ENCRYPTED-DISKS.md](ENCRYPTED-DISKS.md)): what is in it would leave its encryption. Safes open under
  `/media`, which is outside; one reached by another path is known by its disk's name in the kernel (`in_safe`);
- another user's folder, even one that can be read;
- a network, cloud or FUSE mount, an encrypted vault's mount, `/proc`-like file systems, or any file system on which
  the kernel refuses an id-mapped mount. Sharing someone else's server again under this computer's rules is a
  surprise nobody asked for.

**Inside a shared folder:**

- **Links** are shown but not followed (`follow symlinks = no`), even to a neighbour in the same folder. Were Samba
  tricked, the target isn't in the service's view.
- **Disks mounted inside** appear as empty folders.
- **Hidden files are shared.** The sheet says so. Hiding some would only look safe.
- **A safe's file (`*.safe`) isn't**: nobody sees, reads, changes, makes or deletes one from another computer
  (`veto files`). Written to from outside while it is open, its disk would break. A folder that has one can't be deleted
  from another computer either.
- **What arrives** can't run from the mount and never gets an executable bit.

**The deny list runs again at every start**, so a list that grows in an update applies to folders already shared. A
folder that was moved or replaced (another inode) stops being shared until the person shares it again.

### 7.1 What LordOS trusts is never where others write

The person may keep some files LordOS believes in any folder: the Passwords vault, the Terminal's configuration (a profile
types commands), the Backups folder (a restore puts back what is there) and a database favorite's certificate authority (it
says which server is the right one). A file changed while its folder was shared would be believed afterwards, when nothing
shows it was ever open. So there is one rule for all of them, and it doesn't depend on what is shared at the moment one is
used:

1. **A folder that has one isn't shared.** Root reads where they are, in the person's own files and with their rights, when
   a folder is shared and at every start (`shf_vault_hit`, `kept_hit`). This holds with sharing off or paused too: turned
   on, that folder is left out and Settings says why.
2. **None is put in a folder that is being shared.** Refused when it is chosen (`fileshare.placeShared`).
3. **It is asked again at every use**, of the whole path, link by link, and of what was opened: whoever may write in a
   folder may make a link in it lead elsewhere (`fsprotect_walk`).
4. **One found in a shared folder all the same isn't used while it is.** The Terminal's file doesn't come back afterwards
   either, because its commands run without asking anybody: the person has to choose it again.

With 1 and 2 a trusted file and a visitor never have the same folder, so none is changed from outside and believed later;
3 and 4 are for what gets past them. **What is left:** a place chosen in the very moment sharing starts (each side asks
before the other has finished) is served until the service next starts, and a file edited by hand or moved from another
program isn't seen until then.

| What | Asked (`share/shserved.h`) | Then |
|---|---|---|
| The Passwords vault | chosen, used | another folder has to be chosen (`vplace_check`) |
| The Terminal's configuration file | chosen, read, written | that place is forgotten and the Terminal goes back to its own copy, in the default one |
| The Backups folder, what holds it, or one inside it | chosen, before every copy and every restore | nothing is copied or restored, and the app says why |
| A certificate authority | saved in a favorite, every connection | not saved; no connection |

**One answer for both sides, by where things are and not by their names** (`share/shserved.c`). A bind mount, a disk mounted
twice or a link gives one folder several paths, so a path is turned into its disk and its place on that disk, from
`/proc/self/mountinfo`. lord-server can't read the list of shares, which is root's, and looks for the mounts being served
there. Root asks the same functions of the same text as it would be with the folder shared (`sh_if_shared`). Links are
followed one by one, and so are the ones directly in the folder of the backups, where this computer's own folder may be one.
Links further in aren't: somebody would have to put them by hand inside a backup.

**A backup disk that isn't open.** Where nothing can be read, the answer is "it can't be told" and nothing is shared, with one
exception: the folder that udisks leaves in `/media/<user>` when the computer restarts with the disk mounted. It counts as a
disk that isn't there, or a restart with that disk plugged in would leave every shared folder out. `leftover` (`shfolder.c`)
accepts it only when all of this is certain, following no link: every folder on its path is root's and nobody else may write
in it; it is 0700 and has no folder inside; the kernel says that it isn't a mount, and its mount and its disk are its parent's;
and it isn't the shared folder, nor above or below it, by any name. If the kernel doesn't say, it isn't one.
**Known limit:** the check runs when a folder is shared and at every start, not when a disk is opened. If the backups on a disk
opened later have a link, put there by hand, that leads into a folder already shared, that folder is served until the next
start and left out from then on. It was so already for a disk without a leftover folder. Until then Backups neither copies to
that disk nor restores from it (`bk_dest_shared`). A disk opened inside a shared folder is an empty folder for the others.

**A safe always closes:** nothing of sharing is on it. The service's own view gets the unmount from the system's, also
when the safe was open before the service started. Tried on a machine, the forced close of a sign-out too.

Limit: a program running as the person can put files into a folder they already share. It could also just send them.

## 8. Accounts and passwords

Samba can't check a login password: the protocol needs an **NT hash**, kept in Samba's own database. That hash is
MD4 without salt, so whoever steals the database tries guesses very fast. Therefore:

- The sharing password is **a different one**. Root compares it with the login password (`users_check_password`, under
  `verify_limit.h`'s limit, in a count of its own) and refuses it if they match (`fileshare.sameAsLogin`). At least 10 characters.
- The database is `lordos-share`'s, 0700, apart from `/var/lib/samba`. A break-in to smbd does reach these hashes.
  That is the main reason for a separate password.
- Changing the login password doesn't change it, and the page says so.

**How it travels:** two secret fields (`PasswordField`, [TEXT-INPUT-SECRET.md](TEXT-INPUT-SECRET.md)). A new native
`lord.fileshare.setPassword(user, handle, repeatHandle)` compares them in C (`secfield_same`) and builds the request
itself, as `lord.sshroot.password` does. The admin helper gives the text to `pdbedit -t -a` on standard input and wipes
it. It is never in an argv, a file, a log or the notice of work in progress (`quiet`). When there is no secret field
(remote desktop, on-screen keyboard) the form falls back to the ordinary password field, as every other form does;
then the text does pass through JavaScript, as documented there.

**What anyone on the network sees without a password:** that this computer shares, and the names of the shared folders
(Samba answers "what do you share?" to an anonymous session, as it does everywhere). Not what is in them, nor who has an
account here.

The second half takes a piece out of Samba. As Debian ships it, anybody gets the accounts without a password: the ones
with a sharing password (SAMR: `enumdomusers`, `querydispinfo`) and every other one (LSA: `lookupsids S-1-22-1-<uid>`).
Tried on a machine:

| | Accounts, SAMR | Accounts, LSA | List of shares without a password | Guest folders |
|---|---|---|---|---|
| Samba as it is | told | told | works | work |
| `restrict anonymous = 1` | refused | **told** | **refused** | work, if their name is known |
| `restrict anonymous = 2` | refused | refused | **refused** | work, if their name is known |
| `rpcd_lsad` out of the service's view (chosen) | refused | refused | works | work |

The list matters to LordOS too: when Files signs in to list a computer's shares it speaks up to SMB 2.1
([FILES.md](FILES.md), "Network"), and "Recent" devices start at SMB 3.0. Files on another LordOS sees these shares
because the list needs no password; with `restrict anonymous` it would see none.

Samba answers SAMR, LSA and netlogon with a program of its own, `/usr/libexec/samba/rpcd_lsad`, and the unit makes it
unreachable. It only tightens the sandbox. **What it costs:** nobody gets those answers, people with a password included.
A client that wants the name behind a file's owner (Windows' Security tab, say) sees a number. `smbclient`, the kernel's
`cifs` and LordOS's Files need none of it; Windows and macOS haven't been tried. If Debian moves that program, this stops
working without a word: `tests/fileshare_vm.sh` checks where it is and asks every question again.

With a folder for guests, someone can still tell whether a name they guess has a sharing password: a wrong password is
refused for one that has, and any other name comes in as a guest. That is how guests work (`map to guest = Bad User`).

**Guessing from the network:** 10 wrong passwords block that account for 5 minutes (`pdbedit -P`, set each
time a password is saved, before it). A device on the network can use this to lock someone out for those minutes: accepted, since it
only affects sharing.

**An administrator who no longer is one** keeps the folders they shared, and nobody else can remove just those: any
administrator can turn sharing off, or remove the account. To be decided by the maintainer.

**Accounts:** `user-del` also removes that person's shares and password, and `user-add` clears anything left for that
uid, inside the existing actions, as Android's data is today. Someone without an account on this computer can only be
a guest; sharing-only people are not proposed.

## 9. Protocol, signing, encryption

| | Recent (default) | Older too |
|---|---|---|
| Lowest version | SMB 3.0 | SMB 2.1 |
| Signing | required | required |
| Encryption | required on every share without guests | used when the device can |
| Meant for | Windows 8 and later, macOS, Linux, current phone apps | televisions, scanners, media players |

SMB 1, NTLMv1, NetBIOS, printers and `usershare` are off in both. With "older", someone on the same network could
read the files as they pass; the choice says so. The device names are what the protocol versions imply, not a
compatibility claim: only what stage 0 and 2 test gets documented as working.

## 10. Guests

Off by default, one switch per folder, and the folder becomes read only for everybody. Turning it on asks once:

> Anyone on this network can open "Handouts" without a password: visitors, televisions, any app on any device, and
> other people who use this computer. It isn't encrypted.

- Guests never write. A folder anyone can write to is a place to leave malware and fill the disk.
- Recent Windows refuses guests on its own side: Windows 11 Pro by default, and
  [signing being required](https://learn.microsoft.com/en-us/windows-server/storage/file-server/enable-insecure-guest-logons-smb2-and-smb3)
  since 24H2. The page says "Recent Windows versions ask for a password" and never tells people to weaken Windows.
- It suits televisions and players on a home network, which is what was asked.

## 11. Network and discovery

### 11.1 Local networks only

LordOS has no system-wide packet filter, and the per-app firewall doesn't cover system services
([REMOTE.md](REMOTE.md), "Firewall"). Adding nftables for this would be a new dependency. The unit's `IPAddressDeny=any` with the private ranges allowed is a filter
the kernel runs on every packet of the service, and nothing in smbd can turn it off:

- a visitor from a public address is dropped, also with the port forwarded in the router or a public address on this
  computer;
- a break-in to smbd can't send anything to the internet;
- a VPN's private addresses do get in, the same rule as the remote desktop's default;
- IPv6 with public addresses inside a home is dropped too; those devices use IPv4 or the link-local address. Stage 0
  measures how long that takes a client.

The ranges are fixed in the unit. No action or field changes them.

### 11.2 Only where it was turned on

*The network check below, `lord-sharenet`, was approved by the maintainer on 2026-12-22 and is in `AGENTS.md`.*

**A private address is not a trusted network.** A café's Wi-Fi also uses 192.168.x.x. There, the password, signing and
encryption protect the folders, but the computer is visible and guest folders are open. So sharing runs only on the
networks where an administrator turned it on. On any other it pauses, and **it never starts on a new network alone**.

**How a network is recognised.** A Wi-Fi name is not enough: anyone can give a phone the name of your home. These must
all match:

| | Wi-Fi | Wired |
|---|---|---|
| Kind | the network has a personal password: WPA2 or WPA3 (PSK or SAE), read from the access point in use | a cable |
| Name | the exact bytes of its name | none |
| Router | the default gateway's address and hardware address | the same |

- **What stops a copied name is the password.** In WPA2 and WPA3 both ends prove they know it, without sending it. An
  access point with your network's name and not its password never finishes connecting, so the computer has no address
  there and there is nothing to recognise. LordOS never joins an open network with the saved entry of one that has a
  password.
- **A Wi-Fi without a personal password is never remembered**: open, OWE ("enhanced open"), WEP, the first WPA, or a
  company sign-in (802.1X). In the first ones nobody proves anything; in the last the proof depends on a certificate
  check LordOS can't see from here. Turning sharing on there is refused, and the page says why.
- **The router's hardware address** tells apart two networks that share a name and kind, such as a maker's default
  name. It can be read off the air and copied, so it is an addition and not the proof.
- **What is left:** someone who knows the Wi-Fi password can imitate the network completely, and a cable proves
  nothing, so someone who controls the wired network can imitate it if they know the router's address. Passwords,
  signing and encryption still stand there.
- The access point's own address (BSSID) isn't used: homes with several access points would pause on walking about.

**Every network counts.** smbd listens on all of them, so with a cable at home and a café's Wi-Fi at once, sharing
pauses. Looked at: every interface with an address that is a network card, or a bridge, bond or VLAN over one. Virtual
machines' and containers' own bridges and VPN tunnels don't count; a VPN's peers are local, as in 11.1. A network
without a router can't be recognised, and sharing doesn't start on it.

**When in doubt it is paused:** no router heard from yet, an unreadable list, an error reading the network. After a boot it
starts once the router has been heard from. One exception: a router that was heard from and is quiet now, on a
connection that hasn't gone down since, is still the same one (the kernel forgets the hardware address of a router nobody
talks to). With no network at all it pauses after five seconds.

**Limit: two networks at once.** The kernel learns a router's hardware address when something talks to that router, and
with a cable and a Wi-Fi at once almost everything goes through one of them. The other's router may not have been heard
from, and then sharing stays paused though both are known, and can't be turned on there. `lord-sharenet` has no address it
may talk to, so it can't ask. What to do about it is the maintainer's decision.

**How it is done, without more root.** `lord-netd` may only do network actions (`AGENTS.md`), so it isn't used.

- **`lordos-fileshare-net.service`** runs `lord-sharenet`: libc only, a throw-away user (`DynamicUser=yes`), no
  capability, `IPAddressDeny=any`, netlink sockets only, no homes in view. systemd hands it the list of networks
  (`LoadCredential`). It asks the kernel what is connected, and creates `/run/lordos-fileshare-net/here` while every
  network is a known one. When that stops being true it exits. It starts nothing and stops nothing itself.
- **`lordos-fileshare.path`** starts smbd's unit when that file appears.
- **smbd's unit** has `BindsTo=` on the first: systemd stops it as soon as `lord-sharenet` exits, for whatever reason,
  a crash included. `ConditionPathExists=` keeps it from being started by hand on another network.
- systemd restarts `lord-sharenet`, which waits for a known network again.

It writes what it sees to `/run/lordos-fileshare-net/state` (the kind and name of the network, whether it is known, and an
id: a hash of what recognises it, so no address is in the file)
for the page and the notice: "Folder sharing is paused on *Café*. [Share here too]". The button is
`fileshare-set on`, by an administrator, with the ids of the networks that were on the screen. Root works out the networks
again by itself and refuses if a new one isn't among them (`fileshare.networkChanged`): a notice can be hours old, and the
computer may be somewhere else. The ids only take away; nothing from the page or from `lord-sharenet` is written to the
list, and only `fileshare-set on` writes it. The first time, from the switch, it needs no ids: it is on where the person is. At most 16 networks. Turning sharing off
and on again starts a new list with the network of that moment; said while it is on, it adds to it.

### 11.3 Being found

| | mDNS (`_smb._tcp`) | WS-Discovery |
|---|---|---|
| Who uses it | macOS, Linux desktops, LordOS's Files | Windows' Network window |
| How | one fixed file for `avahi-daemon`, which LordOS already recommends | another daemon. Debian 13 has `wsdd2` (27 kB, C) |
| Cost | no new process or port | a new process listening on UDP 3702, LLMNR and TCP 3702 for every device; Debian's unit gives it `CAP_NET_RAW` and `CAP_NET_ADMIN` and ties it to the `smbd.service` we mask |
| Proposal | **stage 1** | **stage 4**, only if wanted: our own unit, tighter, same address filter |

The announcement carries the computer's name and the port, no folder or person. avahi announces the name already.
While sharing is paused on another network it is still announced, and the port is closed.
Without avahi, or before stage 4 in Windows, `\\address` works; the page shows it first.

## 12. One per computer

Port 445 is one, and Windows expects it there, so there is one service per computer, as with SSH. The
shares belong to people:

- each administrator adds and removes only their own; the page lists other people's by name and owner without a path,
  and turning everything off is any administrator's right;
- sharing works from boot, with nobody signed in. It says so on the page. A home that isn't unlocked yet is skipped;
- **Samba already here:** if `smbd` or `samba-ad-dc` is enabled or running, a `smb.conf` was changed from Debian's, or
  something else listens on port 445, `fileshare-prepare` changes nothing and the page explains that this computer
  already shares with its own Samba. LordOS never adopts or edits it.

**Every change restarts the service**, and a copy in progress has to be retried. The page shows who is connected.

## 13. Off, and gone

- **Off:** service stopped and disabled, port closed, mounts undone, announcement removed. Connections are cut at
  once (unlike SSH's). Folders and passwords are kept for next time.
- **Remove folder sharing…**: `fileshare-set off`, then the package engine's `pkg-remove samba --purge` (its orphans go
  too), then `fileshare-remove`, which deletes `/etc/lordos/fileshare`, `/var/lib/lordos-fileshare`,
  `/run/lordos-fileshare` and the announcement, and takes away only the masks LordOS made. If another package still
  needs Samba, the masks stay, so Debian's smbd doesn't start by itself, and the page says it.
- The shared folders themselves are never touched. Files visitors wrote are already the owner's.
- **The `lordos` package removed** with Samba still installed: the service and the announcement go, and the masks stay.
  Without them the next update of Samba enables and starts Debian's smbd, as root, with its default shares
  (seen on a machine). `systemctl unmask smbd nmbd` gives Samba back to whoever wants it. Without Samba the masks go too.
- What stays: the inert unit and the `lordos-share` user, which belong to the `lordos` package, and the journal.
- A test compares `/etc`, `/var/lib`, units, users, mounts and ports before and after.

## 14. With the rest of LordOS

- **Hands and agents:** Settings → Sharing is already in `NEVER_SETTINGS`: no agent opens, reads or clicks it at any
  level. `fileshare.` and every `fileshare-*` request join the person-only list of `hands_native_guard`. In Files, the
  menu item is marked `handsDeny`. Alma has no command for it.
- **Isolated and `.lpk` apps, Flatpak:** no broker verb and no portal. Only the desktop's own context has it.
- **Machines and Android:** they reach the shares through this computer's address, like any device, with a password or
  as guests. Nothing is opened for them. A machine's shared folder and a network share can be the same folder; both
  write as the owner.
- **Files → Network** on this computer doesn't list itself (`lan.c` skips our own addresses).
- **Backups, Trash:** a visitor's delete is final; there is no Trash over the network. The sheet says so for write
  access.
- **Per-app firewall:** Monitor shows the service with the system's; it can't be blocked from there, as SSH can't.
- **Immutable edition:** the masks and `/etc/lordos` fit its writable `/etc`; Samba would come as a system extension.

## 15. Threats

| Threat | What stops it | What is left |
|---|---|---|
| A hole in smbd used from the network before signing in | not root, one capability, no home in view, private addresses only | reads and changes the shared folders (all owners'), steals the sharing hashes |
| From there, towards the system | sandbox, no new privileges, no namespaces, no devices, D-Bus not in view | kernel holes, as with any process |
| Someone on the internet | the address filter | none by this path; a VPN peer counts as local |
| A Wi-Fi that copies the name of yours | the password both ends prove, the kind of network, the router's address | someone who knows the Wi-Fi password; a wired network someone else controls |
| Guessing passwords | 10 characters, block after 10 tries, not the login password | slow guessing of a weak password |
| Listening or changing traffic | encryption or signing | "older" devices and guests can be read |
| A stolen password database | separate password | the shares, if the guess works |
| Another user of this computer | same sign-in as from the network; `shares` is 0600 | guest folders are open to them |
| Malware as the person | the page's actions need an administrator's session; deny list on the root side | as an administrator's own process it can ask the helper what the person can, as with SSH today |
| Tricking root through a path (links, swaps) | opened as the owner, no links, one descriptor from check to mount, inode recorded | none known |
| Injecting configuration | names from a closed set, paths never written, `testparm` | none known |
| Sharing too much by mistake | home refused, deny list, plain text on the sheet | a person can share a folder with secrets in it |
| Ransomware on another computer | read only unless chosen | a visitor who may write may destroy; Backups |
| Filling the disk | only people who may write | no quota |

## 16. The approved exception

The maintainer approved the exception on 2026-12-22. Its text is in `AGENTS.md`, "Folder sharing (GitHub #528)", which
is the binding one: this section no longer keeps a copy that could drift from it. The addition to the proposal is the
pause on other networks, from the first version.

If the sandboxed unit needs any capability, address, path or privilege that isn't in that entry, the work stops and
asks.

Trying it on a machine needed three corrections (PID 1's mount namespace for `lord-sharemount`, who may enter
`/run/lordos-fileshare/s` with the units' system call filter, and LordOS's own masks on Debian's units). The maintainer
approved them on 2026-12-24 and they are in the same entry, "Three corrections".

The dependency table in [ARCHITECTURE.md](ARCHITECTURE.md) gets a note beside Xwayland's: Samba is a separate program,
installed on demand, linked by nothing.

## 17. Tests

- **`build/fileshare-test`** (no root): name, path, people and argument parsing, with a fuzzer; the generated
  `smb.conf` for every combination, compared with fixed texts; deny list, including a parent of a protected path and
  `~/.config` as a link to another disk; the shares file with hostile content.
- **`tests/fileshare_mount_e2e.sh`** (own user and mount namespace): owner mapping, other users' files, links swapped
  during `up`, a nested mount, a file system without id maps, `down` leaving nothing.
- **`tests/fileshare_smb_e2e.sh`** (network namespace, needs Samba; else "skipped: needs samba"): everything in 4.2's
  table with the generated configuration, plus lockout, and `lord-lan` with `share-mount` as a client.
- **`build/sharenet-test`** (no root): what counts as the same network, over recorded kernel answers: copied name on an
  open network, the same name with another router, no router, two networks at once, bridges and tunnels, hostile and cut
  netlink messages and access point data (fuzzed), the list of networks.
- **JS model test:** states of the page, texts, guests forcing read only.
- **On a local test VM:** unit under its full sandbox, `systemd-analyze security`, a source address outside the allowed
  ranges dropped, the pause when the network changes and at a boot on another one, install never opening port 445 before we do, restart, two users, `user-del`, remove and compare.
- **Real clients:** Windows 11 24H2, macOS, a phone, LordOS to LordOS. What can't be tested is written as not tested.
- **Hands:** every new native and action refused to an agent.
- Claude Security on the whole change before it is merged.

What runs where: the first, the second and `build/fileshare-admin-test` (section 6.2) are part of `make test`, with
`tests/fileshare_model_test.mjs` and `tests/migration_folder_sharing_test.sh`, which also fixes the units' limits. The two
end-to-end ones became one script for a throw-away machine, `tests/fileshare_vm.sh`, because the sandbox, the port and the
mounts need the real thing. `tests/app_scene_headless.sh settings_fileshare_scene` draws the page.

## 18. Stages

Times are for agents at the pace of this project, tests and documents included, without the maintainer's review or
waiting for real devices. They are estimates, not measurements.

| Stage | What | Time |
|---|---|---|
| 0 | Prove it on a VM: the unit as written, port 445, id maps on ext4 and btrfs, a real Windows client, arm64. Goes back to the maintainer if it needs more privilege | 2–3 h |
| 1 | Root side: actions, `lord-sharemount`, configuration, unit, user, migration, `user-del`, announcement, tests | 5–7 h |
| 2 | The page, secret fields, the pause on other networks, all languages, install and remove, VM tests, real clients, Claude Security | 6–9 h |
| 3 | The guests' switch on the page, disks under `/media`, Files' menu item and badge | 3–4 h |
| 4 | Windows' Network window (WS-Discovery), if approved | 2–3 h |

**Done:** 0, 1 and 2, except arm64 and the real clients. In stage 2 the page asks for what is missing in order (Samba,
a folder, a password), and there is no guests' switch yet: root accepts it, the page doesn't offer it.

Stages 0 to 2 are useful on their own and can ship: folders with a password, on the networks where they were shared.
No release has it yet. The change log, the
paper, FAQ and features pages go with the stage that ships.

## 19. Decisions

By the maintainer, on 2026-12-22:

1. **The exception:** yes, with `smbd` never as root, in our own unit, with one new root helper.
2. **The password:** a separate sharing password, never the login one.
3. **Guests:** yes, read only and off by default.
4. **Other networks:** sharing pauses by itself away from the network where it was turned on, with a button to share
   there too, **from the first version that ships** (the design had it in stage 3; it is in stage 2).

Taken as decided with them: administrators only, as with SSH; home folders first and disks later; no sharing-only
accounts; no guest writing; WS-Discovery left for its own approval.
