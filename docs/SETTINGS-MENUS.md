# One menu for the pages inside Settings

Status: **design, not built**. Read against `main` at `aa9d41d7f`; file and line numbers are that commit's.

Several pages of Settings have pages of their own inside, and each one shows them in a different way. The Store
solved it with a second column: named groups, a small one-colour icon per row, the name, and a count at the end. This
document proposes that same column, as one component, for every page of Settings that needs a menu, and says which ones
don't.

## 1. What there is today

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

`SettingsMenu`, in the SDK, made out of the Store's `OriginColumn` and Hands' `HandsColumn`. A page doesn't draw
anything: it gives a list, and Settings draws it.

```js
{ groups: [{ title, never, rows: [{ id, icon, label, detail, dot, link }] }], page, pick }
```

| Part | Rule |
|---|---|
| Place | between the main column and the page, same background as the main column |
| Width | 236 px, fixed. Every Spanish name fits with its count, once "Virtual reality headsets" is "Virtual reality". The other languages have to be measured when it is built |
| Row | 28 px; 18 px box for the icon; name; `detail` (a count or one or two words) at the end, small and dim; the state dot last. A name that doesn't fit ends in "…", never the detail |
| Chosen row | filled with the accent, icon and texts in white; a theme with `selection: 'indicator'` keeps its light fill and bar, as `SidebarItem` (`sdk/components.jsx:223`) does today |
| Groups | `SectionTitle` (`:243`). The first row may have no group, only for a page that is a real overview (AI, Cloud) |
| Icons | one colour, the accent. An account keeps its own colour badge: there the colour is information |
| Dot | 7 px: green working, orange in use or needs attention, grey off. The page or `detail` says it in words: never the colour alone |
| Title | "Privacy · Camera" in the title bar, as the Store does. The page doesn't repeat it |
| Back | none while the menu is visible. The mouse's back button goes through the visits, for every page: `subPage` is the only place that remembers, so `cloudView.page` and `lastPage` go away |
| Keyboard | new: `SidebarItem` can't take the focus today. The menu is one Tab stop; Up and Down move, Home and End, Enter opens; Escape in the page returns to the menu |
| Right to left | `start`/`end` only. Tried in Arabic in the drawing: the columns, the counts and the arrows turn round |
| Dark and light | the tokens `SidebarItem` already uses; nothing new |

### Window sizes

| Window | What is seen |
|---|---|
| 860 px or more | main column, menu, page |
| 700 to 859 px | main column and the menu as the first page: a list of cards with "›"; the chosen page replaces it and the title bar gets one "‹" |
| under 700 px | the same, with the main column behind its button |

Chips, which the Store and Hands use when narrow, don't work here: Privacy has some twenty rows.

At today's 880 × 600 the page keeps 424 px. It fits, but both columns have to scroll. **Recommended: open Settings at
1000 × 700** when the display has room, and keep the minimum as it is.

### Themes and skins

- Community themes get it with no work: same tokens, same row.
- An app skin draws `sidebar` and `home` (`apps/settings/skinmodel.js`). It gets a third, optional region, `menu`, with
  the same list. A skin that doesn't draw it gets the standard one, in the skin's colours.
- The skin's view of the main column goes on passing `color`, `glyph` and `SectionIcon`, so today's skins don't change.

### AI agents (Hands)

What an agent can't touch today stays exactly the same, and moves with the row:

- A person-only page (`sdk/handsdeny.js:13`) puts the same mark on its menu: the names of accounts and networks are in
  the menu now, so an agent must not read them there either.
- Privacy and Sharing are never lent (`NEVER_SETTINGS`, `:36`): neither is their menu.
- In AI only Hands' group is `never`. Today its whole column is (`HandsPage.jsx:92`), and so are the chips of a narrow
  window; the mark goes on the group, and Hands' pages keep theirs.
- **The same in both widths.** The wide column and the narrow window's list draw every group through one box, which is
  where `never` is, inside a box with the page's own `settingsPageDeny` and `handsSurface`. The first drawing had the
  mark in the column only, and the narrow list left Hands' rows open. The "‹" of the title bar is `never` too when it
  leaves a `never` page. The drawing's branch has this, its cases in `hands_deny_test`, and a scene that asks each row in
  both widths.
- `deepLinkNever` (`:40`) and `agentPicksNever` (`index.jsx:732`) have to refuse a "never" row reached by a link or by a
  click, not only a "never" section.
- The old menus have no other gate: their rows aren't `final`, because opening a page changes nothing, and none looks at
  who is connected by remote desktop. The switches and buttons inside the pages keep the `final` they have.
- Each of these gets its case in `hands_deny_test` before the first page moves.

### Icons

LordOS already has 44 line icons of its own in `assets/machines/symbols` and 6 in `assets/ai/icons`, but these menus
use characters of a font, and `docs/DESIGN.md:420` says there is no icon set. Proposal: one set,
`assets/symbols/<name>-symbolic.svg`, 24 × 24, line 1.8, round ends, one colour, drawn by the same path that Machines
uses. The drawing has 66: 24 brought from those two folders and 42 new. All are ours; none is copied, and there are no
emoji. `DESIGN.md` changes in the same commit.

### The main column

Its coloured squares next to the one-colour menu look like two different programs. **Proposed: one colour there too, and
the four groups with their names**, which are already translated into every language for the skins
(`settings.skin.group.*`). It makes the column 80 px taller. It is a step of its own and can be left out without
touching the rest.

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
| Connection | Network (`globe`), Network rules (`rules`), Block lists (`block`), Network activity (`activity`), Location (`location`) |
| Notices | Notifications (`bell`), Icon by the clock (`baritem`), Knowing when you're away (`away`) |
| Security | Artificial intelligence (`sparkle`, a link to Hands), History (`history`) |

Nothing of today's page is lost: the Monitor's four sections are the rows of "Connection" from Network to Network
activity; "Incoming connections" (`listen`) goes inside Network; "In use now" is the orange dot and the top of the page; and `screen-share` is a section inside Screen, because
it also gives the sound.

Not drawn, because the row would always be empty or would promise what can't be kept:

- **Contacts, Calendar, Reminders**: no app can ask for them; only LordOS's own have them.
- **Photos**: they are files; same row as Files and folders.
- **Passwords**: the keyring has its own rules, in Passwords.

Two kinds of choice are somewhere else today: a web app's, in Settings > Web apps, and the blocks of Linux and Flatpak
programs, in the Monitor's restrictions. Privacy shows **those same values**, saved by the same functions and with the
same gates; it never keeps a copy.

What each kind of program can be told belongs to the design of permissions for Linux apps, not here. **What works
today**, and what the pictures show: LordOS's apps and web apps have Allow / Ask / Deny; a Linux or Flatpak program can
only be refused, so it gets one switch, "Block", and the page says that a program already open has to be restarted.

**Proposed there and not approved yet**, with a picture of its own marked so: in Screen, Linux and Flatpak programs get
"Ask what to show", "Allow the whole screen without asking" and "Don't allow"; a program in the home folder gets only
the first and the last. Camera and Microphone would get "Allow" and "Don't allow". The menu is the same either way; only
the row's control changes. If sharing carries the sound one day, this same row covers it: no second row. Three texts that long need a pop-up menu, not three buttons.

`registerPrivacySection` (`sdk/privacy.js:221`) gets `group`, `row`, `icon` and `label`. A section that doesn't give
them goes at the end of "Security", so nothing disappears.

### Artificial intelligence

| Group | Rows (icon) |
|---|---|
| (none) | Overview (`overview`): Alma's page of today |
| Functions | Writing (`pencil`), Sentinela (`shield`) |
| What it can do | Brain (`brain`), Hearing (`ear`), Voice (`voice`), Vision (`eye`), Image (`image`) |
| Hands: mouse and keyboard | Claude Code (`terminal`), Alma (`hand`), Other programs (`apps`), Installed skills (`list`), Available skills (`download`), Hands settings (`gear`), Action log (`logs`) |

One menu, no back link: `HandsColumn`, `HandsChips` and AI's `Crumb` go away. "Installed", "Available" and "Settings"
get their full names, because the "Skills" and "General" groups that explained them are gone.

### Cloud

| Group | Rows (icon) |
|---|---|
| (none) | Overview (`overview`): the space of all the accounts and the list |
| Accounts | one per account, with its colour badge and a state dot |
| For all | On this computer (`computer`), Speed and pauses (`speed`), Service and rclone (`info`) |

"Import" and "Add account" stay in the title bar, on the overview only: on another row they cut the title.

### Network

| Group | Rows (icon) |
|---|---|
| Connections | Wi-Fi (`wifi`, the network's name), one per cable (`ethernet`, "no cable"), then what programs made, such as `br0` (`share`, "bridge") |
| Private networks | VPN (`vpn`, how many) |

Wi-Fi is one row instead of two: its address, DNS and details (today the `wlp3s0` tab) go under the list of networks;
the picture doesn't show that part. With two Wi-Fi cards there are two rows, with the device's name as `detail`.

### Sharing

| Group | Rows (icon) |
|---|---|
| Remote desktop | Access (`remote`), Who can come in (`person`), Connection (`globe`), Connected now (`activity`) |
| Terminal | Remote login (`terminal`), Administrator (`lock`) |
| Files | Shared folders (`folder`), Passwords (`lock`) |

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

## 4. Order and size

Sizes are estimates of changed lines, tests included.

| Step | What | Size |
|---|---|---|
| 1 | `SettingsMenu`, icon set, keyboard, narrow window, `subPage` as the only memory, links `{ section, page }` for every page, Hands' cases | about 900: the largest |
| 2 | Artificial intelligence: takes out more than it adds, and proves the "never" group | about 250 |
| 3 | Privacy: the page is split in rows, `registerPrivacySection` | about 500 |
| 4 | Network and Cloud | about 400 |
| 5 | Sharing | about 200 |
| 6 | the main column in one colour, group names, window size | about 150 |
| 7 | Desktop & Dock, Android | about 400 |

Each step is a branch of its own and leaves Settings working. The new names of groups and rows go into every language in
the same step. Steps 1 to 3 are what was asked for; after them it is worth stopping to look.

## 5. Risks

- **Searching in Settings.** `tools/gen-settings-search.mjs` reads the code and keeps only names written as `t('ns.key')`.
  Names that come from a table are not seen, so the lists must be written with `t('…')`, each one in its place.
  `settings_search_test.mjs` compares the generated file: compare the words before and after each step, so that none is
  lost. `searchmodel.js` has special cases for AI and Hands (`AI_NAMES`, `handsSearchFor`) that become the general rule:
  a result opens `{ section, page }`.
- **Links.** Only `network`, `cloud` and `ai` read `page` today (`index.jsx:718`, `:812`). Today's values have to go on
  working: `ai` with `sentinela`, `img` or `hands/…`, a cloud account's id, `network` with `vpn` or `if:<name>`. Eleven
  places open `privacy` with no page; each one can now open its own row.
- **Tests that open these pages** and may click on a tab or on a "‹": `settings_ai_scene`, `settings_hands_scene`,
  `settings_fileshare_scene`, `settings_wifi_held_scene`, `settings_microg_scene`, `hands_banner_headless_scene`,
  `secret_fields_s3_scene`, `sentinela_settings_scene`, `sentinela_vm_live.sh`, `firewallnotice_test`,
  `hands_page_model_test` and `settings_skin_scene`. They have to open the row first. That changes a test's steps, never
  what it checks.
- **Privacy is a security page.** The rows change place, not what they save: the calls to `perms`, `share` and the
  firewall don't change, and the diff has to show it.
- **Narrower pages.** A row with a long text and three wide buttons doesn't shrink well. With both columns in a 900 px
  window, "Mode" in "Apps' network" (the Monitor's section) leaves its text one letter wide. Such rows have to put the
  buttons under the text; look at every page that gets a menu at 860 px.
- **Icons need `lord-media`.** Today's characters are drawn by lord-server itself; an SVG is drawn by the helper, and
  while it starts, or if it fails, the row has an empty box. The name must always be enough, and the row must not move
  when the icon arrives.
- **Width.** Pages that measure the window to choose two columns (`Cloud.jsx:1090`) must measure their own space: the menu
  takes 236 px. Cloud's overview also has to give its bar less width, or a long provider's name is cut.

## 6. The drawing

Made with LordOS's own components and invented data. The code is in the local branch `mock/settings-menus`, not for
merging. The invented Privacy page is only in its scene (`server/tests/settings_menus_scene/`), which works on a copy of
the tree: Settings keeps the real one in that branch too.
