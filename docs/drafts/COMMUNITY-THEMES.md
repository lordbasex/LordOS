# Community themes: a Claude Code plugin, installing and approving themes, and app skins (draft)

Status: **idea for after 0.8.9.6.2, asked for by the maintainer on 2026-11-25. Nothing here is built.** It extends
[THEMES-PLAN.md](../THEMES-PLAN.md) (stages 1–3) and [THEMES-GUIDE.md](../THEMES-GUIDE.md). Each step that widens
what third-party code can do needs the maintainer's approval and an AGENTS.md entry before it is built. Estimates are
wall-clock hours at the project's pace (parallel agents plus integration and tests).

## What we want

1. **Anyone can design a LordOS desktop with Claude Code.** A plugin gives Claude everything it needs, so a person can
   say "make me a theme like X" and get a working theme. It includes:
   - the theme guide, the token contract with the apps, the components, and the rules for right to left, light and
     dark, several displays and translations;
   - the Wayland protocols table and conformance data (`docs/WAYLAND.md`, `docs/wayland-conformance.json`), so the
     theme knows what Linux apps can do;
   - commands to build, check and screenshot the theme.
2. **They publish it to us.** The plugin opens an issue "New desktop style: \<title\>" in lordbasex/LordOS with the
   screenshots, a description and the steps to install it.
3. **People install community themes on a normal LordOS**, not only on a development build.
4. **The ones we approve get a star.** They move into a LordOS repository of themes, as wallpapers do in
   LordOS-wallpapers, and show as "Verified" in Settings → Appearance.
5. **A theme can go as far as reshaping the native apps.** For example, a Windows XP look where Files looks like the
   XP Explorer.

## How we treat other projects' designs (provenance rule)

We take the **idea**: we study how a project is built (its layout, its panels, its interactions) and build our own,
for LordOS, from what we want to make. We never copy code. Most of it wouldn't run anyway: caelestia-dots/shell, for
example, is QML on Quickshell for Hyprland, and LordOS themes are React (JSX) on LordOS's SDK.

Code may be reused only when its license allows it, every condition is met, and it fits as is. The typical case is an
MIT or similar React component that works with our SDK's primitives. Its copyright and license notice go into the
theme's `LICENSE`/`NOTICE`, and `theme.json` says what came from where. GPL code is never copied into a theme LordOS
distributes. In practice writing our own is almost always better: their components assume the DOM and CSS, and ours
draw with LordOS's own engine.

A port says "inspired by \<project\>" with a link, credits the original authors, and should have a name of its own.
The plugin's port skill enforces this. It also writes the provenance section of the issue: what was studied, what was
written new, and any reused code with its license.

## Part 1 — the Claude Code plugin (`lordos-theme-kit`)

**Its own repository: `lordbasex/lordos-theme-kit`.** It ships on its own schedule, people install it without cloning
LordOS, and an issue about the plugin doesn't land in the OS tracker. It carries a snapshot of the docs it needs, with
the LordOS version they match. A command refreshes them from the LordOS repository's raw files, including
`docs/wayland-conformance.json`, so the kit never lags far behind.

### Skills

- **lordos-theme-authoring:** what a theme is, its anatomy (`theme.json`, `tokens.js`, `index.jsx`, components), the
  token contract the apps read, window frames, menus, layers, the Dock or taskbar, panels, light and dark, accent,
  transparency, right to left, several displays, performance rules and translations. Also what a theme must never do:
  replace system prompts, notifications or the lock screen.
- **lordos-wayland-reference:** the 48 Wayland globals, the conformance numbers and the X11 items. It says what each
  toolkit (GTK 3/4, Qt 5/6, X11) gets, for themes that show Linux apps, plus `lordos-testbench --toolkits`.
- **lordos-port-a-rice:** turn a dotfiles shell (Quickshell/QML, AGS, eww, waybar, Hyprland configs) into a LordOS
  theme. It maps their concepts to ours (bar → top band, launcher → panel, notification center → our notification API,
  workspaces → activities) and applies the provenance rule above.
- **lordos-app-skins** (once part 4 exists): how to fill each native app's replaceable regions.

### Commands

| Command | What it does |
|---|---|
| `/lordos-theme new` | a theme skeleton that already passes the checks: `theme.json`, tokens, frame, Dock, every text through `t()` |
| `/lordos-theme check` | the same static checks LordOS will run on install (part 2): manifest schema, allowed files, only `@lordos/sdk` and `react` imports, no `eval` or remote URLs, every visible string translated, right to left |
| `/lordos-theme build` | builds with `tools/build-theme.mjs` from a LordOS checkout, or from a pinned copy of the build tool |
| `/lordos-theme screenshot` | the headless scene tool: light, dark, Arabic, one and two displays, a Linux app open |
| `/lordos-theme package` | the `.zip` LordOS installs (part 2): source only, never a prebuilt bundle |
| `/lordos-theme publish` | the issue in lordbasex/LordOS with the "New desktop style" template: title, description, screenshots, install steps, provenance, the check report |

**Screenshots and GitHub:** `gh` can't attach images to an issue. The plugin pushes the screenshots and the `.zip`
to the author's own repository (or a fork) and links them in the issue, or opens a pull request to the themes
repository directly (part 3).

**Missing in LordOS for the plugin itself:**
- An issue template "New desktop style" (`.github/ISSUE_TEMPLATE/`).
- A way to run the headless scene tool outside a full LordOS checkout, or a documented minimal checkout.
- Part 2, so the result can be installed on a normal LordOS. Without it the plugin works on development builds only.

**Effort:** about 3–4 h.

## Part 2 — the missing security piece: installing a community theme

**Why it's missing today.** A LordOS theme is not a picture: it's a JavaScript program that lord-server runs inside the
shell, with the whole `lord.*` API of the session. It can read and write files, open the terminal and the network,
make administrator requests, see every key and click on the desktop, and it carries its own copy of the code that
shows permission prompts. So a theme from a stranger has the same power as installing an unknown program with full
access. That's why release builds run only code signed by LordOS (`codesig_load`), and why a community theme can't
run there today (THEMES-GUIDE.md, "Verified code").

**The piece to build** (THEMES-PLAN.md stage 2) has five parts. Together they make a community theme "a theme", not
"a program with full access":

1. **Install from a `.zip` of source, never a bundle.** Settings → Appearance → Install from a file. LordOS checks
   the archive:
   - manifest schema;
   - only allowed file types and sizes;
   - no `..`, links or absolute paths.

   Then it **builds the bundle itself** with its own tool and keeps it in a per-user folder that the code check
   knows about.
2. **Static checks on the source**, the same ones the plugin runs:
   - only `@lordos/sdk` and `react` imports;
   - no `eval`, `Function`, dynamic `import()`, remote URLs, `globalThis` tricks or obfuscation;
   - every visible text through `t()`.
3. **A restricted `lord.*` for theme code.** A theme gets only what a desktop needs: windows, input inside its own
   surfaces, the system models (Wi-Fi, Bluetooth, sound, battery, brightness, media) **as declared in `theme.json`
   capabilities**, notifications to show, and launching apps through the shell. It never gets the terminal, file
   writes, administrator actions, permission answers or the raw key stream of other windows. This is the same idea
   as isolated apps and their broker.
4. **The system layer leaves the theme's reach.** Permission prompts, notification banners and their actions, privacy
   indicators (camera, microphone, screen sharing), polkit/keyring prompts and the lock screen are drawn by LordOS
   above any theme. A theme can't hide, fake or answer them.
5. **Trust and recovery.**
   - A one-time confirmation naming the author: "This theme isn't from LordOS…".
   - A watchdog: an exception at start, no first frame within a few seconds, long stalls or repeated crashes put the
     previous theme back, mark this one failed and keep the error for Report.
   - A fixed key combination that always restores Lord Flow.

**Order of work:** first 4 and 3, which make even our own themes safer, then 1, 2 and 5.

**Effort:** about 10–15 h plus a security review (Claude Security scan and the maintainer's review). It needs the
maintainer's approval and AGENTS.md entries: the new theme build path, the per-user themes folder and the restricted
API.

## Part 3 — approved themes get a star: the `LordOS-themes` repository

Like LordOS-wallpapers. The repository holds each approved theme's source, screenshots, README, license and
provenance, and a `catalog.json`.

1. **Submit.** An author opens the issue (or a pull request) from the plugin.
2. **Review.** LordOS runs the stage 2 checks plus a human review: code, provenance and license, translations, right
   to left, light and dark, several displays, and the THEMES-GUIDE checklist. Findings go back in the issue.
3. **Approve.** The theme moves into `lordbasex/LordOS-themes` with the star. LordOS builds it reproducibly and signs
   the result with a **themes sub-key**, separate from the release key, in a signed manifest of its own.
4. **In LordOS.** Settings → Appearance → Desktop style gets a "Community" tab with the catalog. Starred themes show
   **"Verified"**, install with one click, and still run with the restricted API of part 2. Unverified themes can
   still be installed from a file with the warning.
5. **Updates and withdrawal.** Updates follow the same path. A theme that stops passing review is pulled from the
   catalog and turned off with a notice.

This is THEMES-PLAN.md stage 3, with the repository modeled on LordOS-wallpapers (catalog, per-item folders, README
index, SHA-256 per file). **Effort:** about 4–6 h after part 2, plus the signing step on the maintainer's side.

## Part 4 — app skins: as far as Files becoming the XP Explorer

Today a theme draws the whole desktop (frames, bars, menus, Dock, panels) and gives the apps their colours, shapes and
fonts through tokens. **The inside layout of each native app belongs to the app.** A theme can recolour Files, but it
can't turn Files into the XP Explorer. Two levels close that gap.

**Level 1: style packs.** A theme brings:
- an **icon pack**: app icons, file-type icons and toolbar icons, with the same names as ours and SVG or PNG at the
  sizes we use;
- **cursors**, a **sound scheme** (startup, notification, error, empty trash) and **fonts** (allowed licenses only);
- richer **tokens**: bevels, gradients, title and toolbar textures, borders per control state.

This alone gets most of an XP, Mac OS 9 or BeOS look. Settings shows each part with its own switch, so someone can
keep a theme's frames and use our icons. **Effort:** about 3–4 h.

**Level 2: replaceable regions in native apps.** Each native app names the regions a theme may draw, and keeps all the
logic. Files would have:
- `toolbar`;
- `addressBar`;
- `sidebar` (the XP "File and Folder Tasks" pane fits here);
- `itemView` (icons, tiles or details);
- `statusBar`;
- `contextMenu` styling.

A theme registers a component per region. The app gives it a **view model** (the items, the selection, the current
folder and the available actions as functions) and draws the theme's component where its own would be.

**The rule that keeps it safe:** the skin only **asks** for actions: open, copy, rename, move to Trash, show in a
window. Files performs them with its own checks: `lord.fs` rules, protected folders, confirmations, undo. A skin never
calls `lord.fs`. It also runs under part 2's restricted API, so a skin can change how Files looks, never what Files is
allowed to do.

**First demo:** an "XP" theme with Files as the XP Explorer. It has the blue title bar, the Back/Forward/Up toolbar,
the address bar with Go, the left task pane (File and Folder Tasks, Other Places, Details) and the details view, and
uses our own original art in that style, not Microsoft's.

**Then app by app:** Settings, Terminal, Text Editor, Store, Mail, Calendar. Each app documents its regions in
THEMES-GUIDE.md, with a test that the app still works with every region replaced by a minimal stub. **Effort:** about
6–8 h for Files with the demo, then about 2–4 h per app.

## Order and decisions

| Step | Depends on | Decision needed |
|---|---|---|
| Part 1: plugin, development-build workflow | — | Go ahead, and create the `lordos-theme-kit` repository |
| Part 2: the security piece | — | Approve the restricted theme API, the system layer moving out of themes, the per-user themes folder and the theme build path (AGENTS.md) |
| Part 1 + 2: plugin installs on a normal LordOS | 1, 2 | — |
| Part 3: `LordOS-themes` with stars, Verified | 2 | Create the repository and the themes signing sub-key (on the Mac) |
| Part 4, level 1: style packs | 2 (for community themes) | — |
| Part 4, level 2: app skins, Files first (XP demo) | 2 | Which apps follow Files |

Suggested start after 0.8.9.6.2: part 1 and part 2 in parallel (plugin on development builds while the security piece
is reviewed), then part 4 level 1, the Files skin demo, and part 3.
