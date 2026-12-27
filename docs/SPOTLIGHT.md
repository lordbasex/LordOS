# Search and the advanced clipboard

Both are mounted by the SDK, so **every theme has them** without doing anything:
`startShell` adds `<SpotlightPanel />` and `<ClipboardPanel />`. Code: `sdk/spotlight.js` and
`sdk/clipboard.js`.

## Search

| | |
|---|---|
| ![apps](search-apps.png) | ![files](search-files.png) |
| «term»: apps first, then folders | «budget»: a file with a text preview; Enter opens it in the Editor |
| ![calc](search-calculator.png) | ![store](search-store.png) |
| «15% of 2400» → 360 (Enter copies it) | «gimp»: Store apps that aren't installed |
| ![notes](search-notes.png) | |
| «apples» finds the note by its content | |

It opens with **❖Space** or **Ctrl+Space**, or with the ⌕ magnifier in the Flow theme's
menu bar. With the Terminal in front, Ctrl+Space is left to the program (in emacs it sets a
mark); ❖Space works the same.

**Shortcut change:** ❖Space used to switch the keyboard or input method. Now that is
**❖⌥Space** or **Ctrl+⌥Space** (`sdk/keyboard.js`).

| Key | What it does |
|---|---|
| ↑ ↓ | choose |
| Enter | open (in the calculator and the clipboard: copy) |
| ❖Enter | show in Files (files and folders) |
| Tab | go to the next section |
| Esc | close; focus returns to the text field that had it before |

### What it searches

Sections are ordered by their best result; the calculator always goes on top.

| Section | Source | On open |
|---|---|---|
| Calculator | expressions (`2*(3+4)`, `2^10`, `sqrt(2)`, `pi*2`, `15% de 2400`, decimal comma) with our own parser, no `eval`; conversions (`10 km a mi`, `72 f a c`, `1,5 gb a mb`, `5 lb to kg`, `3 h en min`) | copies the result |
| Apps | `useLauncherApps()`: LordOS, `.lpk` packages, Linux apps and web apps (0.8.8.8, `WEBAPPS.md`; each opens with its first profile); the whole list, so terminal programs the launcher's grid leaves out (0.8.10, `sdk/launchergridmodel.js`) are still found by name | `launchApp` |
| Settings | the Settings sections and their translated keywords (`settings.keywords.*`) | `wm.open('settings', { args: { section } })` |
| Actions | dark or light mode; log out | the action |
| Files | name in the home folder: the server's `lord.fs.search` (up to 6 levels); if unavailable, our own walk in chunks (4 levels, 5000 entries, no hidden files) | folders in Files, text in the Editor, the rest in Files with the file selected |
| Notes | `~/Notes/*/nota.md` (title from the Notes app's YAML header, and the content); the section only appears if the Notes app is present | `wm.open('notes', { args: { slug } })` |
| Clipboard | texts from the history | copies again |
| Store | `lord.pkg.search`: only AppStream apps that aren't installed, up to 5 | `wm.open('store', { args: { search } })` |
| Help | the Help articles, through `registerSpotlightSource` (`sdk/help.js`; see `SYSTEM.md`, "Help") | the article in Help |

**Relevance:**
- For the name: prefix > word > substring > fuzzy (the letters in order).
- The description and the keywords only count if the text really appears, and they weigh less.
- Files are compared without the extension.
- What is opened often moves up, and usage loses weight after 30 days. It is stored in
  `~/.local/share/lordos/spotlight.json` (the last 300 entries). Settings → Privacy → History clears it, or turns it off
  (`settings.searchHistory`): then nothing is recorded, nothing raises a result and the file is emptied (GitHub #638,
  `sdk/usehistorymodel.js`).

**Preview (on the right):**
- the app's icon;
- the image;
- the first lines of a text file;
- the contents of a folder;
- the note;
- the calculator's result, large.

## Advanced clipboard

| | |
|---|---|
| ![full](clipboard-full-panel.png) | ![quick](clipboard-quick-panel.png) |
| ❖⇧V: filters with counters, color swatch, code in monospace, image preview and actions | ❖V: the latest items, after restarting lord-server (the pinned link is on top) |
| ![paste](clipboard-paste.png) | ![settings](clipboard-settings.png) |
| Chosen with ❖V and the 8 key: «360» was pasted into the Settings search box, which had focus | Settings → Clipboard |

There is a single one for the whole session: the Terminal, LordOS's text fields and Linux apps
(the compositor acts as the bridge; see `WAYLAND.md`), and since 0.8.3 X11 apps through Xwayland
(the X window manager, `wl/xwm.c`, offers LordOS's clipboard to X only while an X window has the
keyboard). The history stores everything copied in
any of them: texts, links, colors, code, paths and images. For each entry it stores the origin
and the time.

- **❖V, quick panel:** the latest items, with search. Enter, click or 1–9 choose.
- **The icon by the clock (GitHub #288, since 0.8.9.6.3):** optional and **off by default**, so a bar
  looks as it did; turned on with **Settings → Clipboard → Show the clipboard in the menu bar** or **Settings → Desktop &
  Dock → Menu Bar (Taskbar) → Clipboard** (both write `settings.menuBar.clipboard`). It is an SDK status item
  (`sdk/clipstatus.jsx`, registered with `registerStatusItem`), so it shows in every theme that draws `<StatusItems />`:
  Flow's menu bar, the Classic and Luna taskbars, Workspaces' top band and any community theme that draws them. A click
  opens the quick panel next to the icon (under a top bar, above a bottom taskbar, kept inside the display:
  `quickPanelSpot` in `sdk/clipboardpanelmodel.js`); a right click shows **Open Full History** (❖⇧V), **Clear History…**
  (asks first; pinned entries stay, like the full panel's «Clear all») and **Clipboard Settings…**. An orange dot on the
  icon means the history is not being saved (Save history off: memory only). The clipboard has no pause, so the menu
  has no Pause. The icon is a still glyph with no timer. Tested: `server/tests/clipboard_panel_model_test.mjs` (state
  and placement) and `tests/app_scene_headless.sh clipboard_item_scene` in default, classic, workspaces and luna (en
  dark) and default in Arabic (light): off by default, on, the panel next to the icon, the menu, the question before
  clearing, the dot, off again.
- **❖⇧V, full panel:**
  - filters: All, Text, Links, Images, Code, Colors, Files, Pinned;
  - preview, origin, date and length;
  - Paste, Pin, Save as snippet and Delete (also on a right click); Del deletes; «Delete all» keeps the pinned
    items;
  - two tabs, **History | Snippets** (Ctrl+Tab switches); the search filters both, and each tab shows how many
    match while searching.
- **Paste.** Choosing something copies it again and pastes it where you were:
  - into the LordOS text field that had focus;
  - or into the frontmost Linux app, with a Ctrl+V that the compositor sends only to that app
    (`lord.wayland.paste`).

  If there was nowhere to paste, it stays copied and says so.
- **Kind of each entry** (`clipboardKind`):
  - link: `http(s)://`, `www.`, `mailto:`;
  - color: `#rgb`, `#rrggbb`, `rgb()`, `hsl()`;
  - file: an absolute path or `~/…`;
  - code: several lines with code syntax or indentation;
  - image or text.

### Snippets (GitHub #205)

Texts you keep to paste again, each with a name, in the order you choose: a greeting, an address, a signature.
They are in the full panel's **Snippets** tab (❖⇧V).

- **Adding one:** **+ New snippet** (typed), **+ From clipboard** (the text copied last), or **Save as snippet** on a
  history entry (its button or its right-click menu). Each opens the editor: a name (optional: the first line is used)
  and the text (plain text, several lines allowed). Enter in the name field, or Save, keeps it at the top of the list.
- **Using one:** Enter or a click pastes it exactly as a history entry is pasted: into the LordOS text field that had
  focus, or into the frontmost Linux app with a Ctrl+V sent only to that app; otherwise it stays copied. A pasted
  snippet is not added to the history again.
- **Managing them:** Edit (the name and the text: renaming is editing the name), Move up and Move down (or Alt+↑ ↓;
  not while a search shows only part of the list), Delete (asks once more; Del twice does the same). The right-click
  menu has the same actions. ↑ ↓ select, as in the history, and Escape closes the editor before the panel.
- **Rules** (`sdk/snippetsmodel.js`): at most 200 snippets of up to 64 KB of text each (UTF-8) and names of up to 80
  characters. Line breaks and tabs are kept; other control characters are dropped. The same text can't be two
  snippets: the editor names the one that has it. A file edited by hand is read with every rule applied again.
- **Passwords:** **From clipboard** refuses what a password field or a password manager copied (the same
  `sensitive` mark that keeps it out of the history).
- **Saved** in `~/.local/share/lordos/clipboard/snippets.json`, always (the history's Save setting and «Clear on log
  out» are about the history only).
- **Not yet:** global keys that paste a snippet without opening the panel. They need their own security review (a key
  must never take another app's shortcut or keys typed into it) and stay on the roadmap.

### Where it is stored

- **Files:**
  - `~/.local/share/lordos/clipboard/history.json`, with the entries;
  - `snippets.json`, with the snippets;
  - `img-*.png` next to it, with the images.
- **Who can read them:** `history.json` and `snippets.json` are written by `lord.clipboard.saveStore(name, text)`,
  which takes only those two names (no path), writes the file whole and atomically as 0600, and makes the folder 0700
  (also when an older version made it 0755), so a copied text or a snippet is readable by its owner only. The folder
  is not on `lord.fs`'s deny list: it decides nothing about security and starts nothing, and the theme reads it.
- **How images are stored:** the compositor leaves the latest image in
  `$XDG_RUNTIME_DIR/lordos/clip-N.png`, which is lost on reboot. That's why
  `lord.clipboard.saveImage(path)` copies it to the home folder. It validates the path with the
  same rules as `lord.fs.write`: inside the home folder and never in the protected folders.
- **Copying an image again:** `lord.clipboard.useImage(path)` only accepts those two places, the
  compositor's previews and the history's images.
- **Deleting:** `lord.clipboard.deleteSaved(name)` deletes only `img-*.png` names in that folder.
  There is no general file deletion.
- **Settings → Clipboard:**

  | Option | Default |
  |---|---|
  | Save the history or not (if off, it stays in memory only) | on |
  | Maximum number of items | 500 |
  | Space for images | 200 MB |
  | Delete old items (pinned ones don't expire) | after 30 days |
  | Clear on log out | off |
  | Show the clipboard in the menu bar (GitHub #288; stored in `settings.menuBar.clipboard`) | off |
  | Don't save what certain apps copy (by their Wayland app_id) | none |

  They are stored in `settings.clipboard`.

### Privacy

Sensitive content never enters the history, but it can still be pasted:

- **Linux apps that mark the copy as secret.** They offer the `x-kde-passwordManagerHint`
  format, the KDE and GNOME convention used by KeePassXC and other password managers. The
  compositor detects it (`wl.c`), and `lord.clipboard.state()` answers `sensitive: true`.
- **LordOS.** `clipboard.set(text, { secure: true })` copies without saving. `TextInput`'s
  `secure` fields (passwords) don't allow copying.
- **Apps excluded in Settings.** They don't end up in the history.

`lord.clipboard.state()` also returns `origin`: the app_id of the Linux app that copied,
`terminal` or `lordos`.

### Tested (VM 119 `lordos-spot`)

- **Copies from a Wayland app** with `wl-copy` (`wl-clipboard`, for the tests only): a link, a
  color, a path, code, text and two PNG images. Each one got its kind, and the images were saved
  as `img-*.png`.
- **Secret:** `tests/clip_secret.c` offers text + `x-kde-passwordManagerHint`, like KeePassXC.
  The text could be pasted with `wl-paste` and didn't end up in `history.json`.
- **Restart:** after restarting lord-server, the history was still there, with the pinned items
  on top.
- **Full panel:** filters, pin and delete work.
- **Paste:** ❖V and the 8 key pasted into a LordOS text field.
- **Search:** apps, settings, files (which opened in the Editor), notes, the Store, the
  calculator and the conversions.

### Pending

- Pasting into a Linux app was only tested through code: a screenshot with a GTK app in front is
  still missing.
- Formats that aren't text or PNG (HTML, `text/uri-list` with files): today they pass between
  Linux apps while the source app stays open, but they don't go into the history.
- Search: searching file contents (today, names only), contacts and mail (the apps exist since
  M9, but they are not search sources yet), and a «Lock screen» action (locking exists, ❖L, but
  Search only offers dark/light mode and log out).
- Known issue in 0.8.5: searching "displays" lists the Help article on touchpads and touch screens
  before Settings → Displays.
