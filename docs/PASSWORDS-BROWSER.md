# Passwords in the browser

Design, 2026-12-23; connector (stage 1) approved by the maintainer on 2026-12-28 and in development. **Not shipped, and
nothing is installed in any browser.** Approved: the small program, its socket, `lord-vault`'s verbs, LordOS's prompts and the
page in Passwords (A1, A2, A3, A5), with three rules: each browser is allowed once by the person; the first time on each site
LordOS asks, and again after the vault locks; the browser gets the login of that site and never the vault. The rest of
[Approvals](#approvals) is still to be asked. Our own extension is the route chosen (b); route (a) stays as studied.

The goal: the logins kept in Passwords can be used, saved and updated in the browsers, installed from Passwords in one
click. It works as KeePassXC does: the browser starts a small program (native messaging), that program talks to a socket
of the session, and the person approves each browser once.

Marks used below: **[doc]** the vendor's own documentation or source says it (linked), **[VM]** tried on a test VM (Debian
13.7, Chromium 156, Firefox ESR 153.9, 2026-12-23), **[unverified]** neither.

## How the others do it

From public documents only, read on 2026-12-28. **[doc]** the maker says it, **[people]** only users or forums say it, **[?]** we
found nothing, and a cell about others with no mark is what is commonly known of them, not checked. Ideas were taken, never code, texts, icons or names.

| | 1Password | Apple Passwords (iCloud Passwords in Chrome, Edge, Firefox) | Bitwarden | LordOS, this stage | What LordOS would need for the rest |
|---|---|---|---|---|---|
| **Pairing a browser** | None by the person for well-known browsers; others are added to a list, on Linux a root file [doc 1, 3] | A six-digit code shown by the system, typed in the extension [doc 5]. Asked again each time the browser restarts [people] | A switch in the desktop app; optionally a check each time the link is made [doc 7] | A six-digit code LordOS shows and the person types in the extension, once for each browser profile | Installing the extension: A6, A8 to A12 |
| **Who is calling** | The browser's code signature (macOS, Windows). On Linux, that it seems installed by the package manager and belongs to root [doc 1, 2]. The extension's id and the native messaging file [doc 2] | [?] | [?] | The program's file, the browser's root-owned file from a closed list, the extension's id, no tracer, no sandbox; then the browser's own key from the pairing | A fixed Chromium id: A11 |
| **What reaches the extension** | The accounts and encryption keys: the extension opens the vault itself [doc 1] | One login at a time [?] | The vault is in the extension; the app only unlocks it [doc 7] | One login of that site. No list, no key, no vault | Nothing |
| **Asking** | For the session. An optional "ask before filling" since August 2025, after the clickjacking study [doc 4] | Before anything is given to an app: "exposes no credential information to an app until a user consents" [doc 6] | For the session; optional master password again for an item [doc 8] | LordOS's own prompt, the first time for each login on each site until the vault locks; saving always | Fingerprint or key again for each use, as an option of an item |
| **Locking** | App and extension lock together [doc 1, 2] | With the browser's end [people] | Together, if set [doc 7] | One lock, LordOS's. Everything the browser was allowed is forgotten with it | Nothing |
| **Unlocking** | Password, fingerprint, system sign-in; security keys as the account's second factor | Mac's password or Touch ID | Master password, PIN, biometrics (polkit on Linux) [doc 7] | Passwords' own window: password, key file, **security key (YubiKey)**, recovery key. The extension has no field for any of them | Fingerprint for the vault: another design |
| **Sub-domains and look-alikes** | The whole site by default ("including subdomains", related sites too); "exact host" for each address [doc 9] | A site and the apps it names; nothing about look-alikes [doc 6] | "Base domain" by default; host, exact, regular expression, never [doc 10] | The exact host by itself. Another host of the same registrable domain is named and picked by the person. Look-alikes, other ports, `github.io` neighbours: nothing | "Exact only" and "never" for each address of an item. The public suffix list: a dependency (A10) |
| **Frames, clickjacking** | "It's a browser-level limitation" [doc 4] | [?] | [?] | Nothing filled in another site's frame from the page; the choice is in LordOS's prompt, which no page can cover | Nothing |
| **Save and update** | Offers both [doc 11] | Offers both [doc 5] | Offers both | Both, asked in LordOS's prompt | Nothing |
| **One-time codes** | Filled | "Filled in automatically" [doc 5]; set up from a QR code on the page | Copied or filled | Filled; the secret never leaves the vault | Setting one up from a page's QR code: a new verb |
| **Passkeys** | Saved and used from the extension; a button leaves it to the security key [doc 12] | In Safari and apps; in other browsers [?] | Saved and used from the extension; "Use your device or hardware key" [doc 8] | Not touched: the browser and the key, by themselves | [Passkeys](#passkeys) |
| **Sites with a security key** | The button above [doc 12] | The browser's | The button above [doc 8] | Not touched | Nothing: `71-lordos-fido.rules` is already in the package |
| **Cards, addresses, identities** | Filled | Cards in Safari | Filled | No | Its own matching rules and prompts; no site to match a card to |
| **Sign in with…, sharing, breach alerts** | Yes | Sharing groups, security recommendations | Sharing, reports | Passwords has its own report; nothing in the browser | A design each. An alert about a site must not tell the network which sites there are |
| **Works without its app** | Yes: it has the vault | No | Yes | No. It says so | Not wanted |

1 [browser connection](https://support.1password.com/1password-browser-connection-security/) ·
2 [browser security](https://support.1password.com/1password-browser-security/) ·
3 [other browsers](https://support.1password.com/additional-browsers/) ·
4 [clickjacking](https://1password.com/blog/clickjacking-what-it-means-for-1password-users) ·
5 [iCloud for Windows](https://support.apple.com/guide/icloud-windows/icw76039ec0f/icloud) (we found no page of Apple's that explains the code on a Mac) ·
6 [Platform Security](https://support.apple.com/guide/security/password-autofill-security-sec7aefe77c3/web) (it doesn't describe the extension) ·
7 [Bitwarden biometrics](https://bitwarden.com/help/biometrics/) ·
8 [Bitwarden passkeys](https://bitwarden.com/help/storing-passkeys/) ·
9 [autofill behavior](https://support.1password.com/autofill-behavior/) ·
10 [URI match](https://bitwarden.com/help/uri-match-detection/) ·
11 [save and fill](https://support.1password.com/save-fill-passwords/) ·
12 [1Password passkeys](https://support.1password.com/save-use-passkeys/).
Not read: 1Password's security white paper (its page didn't come up as text) and Bitwarden's protocol document (not found).

**What we take.** The six digits (Apple). A closed list of browsers whose file is root's (1Password on Linux). One lock for both.
Consent outside the program that asks (Apple). A plain way out to the security key (all).

**What is better here.** The extension never has a key or the list, so stealing its storage gives one site at a time and only with
LordOS asking. The question is drawn by the desktop, over every window: a page can't cover it and an AI agent can't
answer it. **What we can't match.** Linux has no code signatures for programs, so "it is really Chromium" means "that is
root's file". The vault isn't in the browser: without LordOS there is no login. And 1Password says of itself what is true here
too: it is "unable to detect if a browser is being controlled by malware" [doc 1].

## Two routes, one program

| | (a) The KeePassXC-Browser extension, as published | (b) Our own extension |
|---|---|---|
| Who writes it | The KeePassXC project (GPL-3.0); people install it from their store page | LordOS (MIT), `assets/browser/passwords/` |
| Store accounts of ours | None | Chrome Web Store, and addons.mozilla.org for Firefox outside Debian. None for Debian's Chromium and Firefox ESR |
| Where it can be had today | [Chrome Web Store, Firefox Add-ons, Edge Add-ons](https://github.com/keepassxreboot/keepassxc-browser) [doc] | Nowhere |
| What the page's extension receives | Every login that matches the address, passwords included, in one answer (`get-logins`), before the person picks | The list without passwords; one password after a click |
| Who chooses | LordOS's own prompt the first time for a site; then the extension's menu | The extension's menu, and LordOS's prompt the first time for a site |
| What the person reads | KeePassXC's name and texts ("KeePassXC is not running") | LordOS's, in the languages we write |
| Its permissions | Every site, `cookies`, `webRequest`, `clipboardWrite`, `privacy`, `offscreen`, `activeTab`, `https://api.github.com/` ([README](https://github.com/keepassxreboot/keepassxc-browser)) [doc] | Every site, `nativeMessaging`, `publicSuffix`. No network |
| Can its behaviour change without us | Yes: the protocol document says it is "still under development" | No |

**Recommendation: both, on one program and one socket, (a) first.**

1. **(a) first.** It needs no account, no review and no signature, works in Chrome, Chromium, Edge, Brave and Firefox, and
   people coming from KeePass already have it. It proves the whole path (program, socket, approval, matching, prompt) with
   an extension we don't have to defend.
2. **(b) after**, as the one Passwords offers by default once it is ready: it hands over less, speaks LordOS's languages
   and installs in Debian's own browsers without any store.

Our extension can speak the same protocol. It would use the same envelope (key exchange, association, sealed messages)
under **its own host name**, `org.lordos.passwords`, with two more actions of ours (a list without passwords, and one login
by its id), because the published `get-logins` can't be asked for less. So there is one program, one socket and one place
that decides, and two manifests that name them. Today `host.js` sends plain JSON to the stand-in; it is the only file that
would change. It would need the box cryptography in JavaScript (browsers have X25519 but not XSalsa20): written by us
from the public specification, about 150 lines with its test vectors.

### What route (a) needs, checked

Sources: the published [`keepassxc-protocol.md`](https://github.com/keepassxreboot/keepassxc-browser/blob/develop/keepassxc-protocol.md),
the project's [troubleshooting guide](https://github.com/keepassxreboot/keepassxc-browser/wiki/Troubleshooting-guide) and
[user guide](https://keepassxc.org/docs/KeePassXC_UserGuide).

- **Host name:** `org.keepassxc.keepassxc_browser`, in `org.keepassxc.keepassxc_browser.json`. It must allow
  `chrome-extension://oboonakemofpalcgghocfoadofidjkkk/` (Chrome Web Store),
  `chrome-extension://pdffhmdngciaglkoonimfcmckehcpafo/` (Edge) and `keepassxc-browser@keepassxc.org` (Firefox) [doc].
- **Clash with an installed KeePassXC: yes, on that name.** KeePassXC writes its file in the person's folders
  (`~/.config/chromium/NativeMessagingHosts`, `~/.mozilla/native-messaging-hosts`…) when its browser integration is turned
  on for a browser [doc]. A browser starts one program per name and looks in the person's folder first (Firefox: its
  [source](https://github.com/mozilla-firefox/firefox/blob/main/toolkit/components/extensions/NativeManifests.sys.mjs);
  Chromium: tried with two files of the same name [VM]). So LordOS puts its file only in the **system** folders: KeePassXC, if the person set it
  up, keeps winning, and nothing of theirs is ever overwritten. Passwords must see that file and say "KeePassXC is
  answering this browser", with no button that removes it. Our own extension has its own name and clashes with nobody.
- **Not by package:** Debian has `webext-keepassxc-browser`, but it depends on `keepassxc-full`
  ([package](https://packages.debian.org/trixie/webext-keepassxc-browser)) [doc], so it would install KeePassXC. The person gets it from
  their browser's store.
- **Cryptography ("box"):** the protocol names TweetNaCl's `box`: X25519, HSalsa20, XSalsa20 and Poly1305, with 24-byte
  nonces, the answer using the request's nonce plus one. `lord-vault` has X25519 and Poly1305 (Monocypher) and a Salsa20
  block (`kdbx.c`, for KDBX 3.1). It lacks HSalsa20 (the same rounds, another output), XSalsa20 on top of both, and NaCl's
  message layout: about 100 lines, no new library, tested with NaCl's published vectors.
- **What that cryptography is worth:** the public keys are exchanged in the clear and nobody vouches for them, so it doesn't
  stop another program of the same person. What it does give us: the passwords travel sealed from `lord-vault` to the
  extension, and neither the small program nor `lord-server` ever sees one.
- **Associating:** the extension sends `associate` with a new identification key; KeePassXC asks the person for a name and
  keeps the key. Later the extension proves itself with `test-associate` and that same *public* key, which the document
  itself calls "a tiny flaw": whoever reads the extension's storage can present it. We treat it as the name of an
  approved browser, never as proof.
- **Conditions for other programs:** we found none, in the README, the protocol document or either guide. There is a
  precedent: [KeePassNatMsg](https://github.com/smorks/keepassnatmsg), a KeePass 2 plugin for "use with the
  keepassxc-browser browser extension", from another author. Not finding a condition isn't permission: **the maintainer
  should write to the project before we ship it**, because their extension would say "KeePassXC" to LordOS's users and
  their tracker would get our bugs.
- **Gaps in the document:** the list of error codes isn't in it (only one example), nor how `get-databasehash` must be built,
  nor what the extension does with an old version number (it says which actions need "KeePassXC 2.7.0 and newer", so we
  must answer a number of theirs). Where the document is silent we ask the project or watch the extension run. We don't
  read their source for it.
- **Licence:** KeePassXC and its extension are GPL and LordOS is MIT. We implement from the published document only. No code,
  text, icon or translation of theirs is copied or adapted, and their name appears only to say what it works with.

**Actions we would answer**

| Action | Answer |
|---|---|
| `change-public-keys` | A new key pair for each connection |
| `associate` | LordOS's own prompt; kept in the vault with the browser's name and the date; can be removed in Passwords |
| `test-associate`, `get-databasehash` | Whether that browser is still approved. The "hash" is a random number of the vault's, not a hash of any file |
| `get-logins` | Our [matching](#matching), then only the logins allowed for that site. HTTP sign-in dialogs (`httpAuth`) get nothing at first |
| `get-totp` | The code of a login already allowed for a site in that connection |
| `set-login` | After LordOS's own prompt, always. The group it names is ignored |
| `generate-password` | From `lord-vault`'s generator |
| `get-database-groups` | One fixed group, "Passwords": the person's categories aren't told |
| `lock-database` | Locks |
| signals `database-locked`, `database-unlocked` | Sent |

**Refused, always:** `create-new-group` (a browser doesn't organise the vault), `request-autotype` (it would have LordOS
type into other windows), `passkeys-get` and `passkeys-register` ([Passkeys](#passkeys)), and every action not in the
table, with an error and nothing done.

## The path

```
 page ── content script ── extension's background ── native messaging (stdin/stdout)
                                                            │
                               lord-pwproxy (root's file, static, no arguments of ours, keeps nothing)
                                                            │ $XDG_RUNTIME_DIR/lordos/passwords-browser
                                                       lord-server ── who is calling? the prompt, the limits
                                                            │ private channel (vc_request_wait, VW_SREQ)
                                                       lord-vault ── the keys, the matching, the logins
```

**The small program, `lord-pwproxy`** (working name). C, libc only. The browser starts it as the person. It copies messages
between its standard input and the socket, checks sizes and ends with the browser. It has no key, parses nothing it
doesn't need to and holds no login. `/usr/lib/lordos/bin/lord-pwproxy`, root's, not writable by others.

**One message, one program, one connection.** The extension uses `sendNativeMessage`: the browser starts `lord-pwproxy`, gives it
one question, takes one answer and it ends. So no connection means anything by itself. "This browser" is the key it got when it
was paired; "this site, until it locks" is a list `lord-vault` keeps in memory and wipes with everything else when the vault locks.

**Where a password passes.** Filling: `lord-server` hands `lord-vault` the write end of the connection, `lord-vault` writes the answer
in it, and `lord-server` never has the password. Saving: what the person typed comes through `lord-server`'s memory, as a password
saved from the Terminal does, and is wiped once `lord-vault` has it. We don't seal it from the extension to `lord-vault` (A4): both
ends of that seal could be read by the same programs that can read the browser, so it would protect from nobody new.

### Who is calling: what LordOS can know

A browser is a program of the same person, like any other. Linux tells us this about whoever is at the other end of the socket:

| What we look at | How | What it proves | How it is got round |
|---|---|---|---|
| The account | `SO_PEERCRED` | Another account can't | It doesn't stop this person's programs |
| The very process | `SO_PEERPIDFD`, then its `/proc` folder kept open | We look at that process and not at another with its number | |
| Its program | `/proc/<pid>/exe`: the same file as the `lord-pwproxy` beside `lord-server`, root's | Our code talks to us, unmodified: static, so nothing can be preloaded | Starting it by hand: anybody may |
| Who started it | Its parent's `exe`, in a closed list, root's file, still its parent when we look again | A real browser started it | Starting a real browser with another profile, an extension of its own, or remote debugging |
| Which extension | The arguments the browser gives it | The browser says it is ours | The same: the browser was told to by whoever started it |
| A tracer | `TracerPid` of both; the package sets Yama's `ptrace_scope` 1 | Nobody is attached now | A program can trace what it started itself |
| A sandbox | Root, mount, pid and user namespaces are ours; no `.flatpak-info` | No Flatpak app or container | |
| What the browser runs inside | Nothing tells us | | Extensions, pages, a debugger's commands |

So the checks keep out everything that isn't a real browser, and nothing more. **They are an obstacle, not a wall.** What
protects the logins is behind them:

1. **The vault is shut** until the person opens it in Passwords' own window.
2. **Six digits.** LordOS shows them in its own card, black in every capture; the person types them in the extension's page, in the
   browser they are looking at. A program that starts a hidden browser and asks makes a card appear, but has no digits to
   give: a "Yes" pressed out of habit isn't enough, because there is no "Yes". Three tries, two minutes, one card at a time.
   The browser then gets a random key of 256 bits; the vault's side keeps only its hash.
3. **The first time for each login on each site, LordOS asks,** and shows what it found. Before the yes the browser is told
   nothing: not the user names, not the titles, **not even whether there is something**.
4. **Limits:** one question at a time; ten new sites in ten minutes; three refusals in a row turn the browser off until the person
   turns it on in Passwords; thirty fills a minute.
5. **Everything is forgotten when the vault locks.**
6. **An AI agent can neither answer nor cause.** The prompts are out of its reach at every level, and a pairing, a pick, a fill or a
   save is refused while the last click or key was an agent's: it can press the extension's menu, and gets nothing.

**What a hostile program of the same person can't do through this:** get a login of a site the person hasn't allowed since the vault
was opened; list what there is; learn that a site is there; guess passwords (`check` says nothing before a yes); pair itself.

**What it can do, and we say so.** All of it needs a program of the person's own account, already running:

- **Read the browser's folder, take the extension's key from it,** start the browser with an extension of its own and ask as if it were
  that browser. For a site already allowed since the vault was opened it gets that login, with no question. For any other,
  a prompt appears that the person didn't ask for. This is the real limit of the design.
- **Take what the browser has:** its cookies, the pages, what is typed in it, what was filled. True today without this.
- **Stand in for LordOS's socket,** and receive what the extension sends: the passwords of forms the person asked to save, and the
  six digits. The extension sends a typed password only after a press on "Save…", or for a site already allowed.
- **Show a window that looks like ours** and ask for the six digits or the master password. The card says where to type the digits.
- **Watch the keys of an X11 program:** a browser running under Xwayland can be read by other X11 programs. Chromium and Firefox
  use Wayland here by default.

### What it may ask

The closed list, version 2. One message, one answer; an unknown word, a missing part or one too many is an error. Every message may
carry `vault` (the vault it is for; today only `main`), and all but `hello`, `unlock`, `pair` and `code` need the browser's `key`.
Every vault has its own browsers, its own allowed sites and its own lock.

| Ask | Carries | Gets back |
|---|---|---|
| `hello` | | `ready`, `locked`, `none` (no vault), `off` (turned off in Passwords), or `pair` (this browser isn't allowed yet) |
| `unlock` | | `ready` when the person has opened it in Passwords' window, or `cancelled` |
| `pair` | | a number for this pairing. LordOS shows the six digits |
| `code` | that number, six digits | the browser's `key`, once |
| `site` | the page's address | `ask` or `allowed`, and whether it is a "never here" |
| `logins` | the address | the logins already allowed there: id, title, user name, host, `exact` or `site`, whether it has a code. Never a password. Before a yes: `ask` |
| `pick` | the address, `login` or `code` | LordOS's prompt; then the one login the person picked, as in `logins`. It is allowed there until the vault locks |
| `fill` | id, address, `login` or `code`, what was shown of it | that user name and password, or that code. Refused if the login isn't what was shown any more |
| `check` | address, user, password | for a site already allowed: `new`, `same` or `changed`. Before: `ask` |
| `save` | address, user, password | LordOS's prompt decides: new, change that one, keep apart, never here |
| `generate` | | a new password |
| `open` | | opens Passwords |

There is no way to list the vault, read notes, cards, documents, keys or attachments, delete, or export, and `lord-vault` takes these
questions only from `lord-server`'s own code: not from JavaScript, not from an app.

**https only.** A login is given to an `https` page, or to this computer's own (`localhost`, `127.0.0.1`, `[::1]`). The first design also
filled plain `http` pages the login was saved for (a router); the maintainer's text for this stage says https only, so the connector
gives nothing there and the menu says why. [To decide](#left-for-the-maintainer).

An entry may have several addresses and fields of its own, as KeePass files have. How they are stored is
`docs/PASSWORDS-KDBX.md`'s matter, not this one's: here an entry is a user name, a password, perhaps a 2FA code, and a
list of addresses, and "Always Here" adds one to it.

## Matching

The rules are in `match.js`, with tests, and LordOS runs its own copy again before letting go of anything. The page's
address is always the browser's word (`sender.origin`), never text from the page.

| The login was saved for | The page is | |
|---|---|---|
| `https://www.example.com` | `https://www.example.com` | **exact**: offered |
| `http://example.com` | `https://example.com` | **exact**: the site moved to https |
| `https://accounts.example.com` | `https://www.example.com` | **site**: listed apart, "Saved for accounts.example.com". Asked in the toolbar's popup: "Always Here" or "Use Once" |
| `https://example.com` | `http://example.com` | **insecure**: named, never filled |
| `https://example.com` | `https://example.com:8443` | nothing: another port is another server |
| `https://ana.github.io` | `https://eve.github.io` | nothing: `github.io` is a public suffix |
| `https://example.com` | `https://examp1e.com`, `https://example.com.evil.test`, `https://xn--…` | nothing |
| `http://192.168.1.1` | `http://192.168.1.10` | nothing: an address is only itself |

- **Public suffixes.** "The same site" means the same registrable domain, both on https and the default port. The browser
  knows the list since Chrome 153 and Firefox 153: [`publicSuffix`](https://developer.chrome.com/docs/extensions/reference/api/publicSuffix),
  a permission without a warning ([list](https://developer.chrome.com/docs/extensions/reference/permissions-list)) [doc].
  That is why the extension asks for version 153. LordOS's side uses Debian's `publicsuffix` package, not the browser's word.
- **Look-alikes** need no list of their own: a site that isn't the saved one gets nothing, and the menu shows its real name
  (`xn--…` as such). An empty menu where there should be a login is the warning.
- **http.** A login saved for a plain page (a router) is filled there, with a warning. One saved for https never is.
- **Forms that send elsewhere** aren't filled: to another site, from https to http, or to where can't be told. The menu says so and
  names every place. **No button overrides it.** Some sites do sign in through another company's address; there the person
  copies the password from Passwords. We prefer that to a question most people would answer yes to.
- **Frames.** Inside another site's page our menu offers nothing. The toolbar's popup, which no page can draw over, says whose
  form it is and fills it there. A frame whose surroundings the browser doesn't tell counts as another site's. A
  sandboxed frame has no address and gets nothing.
- **Fields nobody sees** are never filled: no size, off the page, transparent, clipped, hidden, or under something else. Only
  the user name and password (or code) of one form are written, checked again at the moment of writing.
- **Nothing is filled without a click** or key in our own menu: not on load, not with one match.

### One verdict, one place to answer

Two rounds of review found ways around the first code, always in the same two spots: deciding from something the page says, and
asking the person where the page can reach. So both are now one thing each.

**The verdict** (`verdict()` in `match.js`). Everything a page declares that matters goes in: every address its form can send to
and what is around its frame. One frozen answer comes out: where this is (the page, a frame of its own site, a frame in
another's), whether it may be filled, and if not, why and every place that made it so. The menu, a pick in it, the popup
and the moment before writing all use that answer as it is. What can't be read (too many addresses, too long, not an
address, no list) is a no like any other. No request carries a "the person agreed": there is nothing to agree to.

**The place to answer is the toolbar's popup.** It is the browser's window: no page can draw over it or press in it. A click in the
page can do this much and no more:

| In the page | Chromium | Firefox |
|---|---|---|
| Pick a login of this very address | Fills it | Opens the popup: "¿Completar este inicio de sesión en www.example.com?" |
| Pick a login of another host of the site | Opens the popup | Opens the popup |
| "Guardar…" or "Actualizar…" in the card | Opens the popup | Opens the popup |
| "Ahora no", suggest a password, unlock (LordOS's prompt), open Passwords | Does it: nothing is given away or changed | Does it |

If the browser doesn't open the popup, the page says to press the button in the toolbar.

**Why Chromium may fill and Firefox may not.** Any site can lay something over an extension's menu, or make it transparent, and get a
click meant for something else ("DOM-based extension clickjacking",
[Marek Tóth](https://marektoth.com/blog/dom-based-extension-clickjacking/), 2025, against eleven password managers). Our menu is in a closed
shadow root in the browser's top layer, and a click counts only if the browser says a person made it, the menu has been
still and in sight for 450 ms, nothing around it is transparent or filtered, nothing else is in the top layer (components
are looked into, closed ones too), no page transition is running and the button isn't covered at its centre or corners
(`guard.js`). That isn't enough by itself: a page's script can run after our checks and before the screen is drawn. Chromium
tells us what was really shown (`IntersectionObserver` with `trackVisibility`), and without its yes a click doesn't count. Firefox
has no such thing, so there nothing is filled from the page.

**The popup can't be covered, but it can be opened at a bad moment,** with the person clicking fast or hitting keys in a page that asked
for it. So nothing in it has the focus, no button answers until half a second after each drawing, any key or click before
that starts the half second again, and held keys don't count. Names and addresses are never cut short. Each question
ends with the popup closed or another question, never with something done that the next question would have asked.

When LordOS's own prompt exists and asks about that login, it takes this popup's place, so there is never one after the other.

```
 ┌──────────────────────────────────────────┐   ┌──────────────────────────────────────────┐
 │ 🔑 Contraseñas de LordOS                 │   │ 🔑 Contraseñas de LordOS                 │
 │ ¿Completar este inicio de sesión en      │   │ ¿Guardar este inicio de sesión en        │
 │ www.example.com?                         │   │ Contraseñas?                             │
 │  E  ana                                  │   │  a  ana                                  │
 │     Example Accounts                     │   │     www.example.com                      │
 │ ⚠ Este inicio de sesión se guardó para   │   │ ⚠ Contraseñas tiene este usuario con     │
 │   accounts.example.com…                  │   │   otra contraseña, guardada para         │
 │                                          │   │   accounts.example.com.                  │
 │ (Cancelar) (Siempre acá) [Usar una vez]  │   │ (Ahora no) (Actualizar esa)              │
 │                                          │   │                      [Guardar aparte]    │
 └──────────────────────────────────────────┘   └──────────────────────────────────────────┘
```

### An approval covers what was on the screen

One rule for filling, saving, updating, unlocking and remembering an address, kept in one place (`desk.js`):

- Every surface with buttons, the menu in the page and the popup, is drawn from a **sheet**: a frozen picture of what it says, with a
  random number, and behind each button the exact action, kept in the background. A press sends the number and the
  button's name, nothing else. It can't mean anything that wasn't drawn.
- A sheet is good for one press. A newer one, or any change in what it was made from, makes it worthless: "nothing was
  done", and asked again.
- What is being looked at doesn't change: a password typed while the popup asks about another waits its turn.
- **LordOS checks it too.** `fill` carries what was shown and `save` the entry's mark, so an entry edited somewhere else in between
  isn't given or overwritten.
- **Unlocking only unlocks.** Afterwards the question is asked as things are then: "save" never turns into "overwrite".
- An entry of another host of the site is named, and keeping the new one apart is the main button.

It is tested as a property, not case by case: `pwext_approval_test.mjs` plays random sequences of pages loading, forms changing,
passwords typed, the vault locked, unlocked and edited from elsewhere, time passing, and a person pressing buttons, late
ones and gone ones too. After each event it checks that a password reached a page, or the vault changed, only by a press
and exactly as that button's screen said.

The program and `lord-vault` must keep the same rule: LordOS's own prompts are drawn from such a sheet, and the answer carries its
number.

### What the page can change under us

Between the look and the fill the page's scripts may run. So everything the verdict rests on is read again when it is used:

- **Where the form sends.** The form's address, and that of every button and image that belongs to it, also those outside it. Read
  when the menu opens, when a login is picked and right before writing; if they changed, nothing is written.
- **The page's own names.** A field called `action`, `elements` or `parentElement` hides that property of its form. Nothing is
  read as a property of the page's elements where that can happen, only through the browser's own functions (`pw.raw` in
  `detect.js`).
- **The fields.** The same elements, the same kind of form, still a password field, brought onto the screen, visible, and
  reachable at their centre: clipped, or under something as big as half the field, is no. The password goes first, so
  what the page does on seeing the user name comes too late.
- **The document.** The answer goes to the document that asked. One that navigated is another one.

**What stays possible for a hostile page,** and nothing in an extension can stop:

- **Once filled, the page has the password.** Its scripts can read the field, send it anywhere or change the form afterwards. That is
  what filling is. A site with somebody else's script in it takes what is filled there, as it would take what is typed.
  What the extension guarantees is *which address* gets it.
- **To trick the person** with words: "press the key, then Completar, to win". The matching limits it to that site's own logins.
- **In Chromium, to flicker:** the browser looks at most every 100 ms. A cover drawn only between two looks would be missed.
  We haven't seen it done. LordOS's prompt, the first time for each site, is the answer to it.
- **To be seen from outside:** a small window of the page's own (picture in picture) or another program's window over the
  browser. The browser doesn't count those as covering.
- **To know the extension is there** when the person uses a sign-in field: an element of ours appears in the page. It can't
  see inside.
- **To draw a copy of our menu** and ask for the master password. Ours never asks for it, and says so.
- **To offer a password of its choosing** to "Save?", by writing it in the field before the person sends the form. A change keeps
  the old one in the entry's history.

## What the person sees

Our own extension. In the field, the key; then the menu:

```
 Correo      [                              ]
 Contraseña  [                          (🔑)]
             ┌──────────────────────────────────┐
             │ 🔑 www.example.com               │
             │ 👤 ana@example.com               │
             │    Example                       │
             │ 👤 ana.trabajo@example.com       │
             │    Example (trabajo)             │
             │ 👤 ana                           │   another host of the same site:
             │    Guardada para accounts.exam…  │   the popup asks
             │ ──────────────────────────────── │
             │ 🔑 Abrir Contraseñas             │
             └──────────────────────────────────┘
```

**The keyboard:** Alt+Down in the field opens the menu; Alt+Shift+P opens the toolbar's popup (it can be changed in the
browser). **Several accounts** are rows of the same menu.

**LordOS's own prompts** (drawn by the session, over everything, black in screenshots):

```
 ┌────────────────────────────────────────────┐   ┌────────────────────────────────────────────┐
 │ ¿Dejar que Chromium use Contraseñas?       │   │ Chromium pide un inicio de sesión          │
 │ Vas a poder completar y guardar            │   │ para www.example.com                       │
 │ contraseñas desde este navegador.          │   │  [x] ana@example.com                       │
 │ Extensión: Contraseñas de LordOS           │   │  [ ] ana.trabajo@example.com               │
 │              (No dejar)  [Dejar]           │   │  [x] No preguntar por este sitio hasta     │
 └────────────────────────────────────────────┘   │      que se bloquee                        │
   once for each browser                          │              (No dejar)  [Dejar]           │
                                                  └────────────────────────────────────────────┘
```

**Locked.** The menu says "Contraseñas está bloqueada" and **Desbloquear…**. The master password is typed in LordOS's prompt.
The browser has no field for it and never will.

**Save and update.** When a form is sent with a password that isn't kept, and the sign-in field is gone on the next page (a
wrong password leaves it there), a card at the top corner:

```
                                   ┌─────────────────────────────────────────────┐
                                   │ 🔑 Contraseñas de LordOS                    │
                                   │ ¿Guardar este inicio de sesión en           │
                                   │ Contraseñas?                                │
                                   │ 👤 nueva@example.com                        │
                                   │    www.example.com                          │
                                   │                   (Ahora no) [Guardar…]     │
                                   └─────────────────────────────────────────────┘
```

**Guardar…** takes the question to the toolbar's popup, where it is answered. A changed password says "¿Actualizar la contraseña
guardada…?" and changes that entry. The value waits at most a minute in
the extension's memory (longer only while the popup is showing it), never on disk. If it was typed inside another site's page, only the popup offers it. A browser
that shuts the extension's background down in that minute loses the offer, not the password the person typed.

**A new password.** In a new account's or a change's field the menu starts with "Sugerir una contraseña segura", shows it and
writes it in both fields.

**2FA codes.** In a code's field the menu lists the logins that have one, and writes the six digits. The secret never leaves
`lord-vault`.

**Private windows.** Browsers keep extensions out of them until the person allows it. There, filling works and saving is never
offered.

### Sites that use a security key

A site that asks for a YubiKey (WebAuthn) talks to it through the browser. Our extension has nothing there: it doesn't replace
`navigator.credentials`, asks for no such permission, and its menu never appears over the browser's own window. The key's file
(`/dev/hidrawN`) is opened by the browser, so the person needs access to it: LordOS's package has
`packaging/udev/71-lordos-fido.rules`, which gives FIDO keys to the group `plugdev`, because our sessions have no seat for
systemd's `uaccess` to use. Without it the browser says that there is no key. Results: [Tests of the connector](#tests-of-the-connector).

### Passkeys

**Design only. Nothing of this is written, and each part needs its own yes.** What 1Password and Bitwarden do: when a site makes or
asks for a passkey, the extension answers instead of the browser, with a button to leave it to the security key.

**How an extension can answer**

| Way | Browsers | What it is | Verdict |
|---|---|---|---|
| Replace `navigator.credentials.create` and `get` in the page (a script in the page's own world) | Chromium, Firefox | What the extensions of other managers do. The page can see it and undo it; sites that look at the answer closely may refuse; `isUserVerifyingPlatformAuthenticatorAvailable` and autofill from the field ("conditional") must be imitated too | The only one that works in both. Everything sent from there is the page's word: the address must come from the browser (`sender.origin`), never from it |
| [`webAuthenticationProxy`](https://developer.chrome.com/docs/extensions/reference/api/webAuthenticationProxy) | Chromium 115 and later | The browser hands every request over, made for remote desktops. While attached, "normal WebAuthn processing is suspended": **the security key stops working** unless we do its part as well. One extension at a time | Not for this |
| A system service the browsers ask ([Credentials for Linux](https://github.com/linux-credentials)) | None yet | No extension: the browser asks the system, as on a Mac or on Windows | The right one when it exists. LordOS would be the provider |

**What `lord-vault` would do.** Make a P-256 key (`p256.c` has the curve; signing with it has to be written and tested against
published vectors, in constant time), keep it in the login's item, and for each sign-in: check that the page's address belongs to
the passkey's site (`rpId`, a suffix of the host and not a public suffix), build the authenticator data (hash of the `rpId`, flags,
counter) and sign it with the hash of the client data. The private key never leaves; what goes out is a signature for one
question. LordOS's prompt each time, "Sign in to github.com as ana?", never "until it locks", because a signature is a sign-in and
nothing was typed. "User verified" may be said only if the person proved who they are in that moment: password or security key.

**Kept as KeePassXC does,** so that the same `.kdbx` works in both: attributes of the entry named `KPEX_PASSKEY_USERNAME`,
`KPEX_PASSKEY_CREDENTIAL_ID`, `KPEX_PASSKEY_PRIVATE_KEY_PEM`, `KPEX_PASSKEY_RELYING_PARTY` and `KPEX_PASSKEY_USER_HANDLE`; another
program that reads them lists two more, `KPEX_PASSKEY_FLAG_BE` and `KPEX_PASSKEY_FLAG_BS`
([its guide](https://keepasspasskey.github.io/docs/user-guide/)). How each is encoded has no published specification we found: it has to be
learnt from files KeePassXC makes, not from its source (GPL), and tried in both directions before we say "compatible".

**What it needs approved:** a private key in `lord-vault` that signs for web sites; two verbs (make, sign) and a third prompt; code of
ours in every page's own world; exporting them (KeePassXC's `.passkey` files are not encrypted). **Before it:** the way out to
the security key, always one press away, and a test that a site registered with a YubiKey keeps working.

## Installing from Passwords

Passwords → Settings → **Browsers** lists the browsers installed, each with a switch. On: the extension is installed and
that browser is allowed. Off: both are undone. Nothing is installed by updating LordOS, and nothing without that click.

```
 Navegadores
 Chromium            Activado · completó 3 veces hoy                    [ on ]
 Firefox ESR         Reiniciá Firefox para terminar                     [ on ]
 Google Chrome       Se instala desde la tienda de Chrome               [ off ]
 Firefox (Flatpak)   Todavía no: Flatpak no deja que hable con LordOS
```

| Browser | How Passwords installs our extension | Root | Store or signature first | The person confirms in the browser | Removing it |
|---|---|---|---|---|---|
| **Chromium** (Debian) | A file of ours, `~/.config/chromium/External Extensions/<id>.json`, naming our package in `/usr/share/lordos` | **No** | **Neither.** Our own key signs the package | No. It is there and on at the next start [VM] | In the browser, and it stays removed [VM]; or the switch in Passwords |
| **Firefox ESR** (Debian) | Its folder in `/usr/share/mozilla/extensions/{ec8030f7-c20a-464f-9b0e-13a3a9e97384}/passwords@lordos.org` | Yes: only system folders may hold an unsigned one | **Neither** | No. On at the next start [VM] | The switch in Passwords. In the browser it can be turned off; whether it can be removed there wasn't tried [unverified] |
| **Google Chrome** (deb) | `/usr/share/google-chrome/extensions/<id>.json` with the store's address | Yes: on Linux Chrome has no such folder for one person ([source](https://chromium.googlesource.com/chromium/src/+/main/chrome/common/chrome_paths.cc)) | Chrome Web Store. A package of ours is documented for Linux too, not tried on Chrome | No ("installed automatically") [doc] | In the browser, and it is remembered [doc] |
| **Microsoft Edge** | `~/.config/microsoft-edge/External Extensions/<id>.json` ([doc](https://learn.microsoft.com/en-us/microsoft-edge/extensions/developer-guide/alternate-distribution-options)) | No | Edge's or Chrome's store; a package of ours is documented for Linux | Not said [unverified] | Deleting the file [doc] |
| **Brave** | Passwords opens the Chrome Web Store page | No | Chrome Web Store | Yes, one click | In the browser |
| **Firefox** (Mozilla's deb or tarball) | Passwords opens the signed file or its page | No | Mozilla's signature, as "self-distributed" (no public page needed) | Yes, **Add** | In the browser |
| … the same, without a click | Policy `normal_installed` in `/etc/firefox/policies/policies.json` | Yes | Mozilla's signature | No | Only turned off in the browser; removed from Passwords. Not proposed for now |
| **Vivaldi, Opera** and others | Passwords opens the store page [unverified] | No | Chrome Web Store | Yes | In the browser |
| **Any Flatpak browser** | Not at first ([below](#flatpak-browsers)) | | | | |

Native messaging needs nothing from the person: the files that name `lord-pwproxy` come in the package, in
`/etc/chromium/native-messaging-hosts`, `/etc/opt/chrome/native-messaging-hosts` (Brave reads this one too,
[source](https://github.com/brave/brave-core/blob/master/app/brave_main_delegate.cc)), `/etc/opt/edge/native-messaging-hosts` and
`/usr/lib/mozilla/native-messaging-hosts` [doc].

**Tried and rejected for Debian's Chromium.** The folder the video extension uses, `/usr/share/chromium/extensions/<name>/`: it
loads, but if the person removes it, it is back at the next start [VM]. A `.json` in that folder: Debian's start script takes it for
an extension and Chromium shows "Error Loading Extension" every time it opens [VM].

**For route (a)** the person installs KeePassXC's extension from their browser's store: Passwords opens the page. Putting
somebody else's extension in a browser by ourselves isn't proposed.

**Two ways, and why one is better.** A *policy* installs an extension the person can't remove (`force_installed`), or can
only disable (`normal_installed`), in [Chrome](https://support.google.com/chrome/a/answer/9867568) and in
[Firefox](https://firefox-admin-docs.mozilla.org/reference/policies/extensionsettings/) [doc], and the browser says "Managed by your
organization". An *external extension* file
([Chrome](https://developer.chrome.com/docs/extensions/how-to/distribute/install-extensions)) installs an ordinary extension:
on Linux without asking, and if the person removes it the browser remembers and doesn't install it again [doc]. We use
external files or the store's own page, no policies, and never `force_installed`.

**One id everywhere.** A Chromium extension's id comes from its key. A folder without one gets an id from its path, and the
store gives its own. So the Chrome Web Store item is created first (as a draft), and its public key goes in our
`manifest.json`: then the package, the store and the program's list of allowed extensions name the same id. If we never go
to that store, we make a key and keep the private half with the release keys.

**Updates.** What LordOS installs as a file updates with LordOS. What comes from a store updates from the store.

### Firefox, corrected

`docs/VIDEO.md` says Debian's Firefox only installs signed extensions, from a test with a policy and a local file. That is
true *for that way*. Debian builds it with `--with-unsigned-addon-scopes=app,system` and `--allow-addon-sideload`
([debian/browser.mozconfig.in](https://sources.debian.org/src/firefox-esr/153.5.1esr-1~deb13u1/debian/browser.mozconfig.in/)) and ships
`extensions.unsignedScopes = 12` [doc]: an extension in the system folder `/usr/share/mozilla/extensions/` needs no
signature. It is how Debian's own `webext-*` packages work. We put ours there, unsigned, on Firefox ESR 153.9: it was active at the first start, with no question [VM]. So Firefox ESR needs neither Mozilla's signature nor a
policy, and the video extension could use the same folder. Mozilla's own builds can't: they have no sideloading since
Firefox 74, only ESR does ([bug 1884677](https://bugzilla.mozilla.org/show_bug.cgi?id=1884677)) [doc].

### Flatpak browsers

Not at first. A sandboxed browser can't start a program outside. Firefox 157 can ask
`xdg-native-messaging-proxy`, behind a preference that is off
([bug 1955255](https://bugzilla.mozilla.org/show_bug.cgi?id=1955255)), and its Flatpak has no permission to reach it
([bug 2078349](https://bugzilla.mozilla.org/show_bug.cgi?id=2078349)) [doc]. KeePassXC says the same: "Flatpak and Snap based
browsers are generally not supported". For Chromium-based Flatpaks we found no support at all [unverified]. We won't open
the sandbox (`flatpak-spawn --host`) to get it. When Firefox turns it on, LordOS could serve that D-Bus name itself with
the same checks: another approval, then.

## Other password managers

- **The browser's own.** Two offers to save and two menus in one field. We don't turn it off behind the person's back:
  Passwords' Browsers page says how, and a later version can offer a button. It needs the `privacy` permission ("Change your
  privacy-related settings"), asked only at that click, for one setting,
  [`passwordSavingEnabled`](https://developer.chrome.com/docs/extensions/reference/api/privacy) [doc]. A policy could do it too
  (`PasswordManagerEnabled`), but the person couldn't undo it, so no.
- **Import first.** Passwords already imports Chrome's and Firefox's exported CSV. The Browsers page offers it.
- **1Password, Bitwarden and the rest:** both menus appear. We don't detect or hide them. Passwords asks to keep one.
- **KeePassXC:** see [route (a)](#what-route-a-needs-checked).

## The stores

Only for route (b), and only for Chrome, Edge, Brave and Mozilla's Firefox. Every step in bold is the maintainer's, in
person: nobody else opens accounts, pays, identifies themselves or accepts terms for him.

| | Chrome Web Store | Firefox Add-ons (AMO) | Edge Add-ons |
|---|---|---|---|
| Cost | [US$5](https://developer.chrome.com/docs/extensions/whats-new), [once](https://developer.chrome.com/docs/webstore/register); the [agreement](https://developer.chrome.com/docs/webstore/program-policies/terms) leaves the amount to Google | We found no fee in Mozilla's documentation; no page says "free" in so many words [unverified] | ["There is no registration fee"](https://learn.microsoft.com/en-us/microsoft-edge/extensions/publish/create-dev-account) |
| Account | **Google account with [2-Step Verification](https://developer.chrome.com/docs/webstore/program-policies/policies)**; the email can't be changed later | **Mozilla account with [two-factor](https://blog.mozilla.org/addons/2021/03/11/two-factor-authentication-required-for-extension-developers/)** | **Microsoft account** (a GitHub one works); personal or company can't be changed later |
| Identity | The agreement allows Google to ask for identification. **He must declare himself [trader or non-trader](https://developer.chrome.com/docs/webstore/program-policies/trader-verification-faq)**; a trader's name, address and phone are shown on the page | None found for signing [unverified] | Personal: the publisher name is checked. Company: documents and a call, "a few days to a few weeks" |
| Privacy policy | Required: it handles user data ([policies](https://developer.chrome.com/docs/webstore/program-policies/policies)) | [Data practices declared in the manifest](https://extensionworkshop.com/documentation/develop/firefox-builtin-data-consent/), required for new extensions since 2025-11-03 | Required if it touches personal data |
| Each permission | [Justified in writing](https://developer.chrome.com/docs/webstore/cws-dashboard-privacy), with the single purpose | Only what it needs ([policies](https://extensionworkshop.com/documentation/publish/add-on-policies/)); readable source | [Justified in writing](https://learn.microsoft.com/en-us/microsoft-edge/extensions/publish/publish-extension), with the single purpose |
| Review, as they publish it | ["a few days", up to "a few weeks"](https://developer.chrome.com/docs/webstore/review-process); access to every site and new developers take longer | ["up to 24 hours"](https://extensionworkshop.com/documentation/publish/signing-and-distribution-overview/), longer if a person reviews it, which can happen after publishing too | "up to seven business days" |
| Not listed | Can be published unlisted [unverified] | Yes: signed for us to distribute, not shown on the site | "Hidden" |

What we prepare for him: the zip, the texts in en, es and pt, pictures at 1280×800, a 300×300 logo, the privacy policy page on
lordos.org, test notes (a reviewer has no LordOS: the page must say so and show a video), and these justifications:

| Permission | Why |
|---|---|
| Content scripts on `https://*/*` and `http://*/*` | A login can be on any site. The script finds sign-in fields and draws the menu when the person uses one. http, for routers and the like at home |
| `nativeMessaging` | The logins are in LordOS's Passwords, on the same computer. It is the only place the extension talks to |
| `publicSuffix` | To know whether two addresses are the same site, so a login isn't offered on another one |

**Edge can wait:** it isn't in Debian, and Edge installs from Chrome's store too. **AMO's data question** is open: the
documentation counts data "handled outside the add-on or the local browser" and doesn't mention a program on the same
computer. We declare `authenticationInfo` and `browsingActivity` rather than argue.

## Approvals

None of this is written. Each is a new exception for `AGENTS.md`.

| # | What | Why |
|---|---|---|
| A1 | **`lord-pwproxy`**: a new program, C, libc only, static, started by the browser. It copies messages to one socket | A browser can only talk to a program it starts itself |
| A2 | **A socket in `lord-server`** and its closed list ([above](#what-it-may-ask)), with the checks of the caller | `lord-server` is the only one that may talk to `lord-vault` and draw the prompts |
| A3 | **New verbs in `lord-vault`**, on the private channel only: match an address, one login for it, check, save, "never here", approved browsers, the record. The matching in C | The address is checked where the logins are. The existing `list` and `reveal` give too much |
| A4 | **Box cryptography in `lord-vault`**: HSalsa20 and XSalsa20-Poly1305, written by us, NaCl's test vectors | The published protocol needs it; the passwords stay sealed past `lord-server` |
| A5 | **Two prompts of LordOS's**: allow a browser, and allow a site's logins. To decide: ask the first time for each site until it locks (recommended), always, or never | They are what protects the vault from another program of the same person |
| A6 | **Manifests in the package**, in the system folders of Chromium, Chrome (Brave reads Chrome's), Edge and Mozilla, naming `lord-pwproxy`. While a browser is off in Passwords it answers `off` | Without the file the browser doesn't find the program. In the package there is no root action for it |
| A7 | **Answering under KeePassXC's host name** (`org.keepassxc.keepassxc_browser`), after the maintainer writes to that project | Route (a). It is another project's name |
| A8 | **A root action** `browser-ext firefox-esr\|google-chrome on\|off`: puts or removes one fixed thing for each (our folder in Mozilla's system folder; Chrome's external-extension file). No path, address or text from the caller | Those two folders are root's. They serve every account of the computer: for a person who hasn't turned the browser on, `lord-pwproxy` answers `off` |
| A9 | **`lord-server` writes one fixed file** in the person's own folder of Chromium or Edge (`External Extensions/<id>.json`), and removes it | It is another program's folder. No root |
| A10 | **Our extension in the package**, in the list of `tools/code-manifest.mjs`, and Debian's `publicsuffix` as a dependency | To install it without a store, checked like the rest of our code |
| A11 | **The extension's key**, kept with the release keys | Its id depends on it; whoever has it can publish as us |
| A12 | **Accounts and publishing** in each store, by the maintainer | Cost, identity and terms are his |
| A13 | Later: the `privacy` permission, and `xdg-native-messaging-proxy` for Flatpak | Each when its time comes |

## Stages

| Stage | What | Gate to the next |
|---|---|---|
| 0 | This design, our extension against the stand-in | The maintainer chooses the routes and the approvals |
| 1 | A1–A6: program, socket, verbs, prompts, page in Passwords. Nothing installed in any browser | Fuzzing of every message; a hostile client test (another program, a traced one, a made-up browser); Claude Security with no open finding; Hands can't answer a prompt |
| 2 | Route (a): A7, the person gets the extension from their store | The project's answer, or the maintainer's decision without it; fill, save, 2FA and lock on a VM with Chromium, Chrome and Firefox; KeePassXC installed at the same time keeps working |
| 3 | Route (b) in Debian's Chromium and Firefox ESR: A8–A11 | The browser suite with the real path in place of the stand-in; installing, removing and staying removed, on a VM; texts in every language of LordOS |
| 4 | Stores (A12), then Chrome, Edge, Brave and Mozilla's Firefox | Approved by each store; the same suite with the store's copy |
| 5 | Flatpak, the browser's own manager, passkeys | Each with its own design |

## The code that exists

`assets/browser/passwords/`: Manifest V3, one manifest for both browsers, no library, no build step, about 1,400 lines of JavaScript.

| File | What |
|---|---|
| `match.js` | The rules of [Matching](#matching) and the verdict on what a page declares; pure |
| `detect.js` | Which fields are a sign-in, a new account, a change or a code; what is visible |
| `guard.js` | The layer our menu is in, and whether a click on it is the person's |
| `ui.js`, `content.js` | The key, the menu and the card; filling and noticing a sign-in |
| `desk.js` | The sheets: what was shown, and the only way to act on it; pure |
| `background.js`, `host.js` | Who may ask for what; the closed list and its answers |
| `popup.*` | The toolbar's popup, where every question is answered |
| `_locales/` | en, es, pt |

It asks for `nativeMessaging` and `publicSuffix`, and runs on http and https pages. It stores nothing. The pages of the
extension have a policy that allows no connection at all, and a test fails if any file contains a way to make one, to run
text as code or to write HTML.

### Tests

```sh
cd server
node tests/pwext_match_test.mjs        # the rules, with hostile addresses
node tests/pwext_detect_test.mjs       # detection over the fixture pages; permissions, forbidden calls, texts
node tests/pwext_background_test.mjs   # who gets what: frames, forged senders, look-alikes, saving, locked, nonsense answers
node tests/pwext_approval_test.mjs     # an approval covers only what was on the screen, over random events (PWEXT_RUNS, PWEXT_SEED)
# on a test VM with chromium, firefox-esr, openssl, Xvfb, a window manager and xdotool (never a person's computer):
node --experimental-websocket tests/pwext/browser.mjs chromium /tmp/pictures es
DISPLAY=:7 node --experimental-websocket tests/pwext/browser.mjs firefox /tmp/pictures es dark
```

The first four run in `make -C server test`. `tests/pwext/standin.mjs` is the stand-in for LordOS: invented logins, no part of it
in any package.

**Results, 2026-12-23** (Debian 13.7 VM, 4 vCPUs, Chromium 156.0.8078.159 headless, Firefox ESR 153.9.0 under Xvfb): matching
110 checks, detection 485, background 123, and the approval rule over 10,000 random sequences of 40 events with each of three seeds;
in the browsers, 63 in Chromium and 52 in Firefox, all passing, in light and dark.
The browser runs found what the node tests couldn't: the key and the menu raising each other forever, a form whose field
is named `elements` hiding where it sends, the offer to save lost when the next page loaded before LordOS answered, and
our own menu counting as a cover over the second password field. A first review found four ways around the checks (a harmless
address in front of a bad one, an image as the button, renamed parents, covers whose events are hidden), and looking for more
of the family gave three others (a form changed after the menu opened, a field clipped away, a field under a neighbour).
A second one found
the question itself weak (one bad address shown out of several, a "yes" that covered what couldn't be read, keys steered into
it, "remember" not said), which led to [one verdict and one place to answer](#one-verdict-one-place-to-answer), and we found that
a frame deep enough lost the outermost, hostile, page around it. A third found three ways an answer could cover more than its question, which
led to [the sheets](#an-approval-covers-what-was-on-the-screen); reviewing the rest with that rule we found that in a page with
two forms the popup filled the likeliest one, not the one the person was in, and that long names were cut. Each has a check that fails on the code before it.

**Known gaps.** In Firefox the menu inside another site's frame wasn't seen in the test (the driver's clicks didn't reach the frame); that
nothing is filled there is checked in the background's test. In the test's Xvfb the keyboard didn't reach Firefox's popup, so choosing there without the pointer is
untried; arrows, Tab and Enter are its keys, and in Chromium they work. Sign-in forms in closed shadow roots aren't seen. Six-box codes are written whole in the first box, and pages
that don't spread it need typing. Nothing was tried on real sites, only on fixtures. Chrome, Edge, Brave and Mozilla's own
Firefox weren't tried: only Debian's builds.
