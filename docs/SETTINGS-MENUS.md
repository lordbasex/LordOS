# One menu for the pages inside Settings

Status: **in development, for 0.8.10.6**. Built: the component, the main column in one colour with named groups,
Artificial intelligence, Privacy, Cloud, Network, Sharing, and the window's first size. Section 1 is how it was before, read against `main` at `aa9d41d7f`; file and line numbers there are that commit's.

Several pages of Settings have pages of their own inside, and each one shows them in a different way. The Store
solved it with a second column: named groups, a small one-colour icon per row, the name, and a count at the end. This
document proposes that same column, as one component, for every page of Settings that needs a menu, and says which ones
don't.

## 1. What there was

`apps/settings/index.jsx` draws the main column (220 px, `:769`; the groups, `:619`; coloured icons, `SectionIcon`
`:642`) and one page. The column hides behind a button under 700 px (`SIDE_AT`, `:687`). The window opens at 880 × 600.

### Pages with a second level

| Page | What it uses | Where | Remembered by |
|---|---|---|---|
| Artificial intelligence > Hands | its own column, 232 px, from 860 px of window; no icons; a "‹ Artificial intelligence" row on top; a row of chips when narrow | `HandsPage.jsx:52`, `:86`, `:114`; `index.jsx:725`, `:795` | `subPage`, in the back history |
| Artificial intelligence > Brain, Hearing, Voice, Vision, Image, Writing, Sentinela | "‹ Artificial intelligence › Brain" above the page | `AI.jsx:313`, `:983`, `:990`, `:998` | `subPage` |
| Cloud > an account | a square back button inside the page; two columns from 900 px | `Cloud.jsx:20`, `:315`, `:1090` | its own store, `cloudView`: the mouse's back button doesn't know it |
| Network > a connection, Wi-Fi, VPN | a neutral strip of tabs that wraps, with a state dot | `Network.jsx:817` to `:845` | a module variable, `lastPage`: not in the history |
| Mouse & Trackpad | three neutral tabs | `Trackpad.jsx:76`, `:110` | nothing: always starts on the first |
| Appearance > a style, a category | gallery, then "‹" and four tabs | `Appearance.jsx:824`, `:870` | `subPage` |
| Wallpaper > a collection | gallery, then "‹" | `WallpaperGallery.jsx:530` | `subPage` |
| Flatpak > an app | another "‹ … ›", a copy of the one in AI | `Flatpak.jsx:64`, `:80`, `:113` | `subPage` |

That is one column, several different back links, two kinds of tabs and four ways of remembering the page. In AI two
back links meet: the "‹" of Hands' column and the one above each of the other pages.

### Long pages with no menu

| Page | Sections, one under another |
|---|---|
| Privacy (`Privacy.jsx:132`) | the Monitor's 4 (`apps/monitor/index.jsx:39` to `:45`), the history, 15 permissions (`SHOWN`, `:38`) and 2 for sharing the screen: the camera comes after the firewall's rules |
| Desktop & Dock (`Dock.jsx`) | about 15 |
| Android (`Android.jsx`) | 12 |
| Sharing (`Sharing.jsx`, `FolderSharing.jsx`) | 11 and 4 |
| Web apps | one card per app |
| Users, Sound, Clipboard, Displays, Printers | 5 to 7 |

### The same idea outside Settings

The Store (`apps/store/origincol.js:16`, 190 px, chips when narrow `:34`), Passwords (`apps/passwords/index.jsx:50`),
Mail's settings, Logs, Photos, Help and System Information each have their own column. They are out of this work, but
the component goes in the SDK so that they can move to it later.

## 2. The component

`SettingsMenu`, in the SDK (`sdk/settingsmenu.jsx`), made out of the Store's `OriginColumn` and what was Hands' column. A
page doesn't draw anything: it gives a list, and Settings draws it.

```js
{ groups: [{ id, title, never, rows: [{ id, icon, badge, label, detail, dot, say }] }], page, onPick }
```

| File | What it has |
|---|---|
| `apps/settings/menumodel.js` | the rows of every section (`MENUS`), the icon of each section in the main column (`SECTION_ICON`), and the row that a link, a visit or a search opens; pure, tested by `settings_menu_test.mjs` |
| `apps/settings/menus.jsx` | what a row says at its end now: a count, a word, a dot |
| `sdk/settingsmenu.jsx` | the column, the narrow window's list, the "‹", the icons |

**To add a section to the main column:** its entry in `GROUPS` (`apps/settings/index.jsx`), its icon in `SECTION_ICON`
and its name (`settings.section.<id>`). Without an icon it gets the gear, and the test says so.

| Part | Rule |
|---|---|
| Place | between the main column and the page, same background as the main column |
| Width | 248 px, fixed. Measured with every name in the 36 languages and its count: all fit but "Keyboard shortcuts" and "Remote control" in Greek, which end in "…" and are whole in the title bar |
| Row | 28 px; 18 px box for the icon; name; `detail` (a count or one or two words) at the end, small and dim; the state dot last. A name that doesn't fit ends in "…", never the detail |
| Chosen row | filled with the accent, icon and texts in white; a theme with `selection: 'indicator'` keeps its light fill and bar, as `SidebarItem` (`sdk/components.jsx:223`) does today |
| Groups | `SectionTitle` (`:243`). The first row may have no group, only for a page that is a real overview (AI, Cloud) |
| Icons | one colour, the accent. An account keeps its own colour badge: there the colour is information |
| Dot | 7 px: green working, orange in use or needs attention, grey off. The page or `detail` says it in words: never the colour alone |
| Title | "Privacy · Camera" in the title bar, as the Store does. The page doesn't repeat it |
| Back | none while the menu is visible. The mouse's back button goes through the visits, for every page: `subPage` is the only place that remembers, so Cloud's own store for the page (`cloudView.page`) and Network's variable (`lastPage`) are gone |
| Keyboard | the menu is one Tab stop; Up and Down move, Home and End, Enter opens; Escape in the page returns to the menu (narrow: the menu is back). The focus is the row's own (`focusable="keys"`: the arrows reach it, Tab doesn't), so an agent's key is checked against that row's place, as its click is |
| Right to left | `start`/`end` only. Tried in Arabic in the drawing: the columns, the counts and the arrows turn round |
| Dark and light | the tokens `SidebarItem` already uses; nothing new |

### Window sizes

| Window | What is seen |
|---|---|
| 860 px or more | main column, menu, page |
| 700 to 859 px | main column and the menu as the first page: a list of cards with "›"; the chosen page replaces it and the title bar gets one "‹" |
| under 700 px | the same, with the main column behind its button |

Chips, which the Store and Hands use when narrow, don't work here: Privacy has some twenty rows.

Settings opens at 1000 × 700 when the display has room (880 × 600 before); a size that the person left is kept, and the
minimum is the same. At 880 × 600 the page keeps 412 px: a row whose name and control don't fit side by side puts the
control under the name (`SettingRow` `wrap`).

### Themes and skins

- Community themes get it with no work: same tokens, same row.
- An app skin draws `sidebar` and `home` (`apps/settings/skinmodel.js`). It can't draw the menu: Hands' rows are in it,
  and the box that keeps an agent off them has to be LordOS's own. It gets the standard one, in the skin's colours.
- The skin's view of the main column goes on passing `color`, `glyph` and `SectionIcon`, so today's skins don't change.

### AI agents (Hands)

What an agent couldn't touch stays exactly the same, and moved with the row:

- A person-only page (`sdk/handsdeny.js:13`) puts the same mark on its menu: the names of accounts and networks are in
  the menu now, so an agent must not read them there either.
- Privacy and Sharing are never lent (`NEVER_SETTINGS`, `:36`): neither is their menu.
- In AI only Hands' group is `never`. Today its whole column is (`HandsPage.jsx:92`), and so are the chips of a narrow
  window; the mark goes on the group, and Hands' pages keep theirs.
- **The same in both widths.** The wide column and the narrow window's list draw every group through one box, which is
  where `never` is, inside a box with the page's own `settingsPageDeny` and `handsSurface`. The "‹" of the title bar is
  `never` too when it leaves a `never` page.
- **The keyboard is no way round it.** An agent's arrows stop before the first `never` row; with the focus put on one by
  the person, its Enter is refused, as its click is.
- A link to a page of Hands (`ai`, `hands/alma`) opens for an agent as it did: what it shows is `never`, so the agent
  reads and presses nothing there. `deepLinkNever` and `agentPicksNever` go on refusing whole sections, Privacy and
  Sharing.
- A person at a remote desktop is a person: what they do in Settings counts as their own, in the menu as in the pages.
- The old menus have no other gate: their rows aren't `final`, because opening a page changes nothing, and none looks at
  who is connected by remote desktop. The switches and buttons inside the pages keep the `final` they have.
- Cases: `hands_deny_test` (the source, and each level's answer for the rows of each section) and `settings_menus_scene`
  (the real window, both widths, clicks and keys of the person and of an agent, and what an agent reads).

### Icons

One set, `assets/symbols/<name>-symbolic.svg`, 24 × 24, line 1.8, round ends, one colour, drawn by lord-media with the
colour that the row asks for. It has 67: 24 brought from `assets/machines/symbols` and `assets/ai/icons`, and 43 new.
All are ours; none is copied, and there are no emoji.

### The main column

One colour there too, and the four groups with their names (`settings.skin.group.*`, which the skins already had). The
maintainer chose it over the coloured squares on 2026-12-29, with the two side by side. An app skin goes on getting each
section's colour and character.

## 3. Which pages use it

A page gets a menu when it has **about five pages of its own or more, or when its rows are things that the person adds**
(accounts, networks). Otherwise a menu costs a click and a column, and gives nothing.

### Privacy

No overview: it opens on the last row used, or on Screen. `icon` is the name in `assets/symbols`.

| Group | Rows (icon) |
|---|---|
| What they see and hear | Screen (`display`), Camera (`camera`), Microphone (`mic`) |
| Your things | Files and folders (`folder`), Clipboard (`clipboard`) |
| Control of the computer | Remote control (`remote`), Keyboard shortcuts (`keyboard`), Open other apps (`launch`), USB devices (`usb`), Bluetooth (`bluetooth`), Virtual reality (`headset`, only when a program asked) |
| Connection | Network (`globe`), Network rules (`rules`), Block lists (`block`), Network activity (`activity`) |
| Notices | Notifications (`bell`), Icon by the clock (`baritem`), Knowing when you're away (`away`) |
| Security | History (`history`) |

Nothing of today's page is lost: the Monitor's four sections are the rows of "Connection" from Network to Network
activity; "Incoming connections" (`listen`) goes inside Network; "In use now" is the orange dot and the top of the page; and `screen-share` is a section inside Screen, because
it also gives the sound.

Only what existed before is in the menu. Two rows of the drawing wait for what is behind them: Location, and a link to
Hands under Security.

Not drawn, because the row would always be empty or would promise what can't be kept:

- **Contacts, Calendar, Reminders**: no app can ask for them; only LordOS's own have them.
- **Photos**: they are files; same row as Files and folders.
- **Passwords**: the keyring has its own rules, in Passwords.

Two kinds of choice are somewhere else today: a web app's, in Settings > Web apps, and the blocks of Linux and Flatpak
programs, in the Monitor's restrictions, which are in Network. If Privacy shows them one day in their own rows, they are
**those same values**, saved by the same functions and with the same gates; it never keeps a copy.

What each kind of program can be told belongs to the design of permissions for Linux apps, not here.

**Proposed there and not approved yet**: in Screen, Linux and Flatpak programs get
"Ask what to show", "Allow the whole screen without asking" and "Don't allow"; a program in the home folder gets only
the first and the last. Camera and Microphone would get "Allow" and "Don't allow". The menu is the same either way; only
the row's control changes. If sharing carries the sound one day, this same row covers it: no second row. Three texts that long need a pop-up menu, not three buttons.

`registerPrivacySection` (`sdk/privacy.js`) takes `row` (one of the rows above: the section is drawn after what that row
has) or `group`, `icon` and `label` for a row of its own. A section that gives neither goes at the end of "Security", so
nothing disappears.

### Artificial intelligence

| Group | Rows (icon) |
|---|---|
| (none) | Overview (`overview`): Alma's page of today |
| Functions | Writing (`pencil`), Sentinela (`shield`) |
| What it can do | Brain (`brain`), Hearing (`ear`), Voice (`voice`), Vision (`eye`), Image (`image`) |
| Hands: mouse and keyboard | Claude Code (`terminal`), Alma (`hand`), Other programs (`apps`), Installed skills (`list`), Available skills (`download`), Hands settings (`gear`), Action log (`logs`) |

One menu, no back link: Hands' own column and chips and AI's breadcrumb are gone. "Installed", "Available" and "Settings"
have their full names, because the "Skills" and "General" groups that explained them are gone.

### Cloud

| Group | Rows (icon) |
|---|---|
| (none) | Overview (`overview`): the space of all the accounts and the list |
| Accounts | one per account, with its colour badge and a state dot |
| For all | On this computer (`computer`), Speed and pauses (`speed`), Service and rclone (`info`): how it runs, its log, rclone's version and license |

"Import" and "Add account" stay in the title bar, on the overview only (and on the menu of a narrow window): on another row
they cut the title. With less than 480 px of page, "Import" goes under the accounts. An account's id is its row, so an account that was removed opens the overview. Its page measures its
own room (`apps/settings/pagewidth.js`): two columns from 632 px of page.

### Network

| Group | Rows (icon) |
|---|---|
| Connections | Wi-Fi (`wifi`, the network's name), one per cable (`ethernet`, "no cable"), then what programs made, such as `br0` (`share`, "bridge") |
| Private networks | VPN (`vpn`, how many) |

Wi-Fi is one row instead of two: its address, DNS and details (the `wlp3s0` tab of before) go under the list of networks,
one after another with two Wi-Fi cards, and a link to a card (`if:wlp3s0`) opens it. A computer without one has the row
last, where it says so. The VPNs' own interfaces and `lo` have no row. The section opens on the first
connection that works.

### Sharing

| Group | Rows (icon) |
|---|---|
| Remote desktop | Access (`remote`): the switch, the addresses, the fingerprint; Who can connect (`person`): accounts, addresses and blocks; Connection (`globe`); Connected now (`activity`, how many) |
| Terminal | Remote login (`terminal`), Administrator (`lock`: root over SSH; only for an administrator, with SSH installed) |
| Files | Shared folders (`folder`), Passwords (`lock`, once Samba is installed) |

A green dot is on what is turned on. Turning folder sharing on asks for a folder and a password in turn: both rows are one
component (`FolderSharingSection`, `view`), so going from one to the other loses nothing of what was being asked.

### Later, if the first ones work

- **Desktop & Dock**: Dock, Menu bar, Control Center, Windows, Snapping, Launcher, Desktop icons, Switcher.
- **Android**: General, Apps, Shared folder, Graphics card, Controllers, Privacy, Google services, Debugging, Storage.

### Pages that should not have a menu

- **Mouse & Trackpad**: three fixed tabs. They are fine as they are.
- **Appearance, Wallpaper**: galleries. The pictures are the menu.
- **Web apps, Flatpak**: lists of apps that can have dozens of rows. They keep their list and use the title bar's one
  "‹" instead of their own links.
- **General, Language, Date, Keyboard, Sound, Displays, Notifications, Clipboard, Printers, Bluetooth, Default apps,
  Battery, Power, Cooling, Firmware, Graphics cards, Users, Updates, Session**: one page each. A menu with three options
  would only hide them.

## 4. Order

| Step | What | State |
|---|---|---|
| 1 | `SettingsMenu`, icon set, keyboard, narrow window, links `{ section, page }`, Hands' cases, the main column, the window's size | built |
| 2 | Artificial intelligence: proves the "never" group | built |
| 3 | Privacy: the page split in rows, `registerPrivacySection` | built |
| 4 | Cloud, Network, Sharing | built |
| 5 | Desktop & Dock, Android | later, if the first ones work |

## 5. What to keep in mind

- **Searching in Settings.** `tools/gen-settings-search.mjs` reads the code and keeps the names written as `t('ns.key')`
  and those of `menumodel.js`; for each row it also keeps the words of its page (`ROW_KEYS`). A result opens the row whose
  name or page has what was typed: "camera" opens Privacy > Camera, "audit" opens Hands' trail.
- **Links.** `wm.open('settings', { args: { section, page } })`, with a row's id as `page`. `settings_menu_test.mjs` reads
  the whole source and Help's articles (`settings:sharing/folders`): a link to a row that isn't there fails, and so does a
  new link to a section with a menu that names none. The Control Center's of Flow and Cube names none on purpose: those
  themes have their own repository, and Network opens on the connection that works.
- **Privacy is a security page.** The rows changed place, not what they save: the calls to `perms`, `share` and the
  firewall are the same.
- **Narrower pages.** A row with a long text and three wide buttons doesn't shrink well: "Mode" in App network access left
  its text one letter wide. Such rows have the buttons under the text. `settings_menus_scene` opens every row at
  1000 × 700, 880 × 600 and 600 × 900 and fails on a text squeezed, cut by the window or over another.
- **Icons need `lord-media`.** While it starts, or if it fails, the row has an empty box of the same size: the name is
  always enough, and nothing moves when the icon arrives.
- **Width.** A page that measures the window to choose two columns must measure its own space (`usePageWidth`,
  `apps/settings/pagewidth.js`): the menu takes 248 px.
- **What the menu shows is read every two seconds** in Network and Sharing, as their pages do, and only while they are shown.

## 6. Tests

`settings_menu_test.mjs` (rows, icons, names in every language, links, search), `focus_model_test.mjs` (one Tab stop, the
arrows), `hands_deny_test.mjs`, `hands_page_model_test.mjs`, `settings_search_test.mjs`, `privacy_model_test.mjs`, and
the scenes in the real window: `settings_menus_scene`, `settings_hands_scene`, `settings_ai_scene`,
`settings_fileshare_scene` and `settings_wifi_held_scene`. The first one takes some minutes, so it needs more time than
the runner gives: `SCENE_SIZE=1400x1000 SCENE_TIMEOUT=560 SCENE_WAIT=540 sh tests/app_scene_headless.sh
settings_menus_scene OUT default es`; `SCENE_ONLY=wide,small` runs only those parts.
