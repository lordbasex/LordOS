# Files

`apps/files`. A browser for the home folder and the user's mounted disks (and, read-only, the rest
of the computer), with the useful parts
of a classic desktop file manager: tabs, four views, Trash, Quick Preview, Get Info, copy/cut/paste, drag and
drop, color tags and search. Disk operations belong to the server (`server/src/fsops.c`,
`lord.fs` in `js_sys.c`); the app only requests them.

## Screenshots (VM 116, real lord-server)

| | |
|---|---|
| ![icons](files-icons.png) | ![list](files-list.png) |
| Icons with real image thumbnails | List: columns, alternating rows and folders that expand in place |
| ![columns](files-columns.png) | ![gallery](files-gallery.png) |
| Columns (Miller) with the text preview | Gallery: large preview and the strip below |
| ![quick look](files-quick-preview.png) | ![info](files-get-info.png) |
| Quick Preview (Space), 1 of 5; the arrows go to the next one | Get Info (❖I): size, location, dates, permissions and «Open with» |
| ![menu](files-context-menu.png) | ![open with](files-open-with.png) |
| Context menu of a file, with tags | «Open with»: the Text Editor or a Linux app that declares the type (FeatherPad) |
| ![linux app](files-open-in-linux-app.png) | ![move](files-move.png) |
| `notes.txt` opened in FeatherPad (Qt) from «Open with» | Dragging onto a folder (it gets highlighted); with tabs |
| ![trash](files-drag.png) | ![restore](files-trash.png) |
| Dragging to the Trash in the sidebar | In the Trash: Restore or Delete permanently |
| ![empty](files-empty-trash.png) | ![tags](files-tags.png) |
| Emptying the Trash asks for confirmation | Red tag: the dot on the icon and the filter in the sidebar |
| ![search](files-search.png) | ![recents](files-recents.png) |
| Search in «Documents» or in Home, with each result's folder | Recents, by date |
| ![group](files-group-by.png) | ![applications](files-applications.png) |
| Grouped by kind | Applications (LordOS, packages and Linux) |
| ![light](files-icons-light.png) | ![light list](files-list-light.png) |
| Light theme | List in the light theme |
| ![rtl](files-rtl.png) | ![background](files-background-menu.png) |
| In Arabic: the sidebar moves to the right | Right click on empty space: New Folder, Paste, View, Sort, Group, hidden files |

## What's there

- **Toolbar:** back and forward (history per tab; in the column view each folder opened down the columns is a step,
  so Back first goes back up the columns and stays in the column view, GitHub #133), New Folder, the four views,
  Group and Sort (⇅), actions (⋯) and search.
- **New Folder** (toolbar, File menu, ❖⇧N; GitHub #134) goes, as in Finder: in the column view, in the last column's
  folder (the folder picked there, or the folder of the file picked); in the list, in the selected folder (it is
  unfolded so the name can be typed), or in the folder the selected items are in (an unfolded subfolder's); in the
  icon and gallery views, and with nothing selected, in the folder shown (`newFolderDir`, `apps/files/colview.js`).
  What is selected inside an unfolded folder of the list is part of the selection (Copy, Rename, Move to Trash).
- **Tabs** inside the window and **new windows** (`wm.open('files', { new: true, args:
  { path } })`). A file can be dropped onto a folder's tab. Each tab keeps where its list was scrolled to (0.8.10.3,
  #407; `apps/files/scrollmemo.js`): back on a tab, the icon or list view opens there; a tab that went to another
  folder opens it at the top.
- **Sidebar** (0.8.10, GitHub #303: the sections go Favorites, Locations, the cloud accounts, Tags; see
  "The sidebar's order and the folder glyphs" below):
  - Favorites: Recents, Home, Applications, the user's folders (xdg-user-dirs) and the folders the person dragged there,
    in the person's order;
  - Locations: **This Computer** (0.8.5: `/`, read-only, named after the machine; folders
    the user can't open, and `/proc`, `/sys`, `/dev` and `/run`, show a lock; opening one says
    "Permission denied", or that Files doesn't show the system's internal folders), the disks and USB sticks mounted in `/media/$USER` or
    `/run/media/$USER` (checked every 4 s; ⏏ on hover ejects a removable disk with `disk-eject` and
    unmounts another disk's partition with `disk-unmount`), every other disk with a file system that isn't mounted, a CD or DVD
    in an optical drive among them (dimmed; a click mounts it with `disk-mount` and opens it, a disc read-only; an internal one asks for an
    administrator, as in Disks; of the disk the system runs from, only a free partition, such as another operating system's NTFS in a dual
    boot, is listed, and only an administrator can mount it: never one that is mounted, held by LUKS, LVM or RAID, a swap, or an EFI, boot,
    reserved or recovery partition, #122; ⏏ unmounts it) and the Trash, always last: it is where people look for it;
  - the Cloud accounts (below);
  - Color tags (they filter).

  A disc put in an optical drive during the session (a VirtualBox Guest Additions image, an install
  disc) brings a notice whose Open mounts it read-only and opens it in a new Files window
  (`sdk/diskwatch.js`).

  Folders and the Trash accept dragged files.
- **Views** (❖1 to ❖4):
  - icons (cards, with `flexWrap`; thumbnails of PNG/JPEG up to 24 MB);
  - list (Name, Modified, Size and Kind, sorted by clicking the header);
  - columns (every folder down the path and the preview; when they don't fit they scroll sideways, with a sideways
    swipe or tilt of the wheel or the bar along the bottom, and opening a deeper folder scrolls to it, GitHub #133;
    0.8.8.8 showed only the last ones that fit). Each column's divider can be dragged to widen it (140 to
    600 px) and double-clicked to fit its longest name; the width is kept per folder (`files.colWidths`, the 200 most
    recent, `apps/files/colview.js`, GitHub #99);
  - gallery.

  In searches, Recents and Tags, the Kind column becomes the folder.
- **Group** by kind (folders first), date (today, 7 days, 30 days, this year, older) or size, and
  **sort** by name (natural: «2» before «10»), kind, date or size. Folders go first. Recents and
  the Trash go by date.
- **Selection:** click, ❖/Ctrl+click, ⇧+click (range), ❖A, and typing the start of a name. The arrows, Home, End, typing
  and every range go over the rows on the screen: in the list, those of an unfolded folder too; in the column view, one
  column's. ⇧ selects exactly what is between where the range started and the item the keys are on, so the opposite arrow
  takes items back. Before 0.8.10.5 they looked only at the folder's own items, so inside an unfolded folder ⇧↓ selected
  folders nobody had chosen (GitHub #600). A click on one of several selected items leaves only that one, on release, since
  they may be dragged. A folder selected together with items inside it is copied, moved or deleted once. The rules are in
  `apps/files/selmodel.js` (pure; `server/tests/files_selection_test.mjs`, `files_selection_scene.mjs`).
- **The keys keep their item in sight** (GitHub #484): the list, the icons or the column scrolls just enough when an arrow, Home,
  End or typing moves to an item out of sight, at every repeat of a held key and in a folder of any size (`followOffset` in
  `apps/files/reveal.js`, `useFollow` in `marqueeview.jsx`). Before 0.8.10.5 only the selection moved, so past the last visible
  row ↓ seemed to do nothing. Headless scene: `tests/app_scene_headless.sh files_keyscroll_scene`.
  An arrow held down is applied once a frame, all its repeats together (`heldSteps` in `selmodel.js`): drawing the list for each one starved
  the screen where that takes longer than the repeat. Another key, a click or a menu before that frame drops what is pending, so Delete and
  Enter act on the item that is shown as selected.
- **Rename in place** (Enter or F2): the name is selected and what you type replaces it
  (`TextInput selectAll`, new in the SDK). Tags follow the file. A **slow second click** on the name of the selected
  item starts it too (in the icon, list and column views): the item is already the only one selected, the second click
  lands on its name (not the icon) at least the double-click interval (450 ms, the runtime's; there is no setting for
  it) and at most 1.5 s after the first, within 4 px of it, with the left button and no modifier key, and no other
  press follows within the double-click interval (a double click still opens). A drag (the item, or the rubber band)
  never renames, and neither does a click that only brought the window forward: the first click must land on an
  already focused window. Only what Rename changes without a notice: never in a read-only folder, the Trash, an
  archive, Applications, the Network page or on a mount point. A key, a double click or the window losing the focus
  cancels a rename that is waiting. The timing rule is the SDK's `sdk/slowclick.js` (pure; `server/tests/slowclick_test.mjs`)
  for every view that shows files, Files' and the desktop icons' (`docs/DESKTOP-ICONS.md`, since 0.8.10). Headless scene: `tests/app_scene_headless.sh
  files_slowrename_scene`.
- **Copy, cut and paste files:** Files keeps its own list (a cut moves only between Files windows) and
  also puts the paths on the session clipboard as Linux file managers do (`text/uri-list`,
  `x-special/gnome-copied-files`, the paths as text), so they paste in a Linux file manager, a chat or an
  editor. Files copied in a Linux file manager paste in Files as a copy, only this machine's files,
  only from an app outside a sandbox (never a Flatpak or isolated app) whose clipboard text names those
  same paths, and only after a sheet asks "Paste N items copied in <app>?" with the first five names
  (Enter cancels) (`docs/WAYLAND.md`, "Clipboard"; `sdk/clipfiles.js`, shared with the desktop icons).
  Copying into the same place duplicates with a free name («notas 2.txt»).
- **A name already taken asks (since 0.8.9.6.3, #263):** copying, moving, pasting or dropping (from Files
  or a Linux app) onto a name the folder already has opens a dialog: **Cancel** (nothing is copied: every
  answer is collected first), **Skip**, **Keep Both** (a free name, as before; Enter), **Replace** (the item
  there goes to the Trash first, never deleted; not offered in a cloud account's folder, whose Trash deletes,
  nor when the item there holds what comes) and, for a folder copied onto a folder, **Merge** (what it holds
  goes into the one there, asking again for each name both have; local folders only, not for a move, where
  the folder left behind would need removing). **Do the same for the other conflicts** answers the rest
  where that answer is offered. Not a conflict: Duplicate, a move into its own folder, and two items of one
  operation with the same name (the second gets a free name). If the item there can't go to the Trash it
  is kept and that copy left out. `apps/files/conflicts.js` (pure, `tests/files_conflicts_test.mjs`), the
  dialog `ConflictDialog` (`dialogs.jsx`) on the SDK's `ChoiceDialog` (`sdk/dialogkeys.js` `choiceKey`:
  Escape cancels, Enter keeps both, Tab and Shift+Tab move round the buttons, Space presses the focused
  one), scene `tests/files_conflict_scene.mjs`.
- **Copy and move in the background** (server threads): with progress in the status bar and a
  button to cancel. If something fails, no half-made copies are left. lord-server runs at most 8 copy or
  move jobs at a time; since 0.8.8.8 the items past the free slots wait in Files and start in the order
  chosen as slots free up (`sdk/jobqueue.js`, shared with the desktop icons; GitHub #104). The status bar says how many are left,
  and its ✕ stops the copy in progress and drops the waiting ones. Since 0.8.10.5:
  - the bar says how much is written of how much, and that the disk is still writing when nothing moved for 4 s; its ✕ says
    "Cancelling…" at once, can't be pressed twice, and says that it waits for the disk when that takes over 3 s
    (`sdk/jobbar.js`; a skin's bar gets the same texts, `docs/THEMES-GUIDE.md`);
  - what failed stays above the bars until the person puts it away, also under another copy's bar (it was a line for 4 s);
  - **files with holes** (a safe, a raw disk image) keep them on ext4, XFS, btrfs, F2FS, bcachefs, ZFS and tmpfs: only the data
    is written, counted and shown. On FAT32, exFAT, NTFS and network places the zeros are written, as those have no holes or
    can't tell;
  - **told before anything is written:** a file FAT32 can't hold (4 GB or more), by its name, also inside a folder; and that
    what will be written doesn't fit, with both sizes, less what the other copies to that disk still have to write. Not
    checked on btrfs, bcachefs and ZFS, nor inside one XFS disk (compression and reflinks can make it fit), nor on network
    shares;
  - **Cloud accounts and Connect to Server:** everything goes first, whole, to a cache on the home folder's disk
    (`docs/CLOUD.md` 7.2), so that disk's room is what is checked, and a copy over 256 MB must leave 10 GB of it free (a tenth on
    a smaller disk). A `.safe` file with over 1 GB of nothing, more than half of it, isn't sent;
  - **a disk that is plugged in** (USB, a card, a removable drive; also an open safe on one) is kept company: the copy is never
    more than some 8 MB ahead of it (small files: 8 MB for each of the 4 threads), so the bar tells the truth and a cancel
    takes seconds. The computer's own disks are written as before. The last few megabytes may still be in memory when a copy
    ends: eject the disk before pulling it out, which waits for them;
  - **a move to another disk deletes the original only once the copy is on that disk**, not only in memory: its data
    (`sync_file_range`, in steps), then names, folders and dates (`syncfs`), then the drive's own cache (`fsync` of the folder).
    Meanwhile the bar says that the disk is still writing, and ✕ works: the original stays and the copy goes, at the end of the
    step the kernel is in. If the disk fails there, nothing is moved and it is said. Deleting the original once it is there
    can't be cancelled, as before. **Not for network shares, Connect to Server and Cloud accounts**, which could make it wait
    for ever: there the original is deleted once every file was written and closed without an error. A share has the data by
    then, in its server's memory or disk; for a Cloud account and Connect to Server it is in the cache on this computer, waiting
    to be uploaded;
  - a half copy has its final name while it is being made, so the folder shows it and a paste finds the name taken. It goes away
    when the copy fails or is cancelled, and if it can't be removed, that is said. A name taken by something else meanwhile is
    never touched;
  - checked by `build/fsops-test`, `tests/jobbar_test.mjs`, `tests/files_copyjobs_scene.mjs`, and on real FAT32 and ext4 disks and
    a slow removable one by `tests/filecopy_loop.sh` (root, on a throwaway VM).
  - *Follow-up, not done:* **Replace** sends the item that is there to the Trash before the copy starts, so when that copy is
    then refused the old one has to be taken back from the Trash; and copying something large *from* a Cloud account fills the
    cache on this computer's disk with it, which nothing checks before it starts (what is already uploaded is freed again when
    the disk runs low, `docs/CLOUD.md` 7.2).
- **Drag and drop:** onto a folder, the sidebar, a tab, the other pane or the desktop's icons, and from them. **On the same disk
  a drag moves; onto another one it copies** (since 0.8.10.5; up to 0.8.10.4 it moved): a USB stick, a network share, a Cloud
  account or an open safe. ⌥ always copies and Shift always moves; with both it copies. The «+» by the pointer says that a release
  there copies, and changes with the folder under it and with the keys. Of several items, if one is on another disk all are
  copied, so that one + tells what happens to all. The same disk is the same mount, by the kernel's table; links on the way
  are followed off the interface's thread, a remote place is never asked, and while it isn't known it copies, which never
  loses the original (`sdk/dragmodel.js`, `tests/drag_model_test.mjs`). To the Trash it goes as always. Undo takes a copy to
  the Trash and a move back. While dragging you see the icon and the count. If a file with that
  name already exists, Files asks (see above; nothing is overwritten). Since 0.8.8.8 a drag can also
  leave Files, and the dragged icon keeps following the pointer into the other app: Terminal (an ssh pane
  uploads what is dropped), Text Editor, Notes, Photos, Player, PDF Viewer, and Linux apps over Wayland drag
  and drop (copy, or move with Shift); files dragged from a Linux app drop into Files (`docs/WAYLAND.md`).
- **Trash** (freedesktop.org, the same as GNOME and KDE):
  - things from the home folder go to `~/.local/share/Trash`, and things from a mounted disk to
    `$mount/.Trash-$uid`, with their `.trashinfo` (Path, DeletionDate);
  - restoring goes to the original location; if another file is already there, it isn't
    overwritten and you are told;
  - emptying asks for confirmation;
  - permanent deletion exists only inside the Trash;
  - what is sent to the Trash, or taken out of it, while it is emptied is safe (since 0.8.10.5), also when another
    program or desktop does it. No lock reaches those, so none is used: what goes is what was there when it was asked, listed
    first; each thing is known again by its `.trashinfo` right before it goes, is moved out of `files/` in one step
    (`.lordos-gone-<pid>-<n>`, beside it) and only then deleted, and its `.trashinfo` goes last, since nobody can take the name
    while it is there. What can't be deleted goes back with its `.trashinfo`. What a session that ended in the middle left goes at the next
    start (`fstrash_sweep`). Cleaner's Empty Trash is the same function. `tests/trash_race_test.c`.
- **Quick Preview** (Space): the image, the text (the first 64 KB, in monospace), the first page of
  a PDF, a font sample, the contents of an archive, a video frame (if `media.poster` is
  available) or the file's info card. The arrows go to the next one and Space or Esc close it.
  See `DOCUMENTS.md`.
- **Archives** (M9): double-click opens them like a folder; «Extract here» and «Compress» in the
  context menu, through the sandboxed helper `lord-doc`, never leaving the destination folder
  (`DOCUMENTS.md`).
- **Get Info** (❖I): size (for folders it is computed with a 0.9 s cap), location, link,
  creation, modification and access dates, permissions and owner, tags and «Open with».
- **Open with:** the Text Editor (text and code), the Store (`.lpk`, `.deb`) and the Linux apps
  whose `.desktop` declares the type in `MimeType`. The latter are launched with
  `lord.apps.launchWith(id, path)` (see below). An AppImage is a program, not text: the Text Editor is not
  offered for it, an app that declares `application/vnd.appimage` still is, and with none Files says that it is a
  program and that Files doesn't run programs (0.8.8.9, #159; `isProgram` in
  `sdk/filekinds.js`).
- **Open with providers** (2026-11-21, since 0.8.9.5): after the apps, the menu lists what `sdk/openwith.js` providers
  offer: today a machine in Machines whose guest tools open files (the file is copied into it and opened there,
  `VIRTUALIZATION.md` 7.3). A program for another system (`.exe`, `.msi`, `.bat`, `.cmd`, `.lnk`, `.com`, `.msix`,
  `.appx`: `isForeignProgram`) is never offered to the Text Editor; a double click offers the provider that suggests
  itself, with "Always open .exe files with …" (settings `openWithDefaults`, per extension, kept apart from
  `mimeapps.list` because a provider names no `.desktop` file; the menu then has "Ask Each Time for .exe Files").
  Providers are `{ id, label, icon?, accepts(file), suggests?(file), available?(), needsStart?(), open(file) }`,
  registered with `registerOpenProvider` / `registerOpenProviders` by the session's own code only. A provider can
  also be a hint, `{ id, hint(file) }`: it opens nothing, and when no provider opens the file its text closes Open with
  as a dim note (`openHintsFor`; a context menu row `{ note }`). Machines adds one for a Windows program while it has a
  Windows machine whose LordOS tools are too old to open files ("No machine can open it yet: update the LordOS tools…");
  a double click on the program says the same.
- **Recents:** the files in the home folder modified in the last 30 days. It is a bounded walk: 5
  levels, 60,000 entries, no hidden files and no `node_modules`.
- **Applications:** those from `useLauncherApps()` (LordOS, packages, Linux and, since 0.8.8.8, web apps); double-click
  opens them.
- **Tags:** red, orange, yellow, green, blue, purple and gray, stored in
  `~/.local/share/lordos/tags.json` (path → colors). Since 0.8.8.8 a tagged folder is drawn in its first
  tag's color, in every view and in Get Info, and in the list view the tag dots sit right after the name.
- **Path bar** at the bottom, clickable on each segment, and **status bar** («N items, X
  available», «N of M selected» or a copy's progress).
- **App menus** in the theme's bar: File, Edit, View and Go (in Classic, since 0.8.5, in a strip
  under the window's title bar). In a folder the user can't write (This Computer), the menus and the
  context menu leave out or disable the actions that would change it.

## Settings (0.8.7)

**Files → Settings** (❖,), kept in `settings.json` under `files` (`apps/files/prefs.js`). General: what a new window shows, and a double click opening a folder in a new tab. Tags: a name for each color and which show in the sidebar. Sidebar: each item, in the sidebar's order, and Restore the Usual Order. Advanced: show extensions (the name shown only; renaming still works on the real one), warn before changing an extension or emptying the Trash, remove items over 30 days old from the Trash when Files opens (there is no background job), folders first, and where a search looks. What the reference has and LordOS doesn't (cloud sync) isn't offered; the desktop icons have their own section in Settings → Desktop & Dock (`docs/DESKTOP-ICONS.md`).

**List columns** are data in `apps/files/columns.js`, tested without a screen. Extra columns read `lord.fs.stat`, once per file until something changes. Date Changed is the inode's. Comments live in `~/.local/share/lordos/comments.json`, like tags. There is no Version column, and no "date added", because Linux keeps neither.

## Connect to Server (0.8.7)

`apps/files/connect.js` reads an address strictly: shell metacharacters, a leading `-` and `..` are refused, and each part goes on as data. smb and nfs go to the sign-in sheet and `share-mount`, which takes private IPv4 addresses only, so a name works only if Network already saw it.

**http and https (0.8.8.6, #59)** can be a web page or a WebDAV folder. A path that names WebDAV (`/dav`, `/webdav`,
`/remote.php/…`) opens as a folder by itself; any other path makes the sheet ask, *Open as a folder* or *Open in the
browser*. As a folder the address becomes `webdav://` (http) or `davs://` (https), and that is what Recents and a kept
server remember (`looksDav`, `davOf` in `connect.js`).

**The address field** (and every one-line `TextInput`) has a caret that ←, →, Home, End and a click move; typing,
Backspace, Delete and a paste work where it is (`sdk/textfieldmodel.js`, `server/tests/textfield_model_test.mjs`).

**sftp, ssh, ftp, ftps and WebDAV are folders in Files.** `lan/rconnect.c` starts `rclone mount` as the session user, in scope `app-lordos-lordos-rclone.scope` (firewall app `desktop:lordos-rclone`), on `~/.local/share/lordos/remote/<kind> on <host>`, and the folder is a volume in the sidebar with its eject button (`fusermount3 -u`). The configuration, with the password obscured by `rclone obscure -` over a pipe, is a memfd read through `/proc/self/fd/3`: there is no file to protect, nothing is on a command line or in the environment, and it ends with the process. It stays open in rclone for as long as the folder is mounted: emptying it once mounted hung the mount on the first reconnection (tried on VM 116 against the test server, with a control that kept it), so the obscured password stays readable by the session user's own processes while mounted. Sftp's `shell_type` and hash commands are set to none: nothing runs on the server, and rclone has nothing to save to that config. `ssh-keyscan`, `openssl` and `rclone obscure` run through `rconnect_run`: in the same scope, with `sandbox_exec_child` (Landlock: the system's folders read-only, nothing written, no TCP unless they need the server), killed at 15 s, so a stalled server can't hold the job or the password. On a kernel with no Landlock only the scope and the deadline hold (Pi 4 on the archive kernel). `rconnect_config` refuses control characters in any value, so nothing can start another key (`lan_test`). rclone, fuse3, openssh-client and openssl are dependencies of `lordos`; rclone has no sandbox beyond its scope.

**A cache for each server** (`lan/rconnect_cache.c`, since 0.8.10.5). rclone keeps a file that changes in its cache until it goes up, also
after the folder is ejected, and sends it when the same remote is mounted again. Every server is the remote `r:`, so with rclone's default folder
(`~/.cache/rclone/vfs/r`, 0.8.7-beta to 0.8.10.4-beta) a change waiting for one server went up to the next one opened. `--cache-dir` is now
`~/.cache/lordos/remote/<32 hex digits>`, from the SHA-256 of kind, host, port, user and path. A server whose address changes is another
server: what waits for the old address stays there until that address is opened again. The old folder is never mounted again. What waits in
it goes to `~/Recovered Files/Connect to Server/<date>` when a server is opened and none is open; the rest of it isn't touched, nor is
any of it if the person's own rclone has a remote called `r`. Before each mount `cloud/vfsrescue.c` also saves what rclone would delete or, after a
power cut, send empty (`docs/CLOUD.md` 7.2). Tests: `build/vfs-rescue-test`, and by hand `tests/rconnect_cross_e2e.py`.

**Who the server is.** SFTP: `ssh-keyscan` reads the key first; a key seen for the first time shows its fingerprint and is kept in `~/.config/lordos/remote_known_hosts` (0600) only if the person accepts, a different one is refused outright, and rclone checks that file on the real connection (`known_hosts_file`, always set). ftps and https WebDAV: TLS is verified with `openssl s_client`, hostname included, and `no_check_certificate` is never set. A certificate the system doesn't trust shows its fingerprint; accepted, that certificate alone is kept per host and port under `~/.config/lordos/remote_certs` (0600) and given to rclone as `SSL_CERT_FILE`, with `SSL_CERT_DIR` pointing nowhere, so that certificate alone is trusted for that connection. An accepted certificate is checked before the system's verdict: a different one is refused even if a public authority signed it. Every SSH key that goes in the file is shown first, and an answer counts only for the fingerprint on screen. The certificate must still name the host (a subject alternative name for it): rclone's TLS has no way to accept a name mismatch except switching all checks off, which is never done, so such a server says so and doesn't connect. Plain ftp and http WebDAV say on the sheet that the password travels readable. ssh:// also offers Terminal with the line typed and **not run**: Terminal checks it against a fixed pattern, so an app that opens Terminal this way can't run anything.

A connected server can be pinned: the secondary click on its row in Locations offers Pin to Locations. It stays there, dim, while it isn't connected, and a click connects again. The address is kept in Files' settings and never the password, which comes from the keyring if it was remembered and is asked for if not.

Favorites takes folders too: drag one and an Add to Favorites row appears under the list, or use the folder's secondary click. A connected server's row in Locations can be dragged there as well; it is only a shortcut, and a volume is never moved by that drag. A favorite on a server that isn't connected shows dim and a click connects again, opening at the server's top folder. A dragged folder dropped on an existing row still moves, as before.

Tested against a real Windows 11 Pro server with a local account: the sign-in, the share list without its administrative shares, mounting and reading a file.

## Remote desktop (0.8.7)

Remote Desk (`apps/remote-desk`, `sdk/remotedesk.jsx`), one app for RDP and VNC with a switch between them, draws the remote screen with LordOS's own engine, as a media node. There is no client window, X11, Xwayland or toolkit. `lord.rdesk` (`ui/js_rdesk.c`) starts `lord-rdesk` (`rdesk/`) in `app-lordos-lordos-rdesk.scope`; it resolves and connects, then applies the helper sandbox (no new sockets, no exec, read-only `/etc/ssl` and `/usr/lib` for RDP), and paints BGRA into a memfd lord-server shares. The picture's size is sealed (`F_SEAL_SHRINK`, `F_SEAL_GROW`), lord-server takes at most 256 messages per poll and never blocks on the helper, and the scope has lord-server's memory limits (256 MB high, 512 MB max). VNC is our own RFB 3.8 client (`rdesk/rfb.c`: None and VNC auth, refusing a server that offers only None when a password was given, password wiped after the handshake, Raw, CopyRect, Hextile, resize; `tests/rdesk_test.c` with a fuzz run). VNC auth's DES is required by the protocol and is weak: the traffic is not encrypted. RDP allows only TLS and NLA (`FreeRDP_RdpSecurity` off, proved by `tests/rdesk_rdp_test.c`: no credentials go to a server that picks RDP's own security). A certificate that differs from the accepted one gets its own warning with both fingerprints (`sdk/remotecert.js`). RDP is libfreerdp's core with its software GDI, and its client library only for shared folders, handed the connected socket; `libfreerdp3-3`, `libfreerdp-client3-3` and `libwinpr3-3` are dependencies of `lordos`. An unknown or changed certificate shows its fingerprint and the person decides; a trusted one is kept in settings with the address. Passwords reach the helper in one message and go to the keyring only if asked.

### Remote Desk's window, credentials and pictures (0.8.8.4)

**The window.** A sidebar with Favorites and Devices (it hides from the toolbar or View → Show Sidebar), and a toolbar
with **+** (Add RDP Computer…, Add VNC Computer…), Pictures / List, sort (by name, by last connection, groups shown or
not), Show (all, RDP, VNC, favorites) and a search field. The computers are cards with the picture of their last
session, a pill with RDP or VNC, the name and the user name, in sections by group ("Saved PCs" is the default group,
each section folds). On hover a card gets an accent outline, a **⋯** menu (Connect, Edit…, Duplicate, Export…, add or
remove from Favorites, Remove) and a star. Double-click or Enter connects; each connection opens its own window
(`args.connect`), so the list stays. The File, View and Connections menus repeat these, plus Import… / Export… of `.rdp`
files (address, user name, screen mode, size, color depth, sound, administrative session; never a password) and, in a
session, Disconnect, Send Ctrl+Alt+Del, Full Screen and Update the Picture.

**The computer's sheet.** One **Host** field ("Name or IP address, e.g. 192.168.1.20 or pc.local", with an optional
`:port`), a **Credentials** pop-up (Ask When Required, the saved credentials, Add Credentials…) and the tabs General
(friendly name, group, reconnect if the connection is dropped, administrative session, swap mouse buttons), Display
(resolution: automatic, the presets or the custom ones; the remote desktop's scale; color quality; full screen),
Devices & Audio (play sound on this computer, on the remote computer or never; what isn't supported yet says so) and
Folders. VNC shows General and Display only. There is no Domain field: a domain belongs to a credential, typed as
`DOMAIN\user` or in the credential's optional Domain field. `user@example.com` stays whole (a full sign-in name).

**Credentials.** Saved in Remote Desk Settings → Credentials (❖,): a user name, an optional domain and display name in
settings, the password only in the keyring (`lan.remember('rdesk', <id>)`, service `rdesk://<id>/`). A password typed
at sign-in goes to the keyring only after the computer accepted it. VNC uses only the password of a credential.
Settings also has General (pictures on or off, delete them, new computers reconnect, forget trusted certificates),
Resolutions (custom sizes) and Groups.

**Migration.** `sdk/remotedeskmodel.js` (`migrate`, tested by `server/tests/remotedesk_test.mjs`) rewrites what older
versions kept once (`remoteDesks.v = 2`): one id per computer, the user and domain moved to a credential, and the
mistake the old form invited fixed: a host that isn't an address (no dots, not an IP) with a Domain that is one (an IP,
or a dotted name starting with the host's name) becomes the friendly name, and the Domain the address. A password
remembered under the old address (`legacy`) is still found and moves to the credential on first use.

**"Couldn't find it" and "doesn't answer".** `lord-rdesk` reports a name that doesn't resolve (`getaddrinfo` failed) as
`RS_NOTFOUND` ("Couldn't find “name” on the network. Check the name or use its IP address.") and an address that
refuses or times out as `RS_UNREACHABLE`. An RDP session lost without the server saying why (`freerdp_error_info` 0)
is `RS_DROPPED`: with "Reconnect if the connection is dropped" the window tries again up to three times with the
password it still holds; a sign-out or a disconnect from the remote side ends the session.

**Pictures.** 3 s after a session connects, and again at 12 s (after a sign-in), lord-server scales the shared picture
down to 640 px wide and writes `~/.local/share/lordos/remote-desk/thumbs/<id>.png` (`rdesk/thumb.c`: the folder 0700,
the file 0600, written beside it and renamed, no links followed; `tests/rdesk_thumb_test.c`). The device keeps when
(`shot`), and the card loads `<file>#<shot>`: `ui/image.c` reads a `#<digits>` suffix as a version and loads the same
cached image again when it changes. Removing a computer, changing its address or Settings → Delete All Pictures
deletes the file.

**Sound.** "On this computer" adds FreeRDP's `rdpsnd` channel with a device of our own (`rdesk/rdesksnd.c`,
`sys:lordos`): it offers 16-bit PCM at 44.1 or 48 kHz and writes 48 kHz stereo into the audio ring that lord-server
makes for the session (`media/maudio.c`, the same shared-memory ring as the media player's). The ring travels to the
helper right after the job, before its sandbox; the helper never gets the PipeWire socket. lord-server owns the
stream ("Remote Desk", with the computer's address, in Settings → Sound) and serves it from the session's media node.
"On the remote computer" asks the server to keep the sound there. The microphone, clipboard, printers, cameras, smart
cards and USB devices are not available yet. VNC has no sound.

## Views and the sidebar (0.8.7)

Each folder keeps its view and sort in `settings.files.folderViews` (400 at most, oldest out first), so they survive closing and a restart; Network, Recents and the other places keep theirs too. A folder with none takes Settings → General's default view. The sidebar's width is dragged from its edge, between 150 and 360 px, and kept (`apps/files/viewprefs.js`).

### Zoom (0.8.8.4)

The icon and list views have a **zoom** ([#33](https://github.com/lordbasex/LordOS/issues/33)): the icon (or thumbnail) and the name grow or shrink together, in seven steps from −2 to +4, with 0 the usual size. Icons go from 32 to 160 px, with cards from 76 to 196 px wide and names from 10 to 16 px; list rows go from 20 to 48 px, with icons from 12 to 40 px (thumbnails from 32 px up, as in the icon view) and names from 11 to 19 px, the other columns one size smaller. Ways to change it: the slider between a small and a large square at the end of the status bar (the squares step; a double click on the slider goes back to 0; narrow windows keep only the squares), View → Zoom In / Zoom Out / Actual Size, Ctrl and + (or =), Ctrl and −, Ctrl and 0, and Ctrl with the mouse wheel or a two-finger touchpad scroll over the files. The columns and gallery views don't zoom, and the control isn't shown there.

The step is kept **per place and per view** with the place's view and sort (`folderViews[path].zoom`, e.g. `{ "icons": 2, "list": -1 }`), so a picture folder can keep big icons and a small list while every other folder stays at the usual size; a step of 0 isn't stored. It lives in `settings.json`, like the rest of the view settings: nothing is written into the folder itself (no hidden file), so read-only folders, disks of other systems and servers keep it too and their contents don't change. The sizes and the stored value are checked by `server/tests/files_model_test.mjs` (`iconMetrics`, `listMetrics`, `zoomWith`).

## The sidebar's order and the folder glyphs (0.8.10, GitHub #303)

**Favorites are the person's.** Home moved there from Locations, right after Recents (it is a folder, not a disk).
A right click on a built-in item (Recents, Home, Applications, Desktop, Documents, Downloads, Pictures, Music, Videos)
offers Open in New Tab and **Remove from Sidebar**, which adds it to `files.hiddenSide`; **Files → Settings →
Sidebar** lists every item in the sidebar's order with a switch, so one taken out comes back where it was. A folder
the person dragged to Favorites keeps Remove from Favorites. **Any Favorite moves by dragging it** onto another: a
line shows where it goes (above when dragged up, below when dragged down), and the order is kept in
`files.sideOrder`: built-in ids and `fav:<path>` for the person's folders, 64 at most (`apps/files/sidebarmodel.js`).
A built-in that appears later (a user folder made afterwards) goes after the one before it in the usual order, a new
folder of the person's goes last, and Settings → Sidebar → Restore the Usual Order forgets the order. Without
`sideOrder` the usual order applies, so there is no migration: `hiddenSide` keeps its ids (`home` included).

**The Tags section can be taken out** (#303, point 6): a right click on its title offers Remove from Sidebar, and
Files → Settings → Sidebar has a switch for it, set apart from the Locations (`hiddenSide` holds `tags`). Shown by
default; the colors a person hid one by one (Settings → Tags) stay as they were.

**More sidebar options** (0.8.10.3, #411), each one click in Files → Settings → Sidebar: **Show the Sidebar** turns
the whole sidebar off (`files.sidebarOff`; no toolbar button or overlay in a narrow window either; View → Show Sidebar
brings it back), **Show All Items** turns every item on or off at once (`setAllItems`), and **Cloud** hides the cloud
accounts' section (`hiddenSide` holds `cloud`). A section with nothing to show (every Favorite or Location off, every
tag colour hidden) has no title either; with no Favorite shown, its title comes back with "Add to Favorites" while a
folder is dragged (`shownSections`).

**Locations are the local places**: This Computer, Network, the disks and servers, the Trash last. **The cloud
accounts follow** as their own section (they are further away), then Tags. The file dialog has the same order.

**The Trash's quick menu** (right click on the sidebar's Trash, or on the Dock's or taskbar's Trash in Flow and
Classic, `sdk/trashmenumodel.js`): Open, Open in New Tab (the Dock: New Window), **Empty Trash…** (Files' or the
desktop's confirmation first; marked `final`, so Files' menu keeps Hands' agents off it; Flow's and Classic's own
menus pass `final` on once the themes repository takes that one-line change, and meanwhile the confirmation and
`fs.emptyTrash`'s native refusal of an agent's input keep it the person's), **Put Back All…** (asks first; every item goes back where it was), a dim line with how much the
home folder's Trash holds ("12 items · 3.4 MB") and **Trash Settings…** (Files → Settings → Advanced, where the
30-day emptying is). The line is counted on lord-server's workers with `fs.listAsync` and `fs.duAsync` of
`~/.local/share/Trash/files`, never with `trashList()` (#291); it fills in when the count comes back. From the Dock,
Put Back All and Trash Settings open Files with `args: { place: 'trash', ask: 'restoreAll' | sheet: 'trashSettings' }`
and Files asks there. Luna and Workspaces have no Trash icon of their own.

**Special folders have a glyph** on the folder, LordOS's own line drawings (`sdk/folderglyphs.js`, pixels from
distance functions as Cloud's glyphs, cached): Home (a house), Desktop (a screen), Documents (a page), Downloads (an
arrow into a tray), Music (notes), Pictures (a picture), Videos (a film), Templates (a layout), Public (two people),
and LordOS's own Cloud (a cloud), Machines (a cube) and Notes (a notepad). Which folder is which comes from
`~/.config/user-dirs.dirs` (any language: a French system's Bureau and Téléchargements), or the usual English,
Spanish and Portuguese names when that file is missing; a key set to `$HOME` turns that folder off
(`sdk/folderkinds.js`, read again at most every 5 s). The icon, list, column and gallery views, Get Info, Quick
Preview, the file dialog and a skin's `FileIcon` all draw them (`EntryIcon`); a tagged folder's glyph takes the tag's
colour. The sidebar draws the glyph alone in the accent colour at 16 px, Recents (a clock), Applications (four tiles)
and the person's folders (a folder) too, all the same size (Home was a smaller character before). A style pack can
give its own per kind (`folder-documents`, …), and its `folder` icon gets the kind as `folderKind`
([THEMES-GUIDE.md](THEMES-GUIDE.md)). The toolbar's New Folder button is 22 px, as large as Back and Forward.

## Disks' file systems (0.8.7)

NTFS, exFAT, FAT, HFS+ and APFS come as one Store item, **Disk Formats** (`lordos-disk-formats`, Commercial group, label "Commercial format"), installed and removed as one after a page lists each driver with its license and source. All of them are free software at no cost. The package adds a marker, `/usr/lib/lordos/disk-formats.enabled`, that `disk-mount` checks, and depends on ntfs-3g, exfatprogs and dosfstools, plus apfs-dkms and kernel headers on amd64 (323 MB, not on the Pi, whose kernel is LordOS's own).

APFS is a switch on that page and not a dependency: its driver is `apfs-dkms`, built for the running kernel with compilers and headers (about 500 MB, measured on VM 125 and the VMware guest), on Debian's amd64 kernel only. The item alone is about 2 MB. Without the switch an APFS volume doesn't mount; Files, Disks and the notice then lead to the same page, which offers the driver again once the item is installed. On the Pi, without the driver, the error says so and sends nowhere. `dpkg -i` on the package alone stops at missing dependencies, as with any package: the Store and `apt` resolve them.

**What gating FAT means:** only that Files and Disks won't mount a FAT volume on the desktop without the item. The kernel's `vfat` stays, so the boot partition mounts through fstab; the installer and live USB call `mount` themselves and keep `dosfstools` from their own package lists; the Imager writes images and never mounts through this action. A phone or camera card formatted FAT is the visible effect.

Tested on VM 125 from the sidebar with the drivers present: NTFS (ntfs3), exFAT and FAT32 read and write. HFS+ in a journaled volume, the usual kind, mounts read-only. APFS mounts read-only through the open driver, a volume made on another system and left empty.

## Network (0.8.7)

**Files → Network** shows the computers on the local network by itself, as a place like any folder: one entry per computer, in whichever view is chosen. Opening one connects with the best way it offers (SMB, NFS, SFTP, WebDAV, FTP, then a remote screen); with more than one, its row unfolds them, and a right click has Connect as and Copy address. RDP and VNC open their apps. It
stays off until the place is opened and leaves when it closes.

**What it lists (0.8.8.6, #59, `apps/files/netplaces.js`).** First, under *Connected*, the places this person already
uses: the shares and remote folders mounted now (open, open in a tab, keep in Locations, disconnect), the servers kept
in Locations that aren't connected (dim; a click connects, so nothing reaches the network when Files starts) and the
Cloud accounts (open, or their page in Settings → Cloud). Then, under *On this network*, the machines that offer a way
in: shared folders, exports, AFP, an SFTP, WebDAV or FTP folder, or a remote screen. A machine that answered with
nothing to open (a Wi-Fi repeater, a printer, a phone) is left out, and the status line says how many; the page's
right-click menu has *Show every device* (`settings.files.netAllDevices`). These rows aren't the folders themselves
(`place:` paths), so trash, rename, drag and copy can't reach a mount point from the Network page.

**State of the feature:** the maintainer approved the `lan` connector on 2026-10-31, so inside a session
`lan_socket` gets its sockets from it (`sec/netconn.h`, `NC_LAN`), counted and decided as the firewall app
`lordos:lan` in `lordos-net-lan.scope` (`FIREWALL.md`, "Files → Network and the connectors"). The tests below come from
before that, outside a session (see "What was tested"). **SMB with a password:** listing was run against a throwaway test server on the loopback; see "Not tested" for a real mount and desktop systems.

**How a pass works** (`server/src/lan/lan.c`, on a thread of its own):

1. It takes the interfaces with a real device (`/sys/class/net/<if>/device`: no container bridges, veths or
   tunnels), up, with a private IPv4 address (`lan_private`: 10/8, 172.16/12, 192.168/16, 169.254/16). IPv6 is not
   searched. With no such interface nothing is sent.
2. **mDNS/DNS-SD:** three legacy-unicast questions per link for the service types in `lan/lanservices.h`. Datagrams
   stay in lord-server's socket and are handed to the helper; an unconnected UDP socket in the helper could reach
   any address.
3. **TCP probe of ports 445 and 2049:** first the neighbours the kernel knows and what mDNS named, then the rest of
   the subnet, at most its /24 (`lan_sweep_range`), at most 512 addresses in a pass, at most 30 new connections a
   second (`LAN_RATE`), 24 at once, 600 ms each. A /24 takes about 20 seconds. Only addresses on a local subnet
   (`on_link`) are ever connected to, whatever an mDNS answer claims.
4. **Each server:** where 445 answered, one SMB2 exchange (below). Where 2049 answered, port 111 (portmapper) for
   mountd's port and then the export list from that same host.
5. **The ones that turned out to be there:** every neighbour that answered ARP during the sweep goes on the list,
   with port 22 tried and a reverse mDNS question for its name. This is how a machine with no shares appears.

The page opening keeps what a pass under 5 minutes old found; *Search again* needs 30 seconds between passes
(`LAN_REST_S`, `LAN_KEEP_S`). Leaving the page cancels the pass and ends the helper.

**`lord-lan`** (`lan/lanhelper.c`, `lan/lanparse.c`, protocol in `lan/lanproto.h`) reads everything that comes back.
Same rules as `lord-fetch`: fixed path next to lord-server (owned by root or the user, not writable by others), no
arguments, `LANG` and `LORDOS_SESSIOND` only, the channel on fd 3, `sandbox_apply_helper` before anything is read (no socket, connect,
bind or exec, no files, 64 MB). It links libc only. It gets datagrams and sockets lord-server already connected and
never chooses where to connect: the one port it names, mountd's, is connected by lord-server on that same host.
Its answers are parsed again with `sec/json.c` and every text goes through `lan_clean_text`. `lord.lan`
(`ui/js_lan.c`) has `start`, `stop` and `poll`: JS names no address, port or socket, and it doesn't exist for
isolated apps.

**What SMB gives without a password:** the negotiate reply, then an anonymous NTLMSSP session: the challenge carries
the computer's and domain's names, and if the server lets an anonymous session in, a `NetrShareEnum` over the
`srvsvc` pipe lists its disk shares (printers, `IPC$` and names ending in `$` are left out). SMB 2.0 to 3.0.2 are
offered; a server that only speaks SMB 1 doesn't answer and has no shares here, on purpose. A server that refuses
anonymous sessions (most desktop systems by default) shows as "lists its folders only after signing in".

**Signing in shows the folders.** *Connect* asks who connects, not a share's name: the name of a folder is something
the server knows and the person may not. `lord.lan.listShares` (`lan_list_start` in `lan/lan.c`) runs on a thread and a
`lord-lan` of its own, only to an address on a local subnet (`on_link`), through the same `lan` connector and port 445,
and hands the helper the connected socket and one request, `LQ_SMB_AUTH`, with the name and password. The helper
(`lan/smbauth.c`) answers the NTLMv2 challenge, signs what follows as SMB 2.0.2 and 2.1 do, with HMAC-SHA256, reads
`NetrShareEnum` over `srvsvc` as the anonymous path does, and wipes the password; it is in that request and nowhere
else, never on a command line or in a log. Only dialects 2.0.2 and 2.1 are offered here, because 3.x signing needs
AES-CMAC and key derivation for no gain in a list: a server that refuses both can't list, and the sheet says so and
asks for the name. A session the server marks guest or anonymous after a password counts as refused. MD4, MD5 and RC4
are in `smbauth.c` because NTLM requires them; they are used nowhere else. The sign-in carries the target name `cifs/<address>`
and a MIC over the three NTLM messages, and the server must sign its final answer with the session key: one that can't is
refused (`smb_verify`, checked against Samba on the test server). The NEGOTIATE and both SESSION_SETUP requests mark
signing as required: in 2.0.2 and 2.1 a server signs that final answer only when the session requires signing (MS-SMB2
3.3.5.5.3), and many desktop systems don't require it by default, so asking only for signing to be enabled turned
every correct password into "refused" there (GitHub #101). Requiring it changes nothing for a server that already
signs and keeps the check as strict: an unsigned or wrongly signed final answer is still refused. The answers after
that are shown, not trusted: their signatures aren't checked and they go through `lan_clean_text`, and the mount is
the kernel's. A share chosen goes to the
same `share-mount`. *Remember the password* keeps it for the server (service `smb://<address>/`).

**Connecting** runs the closed `share-mount` action (`lan/share_admin.c`, table in `SYSTEM.md`). The kernel's own
`cifs` and `nfs` clients do the work through the new mount API, one `fsconfig()` per option: no option string, no
program, no shell. **No package is needed** beyond the kernel's modules: `cifs-utils` and `nfs-common` are not used
(Debian's and the Pi kernel both ship the modules; the client side was tested on Debian's). Addresses are IPv4 and private, never names, so nothing
resolves as root. SMB tries the password given, or the guest: first the anonymous session (no name, no password), then, when the server refuses it, the server's `Guest` account with an empty password, a fixed name that is never the person's, which is how Windows lets guests in once password-protected sharing is off (it never lets an anonymous session reach a share; GitHub #390). NFS tries 4.2, 4.1, 4.0 and 3 (`nolock`, without
`rpc.statd` its locks stay local), `sec=sys`, and has no sign-in: the server decides by address. The folder is
`/media/<user>/<share> on <address>`, `nosuid,nodev`; on SMB the files are the session user's, 0600 and 0700. The client keeps enforcing those permissions and never gets `noperm`, which would let any local user who reaches the folder use the session's credentials (`build/share-opts-test`). One limit comes with that: the kernel's client takes the write bits off every item the server marks read-only, folders included, though the server's own system ignores that attribute on folders, so nothing can be written in such a folder from this computer (seen against Samba with a folder marked `+r`).

The folder keeps the server's address in its name (no name is resolved as root), so Files shows it under the name the
server was found or typed under, kept by address in `settings.netHostNames` (`sdk/sharename.js`): in the sidebar, the
window's title, its tabs and the path bar, and the Terminal's tab and window title in that folder, where the shell's own
title has the address replaced by the name (#490). The shell's prompt still shows the folder's real path.

"Connect as guest" first lists the shares the same way: the anonymous session in `lord-lan`, and, only because the person asked to go in as a guest (`LQ_SMB_GUEST`), the `Guest` account with an empty password on the same connection, unsigned (nothing in it is secret; a server that requires signing can't take a guest). A pass over the network (`LQ_SMB`) never signs in as anyone. Windows and Samba often refuse the list to guests (IPC$) while they let them into a folder, so a refused list no longer ends the sheet: it asks for the folder's name and the mount tries (`files.net.noGuestList`). `build/lan-guest-test` plays a Windows server that refuses the anonymous session and takes the Guest account.

The password goes from the sheet to the action with `{ quiet: true }` and from there to one `fsconfig()`, and is
wiped; it was not in `/proc/mounts`, the session's log, the journal or any command line. *Remember the password*
saves it in the keyring (owner `files`, service `smb://<address>/` or, for a share known beforehand, `smb://<address>/<share>`) and nowhere else; with a locked or
missing keyring the share still connects and the page says it wasn't remembered.

**A server that goes away.** `lord.fs` runs on the interface's thread, and a call on a network mount blocks in
the kernel. Measured on VM 125 with the test server's link down: browsing an SMB mount held the thread for 30
seconds, and an NFSv4.2 `soft` mount held `ls` for over 100 seconds; the Dock's look at the Trash alone was enough to hang a
session that has this mount. So `fsops_share_down` runs in `resolve_readable`, `resolve_in_home` and
`resolve_target`, before `realpath`: a thread of its own asks the server (`statvfs`), the caller waits at most 800 ms,
and while that question hangs the share counts as down at once. With the same dead link the thread was never
blocked again (24 samples, one a second, all in `poll`), and the page shows "The computer sharing this does not
answer". `lord.fs.stat` answers the same for a share that didn't answer in time instead of describing the folder read-only, which also walked into the share with `realpath`; Files leaves the folder's writability unknown then, not read-only (#491). `fs_volumes` no longer calls `statvfs` on shares, and the Trash leaves out a share that doesn't answer.
Left open: a server that dies inside the 3 seconds an answer is trusted, and paths other than `lord.fs`'s (Quick
Preview's helpers, thumbnails) opened right after it, can still block for the kernel's time.

**Big folders and every folder off the thread (0.8.10.x).** Files listed a local folder with `lord.fs.list` on the
interface's thread, which stopped at 5000 entries in `readdir`'s order and only then sorted, with no word: in a folder
of more, files seemed to have vanished (the notice was shown only in a Cloud account). Now every folder is listed with
`lord.fs.listAsync(path, { all: true, lean })` on `fsasync.c`'s workers (a slow USB disk doesn't freeze the desktop),
whole up to 50 000 entries (`FSA_LIST_ALL_MAX`, and 24 MB of answer), past which the answer says `truncated`; a local
folder's answer is lean (only `lord.fs.list`'s fields). `lord.fs.list` and `lord.fs.trashList` say `truncated` too
(at most 5000 a folder, a trash), a search stops at 300 results and lord-doc lists a huge archive in part: any cut list
shows a bar over the items and a line in the status bar (`files.status.listCapped`, `searchCapped`,
`archiveCapped`; `remotedirs.js` `cappedNotice`). The ceiling is the desktop's JS heap (256 MB for the shell and every
app): at 50 000 entries Files draws in about half a second at most and holds about 35 MB; at 100 000 a second window ran
it out of memory. To get there: each name's sort key (`sdk/collate.js` `nameSortKey`, whose plain order is
`compareNames`') is made in steps of 4000 as the listing arrives, the list is sorted without a comparison function, a
listing drawn again keeps its sorted array, and the icon, list and column views make only what is within two screens of
the visible part (one empty box above and one below). `remotedirs.js` keeps at most 100 000 entries over every Files
window. Test: `tests/files_bigdir_scene` (headless lord-server, BIGDIR_N files).

**Saving (since 0.8.10.5).** A file whose place the person chose is written with `fs.writeAsync`, or
`fs.useWrite()` in a window (`sdk/fs.js`), never with `lord.fs.write`: on a stick that another program is filling, that call
held the desktop for seconds (docs/MAIN-THREAD.md, "Saving on a slow disk", with the numbers). What it keeps:

- *Saved* is said when the promise resolves, and not before: the file and its name are on the disk (a temporary file next to
  it, `fsync`, rename, `fsync` of the folder). It is the whole old file or the whole new one. The errors are `lord.fs.write`'s.
- The folder is opened when the save is asked and everything goes through that descriptor (`fsops_target_at`,
  `fsops_write_at`): the rules on protected places are asked again about where it is now, and nothing fits between that and the
  write. If the disk or the safe went away meanwhile and left its folder behind, the save fails; it never lands there. On a
  cloud or network mount the worker opens the folder, and it must be on the mount it was on when the save was asked.
- The saves to one file run in the order asked, one at a time (names that differ only in case count as one file).
- At most two workers change things on one disk at once, and 64 MB of text wait in all; more is refused with `fs.busy`.
- Ejecting or unmounting a disk and closing a safe wait for what is being changed there, a minute at most. A change of desktop
  style waits up to 10 s, and a log out up to 30 s with the desktop alive and a notice, then up to 20 s more off the screen.
  A restart or a shutdown may cut that short; the note is written before the last wait.
  What still isn't written by then is told at the next sign-in: how many files, no names. A safe that closes by itself (the lock
  screen, sleep, idle) gives them 3 s; after that it is in use, and stays open and says so as with any program. A save that fails after its window
  closed is told in a notification.

`mkdirAsync`, `renameAsync`, `trashAsync`, `restoreAsync`, `removeFromTrashAsync` and `emptyTrashAsync` are the same for the other
changes, and `replaceAsync(from, to)` is a picture saved over itself (Screenshots, Files' Rotate): the old one to the Trash and the new
one in its place, in one request, so that a log out doesn't fall between the two. It is for files only, the two names are swapped where the
disk can, and if any of it fails the old one is where it was. Files uses them where `fs.isSlow(path)` says so (a disk under `/media` or `/run/media`, a network or cloud folder).
`lord.fs.write` stays for an app's own small files in the home folder. `tests/fssave_test.c` holds the rules, and
`tests/fs_slowsave_scene` a save and a log out on a disk that takes three seconds.

**A file that a helper fills (since 0.8.10.5).** An export or a recording is written by a sandboxed helper that is given an
open file. `lord.fs.createAsync(path, kind)` makes that file on a worker; the answer carries a number (`file`), and the call that starts the
helper takes it in the place of the path (`ui/ticket.h`). In the SDK it is `fs.intoNewFile(path, kind, call, started)`, and
`media.edit`, `transcode`, `saveImage`, `photo`, the recordings, `makePdf…().save`, `saveBlob`, `archive.create` and the exports of Mail, Passwords
and Cloud's recovery kit already use it.

- The checks are the ones each call had: the home folder or a mount, no protected place, the folder opened when it was asked and still on the
  same mount, no link followed, a file that exists refused or put aside as each call did. Each call's own error codes stay.
- The number is good only while the answer is being delivered, for one use and one kind (`media`, `doc`, `vault`, `mail`, `kit`,
  `speech`; `input` for a file opened to be read). A file whose number isn't taken is deleted.
- What the answer starts runs as whoever asked: an AI agent's request stays the agent's, whatever the person did meanwhile, and a person's
  never gains more than a callback has. An agent can't ask for a `vault` or `kit` file.
- It can be called off while it waits (`createCancel`): nothing is started and no file stays. It takes its turn with the saves to the same name, and
  ejecting, closing a safe and logging out wait for it as for a save.
- The end of a recording (its rename into place) is on the worker too: `done` is said once the file has its name, before `closed`.

`lord.fs.readAsync(path, 'text' | 'binary' | 'file')` (`fs.readAsync`) is `lord.fs.read` on a worker, 8 MB at most, with the same refusals;
`'file'` gives a number for `media.imageAsync` and `media.playAsync`. The synchronous calls stay. Tests: `tests/fssave_test.c`,
`tests/speaksave_test.c`, `tests/saves_model_test.mjs`, `tests/fs_export_scene`.

**A server that is only slow (0.8.8.7).** A share that answers, but in seconds, passes `fsops_share_down`, and a Cloud
account (rclone, under `~/Cloud`) isn't one of those shares at all: deleting a file in an iCloud folder froze the
desktop until rclone finished, because Files listed the folder again (and asked its `stat`, and one `stat` per row for
the list view's columns) on the interface's thread while the FUSE `unlink` still held the folder's lock in the kernel,
and going back to the parent waited for rclone's listing. Files now asks every folder for which `fs.isRemote(path)`
says so (`lord.fs.mounts()`: the mount table's `fuse.*`, `cifs`, `smb3`, `nfs*`, `9p`… mounts) through
`lord.fs.listAsync / statAsync / trashAsync / freeAsync / mkdirAsync / renameAsync` (and, since 0.8.9.6.2, `writeAsync`,
Notes' saves: written to a temporary file, fsync'd and renamed, in the order asked; `lord.fs.write` waits for one still
on a worker), which run on
`server/src/fsasync.c`'s workers (at most 6; 256 requests queued, `fs.busy` past that) with the same `fsops.c`
resolution and checks as the synchronous calls, and answer through `__lordFsReply`. `apps/files/remotedirs.js` keeps
each folder's last listing (shown while a new one comes), lists a folder once at a time, and hides items while a delete
or a move to the Trash runs until a new listing says whether they are gone. A move inside such a mount renames on the
copy job's thread, and so are the `lstat`s of both names a copy or move checks first (since 2026-11-23: a name that isn't
there is a question to the server; the refusals come as the job's error). Still on the interface's thread there: the
resolution of the destination folder's path that `lord.fs.copy` makes before starting a job, a thumbnail of a file already
downloaded, Quick Preview's text, and Go to Folder. Since 2026-11-23 the same workers also measure a folder's size
(`lord.fs.duAsync(path, ms)`, `FSA_DU`: `lord.fs.du`'s checks and walk, at most 10 s, never on a cloud or network mount),
which Settings → Flatpak and Web apps, Get Info, the Store's web-app pages and Imager's cache size use instead of
`lord.fs.du` (`docs/MAIN-THREAD.md`).

**The traffic of a mounted share isn't in the firewall.** The kernel's client opens its own sockets, outside any
app's cgroup, and reconnects from a kernel thread, so it can't be a firewall app as `ROADMAP.md` first said.

**What was tested** (2026-10-31; everything outside a LordOS session, before the connector, as said above):

| What | Where | Seen |
|---|---|---|
| A pass with the real helper in its sandbox | VM 116 and VM 125 on the real LAN | about 19 s for 506 connections on one /24; two of the maintainer's desktop computers (name, `_smb._tcp`, SSH, SFTP; SMB 3.0.2, signing required, anonymous session refused), `lordos-pi` at 172.17.0.24 (name by reverse mDNS, SSH), VM 116, VM 125, and three machines with SSH and no name |
| Share list, export list | test server on VM 125 | Samba's `Public` and `Private`, its export; reached over a veth to a network namespace, not over the LAN |
| `share-mount` / `share-unmount` | VM 125 (kernel 6.12) against that server | guest, password, wrong password (`share.denied`), NFS 4.2, writing as the user, refusals (public address, `..`, a folder that isn't a share) |
| The page and the sheet in a real `lord-server` | VM 125, a private headless session (as root with `--user`, so with the admin helper), built with `LAN_ANY_LINK` so the veth counted | the list, Connect as guest, with a typed password, NFS, ⏏, the keyring's "not remembered" note, a dead server |
| Guest, and a slow share (#390, #491; since 0.8.10.3) | a PROXMOX2 test machine (kernel 7.0), Samba 4.22 in a private network namespace; `build/lan-guest-test` | the Guest account after a refused anonymous session (mount and write), the anonymous session still first, a share delayed with `netem` (300 ms per round trip with another call asking, and 1 s) no longer stat'd read-only, a wrong password and a guest with nowhere to go refused, another local user can't reach the mount; the list through Guest only against the fake server (Samba refuses IPC$ to guests whenever it refuses anonymous sessions) |
| Parsers | `build/lan-test` under ASan/UBSan | every format against crafted, truncated and 40,000 damaged answers |

**Not tested:** a real SMB or NFS server on the LAN (the only ones there refuse anonymous sessions, and the
open test server was kept off the LAN), the keyring when it
is unlocked, arm64, a server that isn't Samba. No pass through the connector inside a session is recorded here yet.

**SMB with a password is not validated.** The password row above is one Samba test server over a veth, with a
development build. It has not worked against a real server on a network, and listing a server's folders with a password
isn't built, so treat signing in to a real SMB server as untested.

## Cloud (0.8.8.5)

Cloud's accounts (docs/CLOUD.md) are a section of the sidebar and their files carry a status. Built from the approved
mocks (Files, FilesMenu, ShareLink, GetInfo, States); the code is `apps/files/cloud.jsx`, the rules `sdk/cloudmodel.js`.

- **Sidebar**: a **Cloud** section after Locations (between Favorites and Locations until 0.8.10, #303), one row per account in the order they were added,
  with the account's color and a small usage ring (used of the quota; none without a quota). An account that needs a
  new sign-in or has an error shows "!" on orange and is dimmed, as is one that is offline or whose keyring is locked.
  A click opens `~/Cloud/<name>`; a right click offers Open in New Tab and Cloud Settings…. Settings → Cloud's
  "Show in Files" switch (`settings.cloudHidden`) leaves an account out. An account turned off in Settings → Cloud
  (0.8.8.8, `docs/CLOUD.md` 6.4) is not shown, here or in the file dialog. `fuse.rclone` mounts under `~/Cloud` never
  show under Locations: the Cloud section is where they live (Connect to Server's rclone mounts are elsewhere and stay).
- **Status**: asked with `cloud.status(paths)` for the rows of the folder shown (at most 400), again on every pushed
  state (at most twice a second). The list view adds a **Status** column at the end in an account's folders; the icon
  and gallery views put a badge at the icon's corner: in the cloud (cloud outline), coming down (ring with the part
  that arrived), on this computer (a grey check in a circle), kept (a filled green check; #598), going up (ring), needs attention ("!").
  An answer with the same statuses keeps the one Files has, so the list isn't drawn again twice a second while anything
  moves.
- **Browsing** (issue #71, docs/CLOUD.md 7.3): a folder of an account is listed from rclone's listing, which the cloud
  side keeps current: Files calls `cloud.browse(path)` when it opens the folder and once a minute while it shows it, and
  lists it again when the account's `listed` goes up (the folder was listed again in the background) and on that minute.
  It is not listed on the 4-second volumes tick that local folders get (each listing is a call to rclone per file, and
  one that fell on an expired listing waited for the provider), and the status bar doesn't ask its free space (statfs
  there makes rclone ask the provider; the account's own space is shown).
- **Nothing comes down by itself**: a file only in the cloud (or whose status isn't known yet) gets its type icon, not
  a thumbnail, and the column view's and the gallery's preview don't read it. Opening it, Quick Preview and Get Info's
  folder size are explicit and bring it down. The file dialog shows no thumbnails inside an account either.
- **Context menu** (files and folders of one account): **Keep on This Computer** (with the size still to come down;
  checked when everything chosen is kept, and then a click stops keeping), **Free Up Space** (with the size it frees;
  what is open, kept or waiting to go up stays, and the status bar says how many), then for one item **Copy Link** (the
  existing link, or a new one for 7 days), **Share Link…**, **Open on Website** and, when it is shared, **Stop Sharing**.
- **Share Link…**: the link with **Copy** ("Link copied"), **Link expires** 1 day / 7 days / 30 days / Never (changing
  it makes the link again), **Stop Sharing**, **Open on Website** and the note that people, passwords and editing are
  the provider's. A storage without public links says so and offers only the website.
- **Get Info** of a cloud item: its status (with the progress, the bytes, the speed and the time left while it comes
  down), the account, where it is in it, its size in the cloud and here, when it last synced (Cloud's recent list),
  whether it is shared, a **Keep on this computer** switch and Share Link… / Open on Website. Size and Where of the
  usual card give way to these.
- **Header and status bar**: in an account's folders the toolbar has a pill "N coming down · N going up" for that
  account, and the status bar ends with "… of … used in <account> · … on this computer" instead of the disk's free space.
- **Move to Trash** on items of an account (the menu, ❖⌫, Delete, dragging onto the Trash) asks "Delete from
  <provider>?" and deletes them in the cloud (`cloud.delete`): they go to the provider's own trash where it has one,
  otherwise for good. Nothing goes to LordOS's Trash and no `.Trash-<uid>` folder is made in the cloud, so Restore isn't
  offered for them. Local items chosen with them go to the Trash as usual (docs/CLOUD.md 17.2, 18.1).
- **Offline**: opening a file only in the cloud while its account is offline shows "<name> isn't on this computer",
  with OK and Keep on This Computer.
- **Crumbs**: the path bar (and the file dialog's) starts at the account: "Work › Projects", not "Home › Cloud › Work".
- **File dialog**: a Cloud section with the accounts (not one whose keyring is locked), after Locations as in Files
  (`cloudPlaces` in `sdk/filepickermodel.js`).

Which providers are verified on LordOS, Add Account's **Not verified yet** part and **Check This Account** (Settings →
Cloud → an account) are in docs/CLOUD.md section 19; Files shows every account the same way, verified or not.

Tests: `server/tests/cloud_model_test.mjs` (in `run_suites.sh`). Screenshots of every screen, light and dark, were taken
on VM 116 with the development stand-in for `lord.cloud` (`sdk/cloudmock.js`, `"cloudDevMock": true` in settings.json).

## Folders kept up to date (since 0.8.10.2)

A file downloaded, or made by the Terminal or another app, appears in the folder on screen without re-entering it
(`apps/files/livewatch.js`; the rules in `apps/files/livewatchmodel.js`, tests in `server/tests/files_live_test.mjs`):

- Watched with the read-only `lord.fs.watch` (`server/src/fswatch.c`): each window's shown folder (its active tab;
  a background tab is listed when it is picked), then the column view's deeper folders and the list's unfolded ones.
  One watch per folder for every Files window, at most `MAX_WATCHES` (8) for all of them, out of the session's 16.
- Bursts are coalesced: listed again 250 ms after the last change, and at least once a second while changes go on.
- Only that window lists again (its own counter is added to its `version`), so the selection, the scroll and a rename
  in progress stay; the rename ends only if its file went away. A selected `.crdownload`/`.part` file stays selected
  as the finished file when the download renames it.
- Not watched (the limit reached, or a network share, refused with `fs.watchRemote`): the shown folder is listed with
  `fs.listAsync` every 3 s (5 s on a share) and redrawn only when names, sizes or dates changed; each tick tries to
  watch it again. A Cloud account's folder is not polled here (its once-a-minute listing from rclone stays). Deeper
  columns and unfolded folders that don't fit are listed again only with the shown folder.
### Refresh (since 0.8.10.5, GitHub #602)

The ↻ next to New Folder, Refresh in the View menu and in the menu of the empty space, ❖R or Ctrl+R, and F5 (with the split view on,
F5 copies to the other pane, as before) list the shown folder again now, with the list's unfolded folders and the column view's
(at most 16). The last listing stays until the new one is in, so the selection and the scroll stay. For a Cloud account the
provider is asked first (`cloud.browse(path, true)`, `docs/CLOUD.md` 7.3); a network share is listed again as every 5 seconds.
**What it can't reach.** Network shares (SMB): what another computer writes through the share shows at once, but a file made on the
server itself, not through SMB, took 30 to 60 s against Samba, with Refresh or without: the kernel answers from its own copy of the
folder (`dir_cache_timeout`, 30 s). Servers opened with sftp, ftp or WebDAV: their `rclone mount` keeps a folder's
listing for 10 s (`--dir-cache-time` in `lan/rconnect.c`; rclone's 5 minutes before), so what somebody else puts there shows within
about 15 s, by itself or with Refresh. Measured with rclone 1.75.2 against its own servers 250 ms away at 1 MB/s, a folder of 200
files four levels down, listed every 5 s as Files does (`tests/rconnect_dircache.py`):

| `--dir-cache-time` | A new file shows after (WebDAV / SFTP / FTP) | A listing, median (WebDAV / SFTP / FTP) | Traffic while it is shown (WebDAV / SFTP) |
|---|---|---|---|
| 5 s | 5.5 / 6.6 / 6.6 s | 1276 / 5346 / 2539 ms | 0.6 / 2.5 KB/s |
| **10 s** | 10.8 / 11.7 / 11.1 s | 10 / 8 / 33 ms | 0.4 / 1.7 KB/s |
| 15 s | 15.3 / 17.2 / 15.6 s | 10 / 11 / 23 ms | 0.3 / 1.3 KB/s |
| 30 s | 31.5 / 31.7 / 31.2 s | 10 / 9 / 20 ms | 0.1 / 0.6 KB/s |
| 5 min | 180 / 184 / 182 s, up to 300 | 6 / 10 / 17 ms | 0 |

The price is a program's first read after 10 s without one: every level of the path is listed again first (WebDAV 1.5 s instead of
0.3 s, SFTP 6.6 s instead of 1.0 s, FTP 3.0 s instead of 0.5 s in that test; on a local network, some milliseconds). At 5 s Files' own
listing always finds it expired, and a far server would be listed without a pause.
While one runs, another press does nothing, and past 0.2 s the button shows a spinner. A narrow window has it only in the menus;
the Network page's ↻ looks for computers again. The rules are in `apps/files/refresh.js` (`server/tests/files_refresh_test.mjs`,
`files_refresh_scene.mjs`).

## Split view (since 0.8.10.3)

F3 or View → Split View shows two panes side by side in one window (`apps/files/splitmodel.js`, `splitpane.jsx`).

- **Each pane is its own place:** location, Back/Forward history, view, sort, group and selection. A strip above each
  names its place; the active pane's is bold and underlined in the accent colour.
- **The active pane is the window's tab.** It is drawn with all of Files' machinery (menus, keys, rename, the
  skin's item view). The other pane is drawn by `OtherPane` with Files' own icon view (or the list, for the list,
  column and gallery views) and is read-only: a press anywhere in it swaps the two (`swapPanes`), so it becomes the
  tab, with the item pressed selected and ready to drag; a right click there opens the menu once it is active.
- **Keys:** Tab switches panes (`splitKey`; Shift+Tab is left to `sdk/focus.js`, so it enters the controls; Tab switches only while no control shows the keyboard's focus ring, so Tab
  still walks the controls when one does; the listener calls `preventDefault` so the focus doesn't move too); F5 copies
  and F6 moves the selection into the other pane's folder. Ctrl+Tab stays the tabs' key.
- **Copy and move to the other pane** (F5, F6, the Edit menu, the item menu, and "Open in Other Pane" for a folder):
  `transferPlan` keeps only a disk folder as the target (never the Recents, a tag, the Trash, the Network page or an
  archive's inside) and leaves out items already there, the folder itself and a folder into its own subfolder. The
  rest goes through `transferAsking`, the same engine and conflict dialog as a drag; a move out of a folder Files only
  browses, or a copy or move into one, shows the read-only notice (GitHub #139). Drags between the panes need nothing
  new: the other pane and its folders carry `dropPath`.
- **Layout:** side by side, each pane half the files' area; one above the other below 640 px (`SPLIT_STACK_W`, a
  Workspaces tile). The row flips in right-to-left languages and the strips' text is aligned to the start.
- **Scrolling:** a pane that becomes active is drawn by the active pane's view, which opens at the top and scrolls its
  selected item into sight (`revealed`); the exact offset of each pane is not kept across a switch yet.
- **Kept per window** in `winStates` with the tabs (it survives a remount, such as a language change); a malformed
  state reads back as no split (`cleanSplit`).
- **App skins:** the view model has `split` (`on`, `side`, `other: { type, path, title }`, `canTransfer`) and the
  actions `toggleSplit`, `switchPane`, `copyToOther`, `moveToOther` (docs/THEMES-GUIDE.md). A skin's item view is the
  active pane's; Files draws the other pane.
- Tests: `tests/files_split_model_test.mjs` (the model, the wiring and the 35 catalogs), `tests/files_split_scene.mjs`
  (the real component: F3, Tab, a folder opened in one pane only, F5/F6 as `lord.fs.copy` calls, a press in the other
  pane, F3 to close), `appskin_test.mjs` (the skin's view model).

## Shortcuts

| Shortcut | What it does |
|---|---|
| ❖N / ❖T / ❖W | New window / new tab / close tab |
| Ctrl+Tab, ⇧Ctrl+Tab | Next / previous tab |
| ❖1 ❖2 ❖3 ❖4 | Icons / list / columns / gallery |
| ❖R, Ctrl+R, F5 | Refresh (F5 with the split view on: copy to the other pane) |
| Ctrl + / Ctrl − / Ctrl 0, Ctrl + wheel | Zoom in / out / actual size (icons and list) |
| ❖[ / ❖] / ❖↑ | Back / forward / enclosing folder |
| ❖↓ or double click | Open |
| Enter or F2, or a slow second click on the selected name | Rename |
| ❖⇧N | New folder |
| ❖D | Duplicate |
| ❖C / ❖X / Ctrl+V | Copy / cut / paste files (also with Ctrl) |
| ❖⌫ or Del | Move to Trash (in the Trash: delete permanently, with confirmation) |
| ❖I | Get Info |
| Space | Quick Preview |
| ❖⇧. | Show hidden files |
| ❖A | Select all |
| Arrows, Home, End | Move the selection (in the list, → and ← expand and collapse) |
| F3 | Split View: two panes side by side (see "Split view") |
| Tab | With the split view on: the other pane (while no control shows the focus ring; ⇧Tab enters the controls) |
| F5 / F6 | With the split view on: copy / move the selection into the other pane's folder |

## API (`lord.fs`, `sdk/fs.js`)

| | |
|---|---|
| `copy(from, to)`, `move(from, to)` | A job on a server thread; returns its id. Recursive, keeps permissions and dates, doesn't overwrite (O_EXCL) and copies links as links. Each file is a reflink (`FICLONE`) where the file system can (btrfs, XFS), else `copy_file_range`, else read/write, each falling to the next on EXDEV/EOPNOTSUPP/EINVAL; files of 1 MiB or less go to a pool of 4 threads inside the job (one at a time on a Cloud account or a network share); no fsync. Moving on the same disk is an instant `rename`; across disks, it copies and then deletes the original. |
| `jobs()`, `cancelJob(id)`, `forgetJob(id)` | Progress: `[{ id, src, dst, move, done, failed, cancelling, flushing, error, bytes, total, files }]` (`cancelling`: a cancel was asked and the job hasn't ended; `flushing`: a move has copied everything and waits for the disk to have it; `bytes` and `total` are what is written, without the holes that stay holes). The app polls it every 250 ms while there are jobs. |
| `trash(path)`, `trashList()`, `restore(id)`, `removeFromTrash(id)`, `emptyTrash()` | freedesktop Trash (`id` = path inside `…/Trash/files`). |
| `stat(path)` | `{ name, path, dir, link, target, size, mode, user, group, mtime, atime, ctime, btime, writable }` (statx, without following the link) |
| `du(path, ms)` | `{ size, files, dirs, complete }`; stops after `ms` (max. 3000) |
| `free(path)` | `{ total, free }` of the disk |
| `search(folder, text, { limit, depth })` | By name, case-insensitive and without hidden files; bounded (up to 1000 results, 16 levels and 100,000 entries) |
| `recent(limit, days)` | What was recently modified in the home folder |
| `volumes()` | `[{ path, name, fs, total, free }]` from `/proc/mounts`, only `/media/$USER/…` and `/run/media/$USER/…` |

**Security:**
- Changing things goes through `resolve_target` (`js_sys.c`) and `fsops_allowed`: only the home
  folder and the user's mounts.
- Reading (`list`, `read`, `stat`, `du`, `free`, `search`; 0.8.5, This Computer) goes through
  `resolve_readable` and `fsops_readable`: the whole tree as the session user, so the system's own
  permissions decide what can be opened, except `/proc`, `/sys`, `/dev` and `/run` (this process's
  memory, environment and open files, devices, and the session's sockets; `/run/media/$USER` stays).
  Paths are resolved with `realpath` first, so a link into those is refused too; `list` refuses
  them with `fs.systemFolder` (not `fs.outsideHome`). `stat` outside the
  writable roots answers `writable: false`, and Files then shows a bar under the toolbar that says it can only view
  the folder (outside the home folder and the user's disks) or that the folder's permissions don't allow changes, with
  Open in Terminal (GitHub #139). New Folder, Paste, Rename, Duplicate, Move to Trash and Cut stay in the menus, and
  using one (or its key) explains the same in a sheet whose button opens the Terminal there, instead of being greyed
  out or doing nothing; compress and extract are left out (`readOnlyWhy`, `apps/files/colview.js`). The rules are the
  same: Files doesn't write there, even in a folder the user owns (such as one given with `chown`). There is no root
  mode. Isolated `.lpk` apps don't get this: their broker only reaches their own data folder.
  «Open with» and the helpers keep the home folder and the user's mounts.
- A copy (`lord.fs.copy`, never a move) also takes its source from the read-only tree, but only a regular file:
  `fsops_resolve_copy_source` resolves its folder and keeps its own name, so a link is refused rather than followed,
  and a folder outside the home folder and the user's mounts is refused, so a copy never walks into a mount that
  reading leaves out (`/proc`, `/run`). That is what a Linux app hands over when it drops a file it wrote outside the
  home folder, such as a message Thunderbird writes to `/tmp/dnd_file/` for a drop on Files (GitHub #188). Before,
  that drop failed with "That location is outside your home folder".
- Writing, copying to, moving and sending to the Trash reject the protected folders
  (`fsops_protected`: `~/.local/share/applications`, `~/.config/autostart`,
  `~/.local/share/lordos/apps`, `~/.config/lordos/settings.json`, the permission and firewall
  decisions `permisos.json` and `firewall.json`, the blocklists (0.8.5), `backup.json`, the Mail
  accounts and cache, the Passwords vaults, and (0.8.10.6, in development) the folders where a browser
  finds what it installs or starts: `External Extensions` and `NativeMessagingHosts` of Chromium,
  `NativeMessagingHosts` of Google Chrome, Brave, Edge, Vivaldi and Opera, their beta and developer versions too, and
  any other folder of that name in one under `~/.config`; and `extensions`,
  `native-messaging-hosts` and `pkcs11-modules` in `~/.mozilla`). Copying *from* them is allowed, except from the vaults,
  and Backups doesn't restore into them, as with the others.
- **A browser's folder can't be moved whole** (0.8.10.6, in development). A folder that holds a protected one isn't moved, renamed or
  sent to the Trash either, so `~/.mozilla`, `~/.config/chromium`, `~/.config/google-chrome`, `~/.config/BraveSoftware`,
  `~/.config/microsoft-edge` and `~/.config/vivaldi` (and those of their other versions) stay where they are. The folder of a browser
  that isn't in the list can be moved away or to the Trash, unless it goes to another place under `~/.config`. Files says why, and what can be moved instead: the
  browser's profile, inside it (`~/.mozilla/firefox`, or `Default` in the others), which is what starting again from nothing needs
  (`fs.protectedBrowser`). The whole sentence stays over the path bar until it is put away, as with a move that failed
  (`files_browserfolder_scene`). The profile itself isn't protected. Firefox ESR 153 keeps a new profile in `~/.config/mozilla` when there is
  no `~/.mozilla`, and still takes the programs an extension starts from `~/.mozilla/native-messaging-hosts` alone; it took an
  extension from none of the person's folders, `~/.mozilla/extensions` included, only from the system's (both tried, 2026-12-29).
- **A folder that arrives in `~/.config` is looked at** (0.8.10.6, in development), so that a browser's folder prepared elsewhere, with
  `NativeMessagingHosts` already inside, isn't put there: by a rename, a move, a copy or a duplicate, from the Trash, or as a link that leads
  to one. A rename looks before, and again once it is there, and what isn't let in goes back; a copy looks before anything is written, asks
  about each path as it goes, and looks again at the end. An archive extracted there leaves those folders out and says how many things it
  left; while one is being extracted elsewhere, its folder doesn't move there. Backups doesn't make a link there that leads to one. What a link in
  `~/.config` leads to, down to two folders below it, counts as `~/.config`. The name counts in upper and lower case. What can't be told is
  refused (`fs.protected`): a folder with more than five million names, one that takes more than two minutes to look at (three seconds on the
  interface's thread, which Files doesn't use for this), one that can't be read, a link to a network folder,
  or one that leads out of the home to where another account can write (`/tmp`, a FAT disk mounted for everybody) or to nothing yet in a
  folder of the person's: the browser would follow it later. One such link goes, the one that Chromium and Electron programs keep in their
  folder while they are open and after a crash: it is called `SingletonSocket`, exactly, what it leads to is called so too, and that is a
  socket or isn't there. The name it has once it is there counts, so renaming it is looked at again. To the system's folders, or to a folder of
  the person's on another disk, a link goes. An ordinary folder, links included, goes as always. Limits: a
  program outside LordOS isn't stopped by this, and a folder shared with a Linux app or a machine is that app's to write in.
  Tests: `build/fsops-test` (`test_browser_parent`), `tests/doc_evil.sh`.
- There is no general `remove`.

## «Open with» a Linux app: `lord.apps.launchWith(id, path)`

It is the same approved launcher exception (`server/src/apps.c`, see `WAYLAND.md`), with one
file:
- only apps whose `.desktop` has `MimeType` (those that declare they open files);
- the path is resolved with `realpath` and must be in the home folder or in one of the user's
  mounts;
- it goes as a single argument in the first `%f`/`%F` of its `Exec`, or in `%u`/`%U` as
  `file://…` (encoded);
- if the `Exec` has no file field code, nothing is launched;
- no shell, as always.

## The system file dialog (0.8.8)

When an app asks for a file through the system (Mail attachments, a contact's photo, importing `.ics` or `.vcf`, a
picture for Settings → Wallpaper, Notes' attachments and images, Passwords' files, and since 0.8.8.1 an isolated app's
powerbox) the dialog looks and works like Files, built from Files' own pieces
(`sdk/filepicker.jsx` on `sdk/fileparts.jsx` and `sdk/fileglyphs.jsx`; its rules are in `sdk/filepickermodel.js`):

- **Sidebar:** Home and the user's folders under Favorites, with Files' glyphs (#303), and under Locations the local disks mounted for the user
  in `/media` and `/run/media`. Network disks (`cifs`, `smb3`, `nfs`, `nfs4`, rclone and sshfs mounts, and the
  servers Files connected under `~/.local/share/lordos/remote/`) are left out: one that goes away over the network
  would hold the interface.
- **List and path:** name, date and size, sorted by a click on the column title, with the path's crumbs above. It
  never starts above the home folder or a disk.
- **Keys and mouse:** a click selects, a double click opens a folder or picks a file; Enter does the same for the row
  under the cursor (with none, it is the primary button); Esc cancels; the arrows move. Saving asks before replacing
  a file.
- **List or Thumbnails (0.8.8.3):** two buttons at the end of the toolbar switch the files between the list and
  tiles with small pictures ([#13](https://github.com/lordbasex/LordOS/issues/13),
  [#22](https://github.com/lordbasex/LordOS/issues/22)). A dialog that takes only pictures (Settings → Wallpaper,
  Notes' images, a contact's photo, a Linux app's `image/*` filter) opens in Thumbnails, any other in the list; the
  person's choice is remembered in `settings.json` (`pickerView`, `{ files, images }`, one for each kind of dialog).
  The pictures are lord-media's thumbnails, the same `~/.cache/lordos/thumbs` cache Files and Photos use
  (`useThumb`), asked for only for the tiles in sight and a row either side, so a big folder asks for a screenful and
  the dialog never waits for one: a file shows its type icon until its thumbnail arrives, and for good when it has
  none (folders, documents, SVG). Videos and music show a frame or the cover. In Thumbnails the arrows move by tile
  and by row (reversed right to left) and sorting keeps the list's last choice. In an isolated app's own process
  (Mail, Contacts, Passwords) the switch works but is not remembered: that process has no settings file.
- **Thumbnail size (0.8.8.7, [#58](https://github.com/lordbasex/LordOS/issues/58)):** in Thumbnails the toolbar has
  Files' size control (`ZoomControl` in `sdk/fileparts.jsx`, now shared: a small and a large glyph around a slider; a
  double click on the slider goes back to the usual size; a narrow dialog keeps only the glyphs) and Ctrl + / Ctrl −
  step it. It takes Files' seven steps (`ZOOM_MIN`…`ZOOM_MAX`, `sdk/filepickermodel.js`): pictures of 48 to 200 px,
  72 px being the old tile. The size is remembered with the view (`pickerView.zoom`, `{ files, images }`).

Local disks are new here: an app that asks through the dialog can now be given a file on one, when the person picks
it. The same dialog answers `org.freedesktop.portal.FileChooser` for Linux apps with no file dialog of their own,
inside the home folder (`WAYLAND.md`). Isolated `.lpk` apps keep the powerbox, drawn with this same dialog, which hands
them only the chosen file's descriptor (`PRIVACY.md`, "Powerbox").

## Tests

- `make -C server build/fsops-test && build/fsops-test` on a temporary home folder: 49/49. It covers:
  - roots, the read-only tree (`fsops_readable`: `/`, `/etc`, the user's mounts; not `/proc`,
    `/sys`, `/dev`, `/run`, another user's mounts or a relative path) and protected folders;
  - recursive copy with a link and permissions, and that it neither overwrites nor copies into itself;
  - move;
  - Trash: repeated names, restore without overwriting, delete only inside, and empty;
  - size, search and recents.
- On VM 116 (screenshots above): new folder and rename, copy and paste (with a 600 MB file in the
  background, without freezing the UI), duplicate, move by dragging onto a folder, to the Trash
  (with a valid `.trashinfo`), restore, empty with confirmation, Quick Preview with arrows, Get Info,
  the four views, tabs, search, tags, Recents, Applications, «Open with» the Editor and
  FeatherPad, light and dark theme, and Arabic.
- The sidebar and the folder glyphs (#303): `tests/folder_kinds_test.mjs` (which folder is which kind from
  user-dirs.dirs or the usual names, `$HOME` turning one off, every glyph drawn in one colour and cached),
  `tests/files_sidebar_model_test.mjs` (the Favorites' order, hide and bring back, reorder, new items),
  `tests/trash_menu_model_test.mjs` (the Trash's menu: Empty final and off when empty, the count line),
  `tests/files_sidebar_scene.mjs` (Files over a stub: Home after Recents, the sections' order, Remove from Sidebar, a
  drag that reorders and is kept, the Trash's menu counted on the workers, Put Back All asks) and the headless
  `tests/files_sidebar_headless_scene` (screenshots: the home folder in three views, both menus, Settings → Sidebar;
  run it in every desktop, dark and light, and Arabic).
- Each tab's scroll (#407) and the sidebar options (#411): `tests/files_scrollmemo_test.mjs` (one record per tab and
  place, the split view's swap, at most 64), `tests/files_tabscroll_scene.mjs` (two tabs scrolled to different spots,
  each found where it was left, another folder at the top), `tests/scrollview_reset_scene.mjs` (`resetTo`), and the
  #411 blocks of `tests/files_sidebar_model_test.mjs` and `tests/files_sidebar_scene.mjs`.

## Pending

- Selection rectangle by dragging on empty space.
- PDF, video and SVG thumbnails in the icon view (PDF already shows in Quick Preview); app icons per
  file type.
- The status bar and the path bar end up behind the Dock with the window maximized, as on other
  desktop systems when the Dock doesn't hide.
- On the VM, ❖C opened Settings, because some ❖ shortcut of the theme or another part of the
  system grabbed it. Ctrl+C/Ctrl+V works.
