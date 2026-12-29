# Passwords in the browser

Design, 2026-12-23. Approved by the maintainer and **built, not released:** the connector (2026-12-28: the small program, its socket,
`lord-vault`'s verbs, LordOS's questions and the page in Passwords; A1, A2, A3, A5) and, on 2026-12-29, **installing our extension
from Passwords** in Chromium, Google Chrome and Firefox ESR (A6, A8 to A11, A13) and choosing the category of a new account.
**No browser has the extension until somebody presses Install.** Three rules: each browser is linked once by the person; the first time
on each site LordOS asks, and again after the vault locks; the browser gets the login of that site and never the vault. Two more
requests came with them: **copy** that login's password (LordOS's own secret clipboard; the browser never has it) and **lock**. The
rest of [Approvals](#approvals) is still to be asked. Our own extension is the route chosen (b); route (a) stays as studied.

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
| **Pairing a browser** | None by the person for well-known browsers; others are added to a list, on Linux a root file [doc 1, 3] | A six-digit code shown by the system, typed in the extension [doc 5]. Asked again each time the browser restarts [people] | A switch in the desktop app; optionally a check each time the link is made [doc 7] | A six-digit code LordOS shows and the person types in the extension, once for each browser profile | The stores: A12 |
| **Who is calling** | The browser's code signature (macOS, Windows). On Linux, that it seems installed by the package manager and belongs to root [doc 1, 2]. The extension's id and the native messaging file [doc 2] | [?] | [?] | The program's file, the browser's root-owned file from a closed list, the extension's id, no tracer, no sandbox; then the browser's own key from the pairing | Nothing |
| **What reaches the extension** | The accounts and encryption keys: the extension opens the vault itself [doc 1] | One login at a time [?] | The vault is in the extension; the app only unlocks it [doc 7] | One login of that site. No list, no key, no vault | Nothing |
| **Asking** | For the session. An optional "ask before filling" since August 2025, after the clickjacking study [doc 4] | Before anything is given to an app: "exposes no credential information to an app until a user consents" [doc 6] | For the session; optional master password again for an item [doc 8] | LordOS's own prompt, the first time for each login on each site until the vault locks; saving always | Fingerprint or key again for each use, as an option of an item |
| **Locking** | App and extension lock together [doc 1, 2] | With the browser's end [people] | Together, if set [doc 7] | One lock, LordOS's. Everything the browser was allowed is forgotten with it | Nothing |
| **Unlocking** | Password, fingerprint, system sign-in; security keys as the account's second factor | Mac's password or Touch ID | Master password, PIN, biometrics (polkit on Linux) [doc 7] | Passwords' own window: password, key file, **security key (YubiKey)**, recovery key. The extension has no field for any of them | Fingerprint for the vault: another design |
| **Sub-domains and look-alikes** | The whole site by default ("including subdomains", related sites too); "exact host" for each address [doc 9] | A site and the apps it names; nothing about look-alikes [doc 6] | "Base domain" by default; host, exact, regular expression, never [doc 10] | The exact host by itself. Another host of the same registrable domain is named and picked by the person. Look-alikes, other ports, `github.io` neighbours: nothing | "Exact only" and "never" for each address of an item |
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
5 [iCloud for Windows](https://support.apple.com/guide/icloud-windows/icw76039ec0f/icloud) (we found no page of Apple's that
explains the code on a Mac) · 6 [Platform
Security](https://support.apple.com/guide/security/password-autofill-security-sec7aefe77c3/web) (it doesn't describe the
extension) · 7 [Bitwarden biometrics](https://bitwarden.com/help/biometrics/) · 8 [Bitwarden
passkeys](https://bitwarden.com/help/storing-passkeys/) · 9 [autofill behavior](https://support.1password.com/autofill-behavior/)
· 10 [URI match](https://bitwarden.com/help/uri-match-detection/) · 11 [save and
fill](https://support.1password.com/save-fill-passwords/) · 12 [1Password
passkeys](https://support.1password.com/save-use-passkeys/). Not read: 1Password's security white paper (its page didn't come up
as text) and Bitwarden's protocol document (not found).

**What we take.** The six digits (Apple). A closed list of browsers whose file is root's (1Password on Linux). One lock for both.
Consent outside the program that asks (Apple). A plain way out to the security key (all).

**What is better here.** The extension never has the vault's key or the list, so stealing its storage gives one site at a time,
with LordOS asking (without asking, only a login already allowed since the vault was opened). The question is drawn by the
desktop, over every window: a page can't cover it and an AI agent can't answer it. **What we can't match.** Linux has no code
signatures for programs, so "it is really Chromium" means "that is root's file". The vault isn't in the browser: without LordOS
there is no login. And 1Password says of itself what is true here too: it is "unable to detect if a browser is being controlled by
malware" [doc 1].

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

**Chosen by the maintainer, 2026-12-28: (b), our own, "the same idea as the big ones, but our own".** What follows was the
proposal before that, kept for the day (a) is wanted.

**Recommendation: both, on one program and one socket, (a) first.**

1. **(a) first.** It needs no account, no review and no signature, works in Chrome, Chromium, Edge, Brave and Firefox, and
   people coming from KeePass already have it. It proves the whole path (program, socket, approval, matching, prompt) with
   an extension we don't have to defend.
2. **(b) after**, as the one Passwords offers by default once it is ready: it hands over less, speaks LordOS's languages
   and installs in Debian's own browsers without any store.

Our extension can speak the same protocol. It would use the same envelope (key exchange, association, sealed messages)
under **its own host name**, `org.lordos.passwords`, with two more actions of ours (a list without passwords, and one login
by its id), because the published `get-logins` can't be asked for less. So there is one program, one socket and one place
that decides, and two manifests that name them. As built, `host.js` sends plain JSON (version 2 of [our list](#what-it-may-ask)). For
route (a) it would need the box cryptography in JavaScript (browsers have X25519 but not XSalsa20): written by us
from the public specification, about 150 lines with its test vectors.

### What route (a) needs, checked

Sources: the published
[`keepassxc-protocol.md`](https://github.com/keepassxreboot/keepassxc-browser/blob/develop/keepassxc-protocol.md), the project's
[troubleshooting guide](https://github.com/keepassxreboot/keepassxc-browser/wiki/Troubleshooting-guide) and [user
guide](https://keepassxc.org/docs/KeePassXC_UserGuide).

- **Host name:** `org.keepassxc.keepassxc_browser`, in `org.keepassxc.keepassxc_browser.json`. It must allow
  `chrome-extension://oboonakemofpalcgghocfoadofidjkkk/` (Chrome Web Store),
  `chrome-extension://pdffhmdngciaglkoonimfcmckehcpafo/` (Edge) and `keepassxc-browser@keepassxc.org` (Firefox) [doc].
- **Clash with an installed KeePassXC: yes, on that name.** KeePassXC writes its file in the person's folders
  (`~/.config/chromium/NativeMessagingHosts`, `~/.mozilla/native-messaging-hosts`…) when its browser integration is turned
  on for a browser [doc]. A browser starts one program per name and looks in the person's folder first (Firefox: its
  [source](https://github.com/mozilla-firefox/firefox/blob/main/toolkit/components/extensions/NativeManifests.sys.mjs);
  Chromium: tried with two files of the same name [VM]). So LordOS puts its file only in the **system** folders: KeePassXC, if the
  person set it up, keeps winning, and nothing of theirs is ever overwritten. Passwords must see that file and say "KeePassXC is
  answering this browser", with no button that removes it. Our own extension has its own name and clashes with nobody.
- **Not by package:** Debian has `webext-keepassxc-browser`, but it depends on `keepassxc-full`
  ([package](https://packages.debian.org/trixie/webext-keepassxc-browser)) [doc], so it would install KeePassXC. The person gets
  it from their browser's store.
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
                                                            │ $XDG_RUNTIME_DIR/lordos-passwords.sock
                                                       lord-server ── who is calling? the prompt, the limits
                                                            │ private channel (vc_request_wait, VW_SREQ)
                                                       lord-vault ── the keys, the matching, the logins
```

**The small program, `lord-pwproxy`** (working name). C, libc only. The browser starts it as the person. It copies messages
between its standard input and the socket, checks sizes and ends with the browser. It has no key, parses nothing it
doesn't need to and holds no login. Before it lets a question go it looks at who made the socket: a process of this account in the
control group `lord-sessiond` makes for the session's own programs (`/system.slice/lordos.service/lordos-session-<uid>/server`),
where only root can put one. Anybody else gets a connection and not one word, so a socket put in LordOS's place learns no
password. `/usr/lib/lordos/bin/lord-pwproxy`, root's, not writable by others.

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
   turns it on in Passwords; thirty fills, codes, copies, saves and new passwords a minute; five pairings, six unlocks, five locks and
   ten copies in ten minutes. **What a page can bring about has a count of its own:** whether a password that was sent is the one kept is
   compared ten times a minute for each login and address, so a page that sends its form over and over takes nothing from another site.
   And of messages of any kind, in a minute: 120 about one site in one browser, 300 of one browser, 900 in all.
5. **Everything is forgotten when the vault locks.**
6. **An AI agent can neither answer nor cause.** The prompts are out of its reach at every level, and a pairing, a pick, a fill or a
   save is refused while the last click or key was an agent's: it can press the extension's menu, and gets nothing. A browser takes a
   moment between a click and its question and doesn't say whose click it was, so the same goes for three seconds after an agent's
   input, whatever the person pressed in between. Only this computer's own mouse and keyboard say yes, never a remote desktop's.
   **The person sees it:** when they clicked or typed in the last five seconds and nothing came of it for this, a card of LordOS's
   says that an agent used the computer and to press Stop in its bar if it goes on. It comes back at each try, and the agent
   can't close it. An agent that never stops can keep the browser refused, but not unseen: its bar and that card are there.

**What a hostile program of the same person can't do through this:** get a login of a site the person hasn't allowed since the vault
was opened; list what there is; learn that a site is there; guess passwords (`check` says nothing before a yes); pair itself.

**What it can do, and we say so.** All of it needs a program of the person's own account, already running:

- **Read the browser's folder, take the extension's key from it,** start the browser with an extension of its own and ask as if it were
  that browser. For a site already allowed since the vault was opened it gets that login, with no question. For any other,
  a prompt appears that the person didn't ask for. This is the real limit of the design.
- **Take what the browser has:** its cookies, the pages, what is typed in it, what was filled. True today without this.
- **Take LordOS's socket out of its place,** so nothing is filled until the next session, or keep it busy. It can't read what the
  extension sends: `lord-pwproxy` refuses a socket that isn't the session's (tried on the VM: a stand-in got one connection and no
  message while the browser wanted to save).
- **Put back an old copy of the file with the linked browsers.** It is sealed with a key of the vault's, so it can't be read or
  written, but a browser removed since that copy would be linked again.
- **Show a window that looks like ours** and ask for the six digits or the master password. The card says where to type the digits.
- **Watch the keys of an X11 program:** a browser running under Xwayland can be read by other X11 programs. Chromium and Firefox
  use Wayland here by default.

**"Ask on every fill",** a switch for each browser in Passwords, off by default. Each yes is then good for one fill.

| | |
|---|---|
| It stops | The silent use of a yes already given: a program with the extension's key can no longer take the login of a site allowed earlier today without a question on the screen |
| It doesn't stop | A question that comes up when the person was expecting one, and gets a yes. Reading the browser: what is filled, typed, or on the page. A window made to look like ours |

### What it may ask

The closed list, version 2. One message, one answer; an unknown word, a missing part or one too many is an error. Every message may
carry `vault` (always `main`: the browser has nothing to choose), and all but `hello`, `unlock`, `pair`, `code` and `open` need the
browser's `key`, which `hello` and `unlock` carry when there is one.

| Ask | Carries | Gets back |
|---|---|---|
| `hello` | | `ready`, `locked`, `none` (no vault), `off` (turned off in Passwords, or LordOS's extension isn't installed for that browser), or `pair` (this browser isn't allowed yet) |
| `unlock` | the address, to say it in the card | `ready` when the person has opened it in Passwords' window, or `cancelled` |
| `pair` | | a number for this pairing. LordOS shows the six digits |
| `code` | that number, six digits | the browser's `key`, once |
| `site` | the page's address | `ask` or `allowed`, and whether it is a "never here" |
| `logins` | the address | the logins already allowed there: id, title, user name, host, `exact` or `site`, whether it has a code. Never a password. Before a yes: `ask` |
| `pick` | the address, `login` or `code` | LordOS's prompt; then the one login the person picked, as in `logins`. It is allowed there until the vault locks |
| `fill` | id, address, `login` or `code`, what was shown of it | that user name and password, or that code. Refused if the login isn't what was shown any more |
| `check` | address, user, password | for a site already allowed: `new`, `same` or `changed`. Before: `ask` |
| `save` | address, user, password | LordOS's prompt decides: new, change that one, keep apart, never here |
| `never` | address, yes or no | done: not offered to save there, or offered again |
| `copy` | id, address, what was shown of it | nothing. LordOS puts that password in the session's secret clipboard, out of its history, and takes it out after a while. Only for a login already allowed there |
| `lock` | | nothing: the vault is locked, or was. It never says which |
| `generate` | | a new password |
| `open` | | opens Passwords |

There is no way to list the vault, read notes, cards, documents, keys or attachments, delete, or export, and `lord-vault` takes these
questions only from `lord-server`'s own code: not from JavaScript, not from an app.

**The category of a new account** (approved 2026-12-29) is chosen in LordOS's own question and nowhere else: "Internet", or another
one the person has. No new word in the list, and the browser isn't told that there are categories: one it names is an unknown part,
so an error. Inside LordOS, `lord-vault`'s answer to `lord-server` about that question (`web-look`) carries the person's own categories (at
most 200, names on one line) and the category of each login already there, and `web-save` carries the identity of the one chosen,
looked up again in `lord-vault`: if it isn't one of them any more, the account goes to "Internet". Changing a password never moves
the entry.

**https only.** The extension is on `https` pages only, **with no exception for this computer's own addresses, a router or a printer**
(decided by the maintainer 2026-12-29): on any other page it isn't there, sees nothing and puts no key in the fields. If somebody
opens its button there, it says that LordOS only fills https pages, or that this is a page of the browser; which of the two, it
can't know without a permission over the page. **`lord-server` and `lord-vault` are the same:** an address that isn't https is no
address for them, whoever asks and whatever they ask for, `localhost`, `127.0.0.1` and `[::1]` included.

**A yes for one time.** "Use Once" for another address of the site, and every yes with "Ask on every fill", are good for one fill
or one copy. Used up, they say nothing any more, not even if a password is the same. Changing a password from there doesn't make
them last. A yes until the vault locks ends sooner if that address is taken off the entry in Passwords, or with **Remove** in its
page.

**The vault's own timer.** What a browser asks by itself doesn't keep the vault open: only a person's answer in LordOS's question
counts as using it. A fill or a copy of what was already allowed doesn't.

An entry may have several addresses and fields of its own, as KeePass files have. How they are stored is
`docs/PASSWORDS-KDBX.md`'s matter, not this one's: here an entry is a user name, a password, perhaps a 2FA code, and a
list of addresses, and "Always Here" adds one to it.

## One browser, one vault

Decided by the maintainer on 2026-12-29, with its pictures and its text for `AGENTS.md` (V2). With one vault nothing here is seen. With more
(`PASSWORDS-VAULTS.md`), a browser uses **one** of them, chosen while linking it, and never changed: for another one it is unlinked and
linked again, with six new digits. Each profile of a browser is a browser of its own: "Chrome", "Chrome 2".

- **Which one** is LordOS's own question, before the digits, with the vaults' names and colours, whether each is open, and that it is for
  good. A locked one can be chosen: it is opened in Passwords first. The question and the digits are the person's: an AI agent sees neither.
- **Only that vault is asked.** Its `lord-vault`, by its own channel, never two, and never another one because that one is locked. Its
  yeses, its lock, "Ask on every fill" and its auto-lock are its own.
- **Locked,** LordOS's card says which vault that browser uses and for which site it is wanted, and the person opens it in Passwords, whose
  window goes to that vault, with its name. `lord-server` says which one, by its number; the browser has no word for it. Something half
  written there isn't taken away: the window goes when that is saved or closed, if the browser still waits. **And what the person is typing to
  open a vault never goes to another:** if they were already in Passwords when the browser asked, or a password, a PIN or a recovery key is
  half typed, or the key is waiting to be touched, the window stays at its vault for good, even once the field is empty again, and a line at the
  top says which vault the browser asks for. Its button goes there. Only a form that nobody is using, in a window that wasn't in front, changes
  by itself: left as it was, the PIN for the vault that LordOS's card names would be typed in it. A vault that isn't in the list
  any more: Passwords says so, and offers no other. An opening asked for like this doesn't count as the vault used last. LordOS
  never opens one by itself. When that one is open the browser goes on; another one opening doesn't count.
- **The browser isn't told about vaults:** not how many, not their names, not which one it uses. All it hears is the name LordOS gave it.
- **"Browsers and sites"** has every browser with the vault it uses, whichever vault is in the window. Any can be unlinked or given another
  name, also with its vault locked. Its switches and its sites are seen in its own vault.

**Two lists, and it takes both.**

| | Where | What it says |
|---|---|---|
| The small file | `links`, in `~/.local/share/lordos/vaults`, a folder of `lord-server`'s alone. Not encrypted | For each browser: a hash of its key, its name, which program it is, its vault's mark and the date. No key, no address, no login. Also, which file the first vault is: that same identity is already in the list of vaults |
| The vault's own | A sealed file beside the vault, as before | The browser's hash and what it may do |

A browser is answered if the small file says that vault **and** that vault's own list has the whole hash. The small file alone gives
nothing: somebody who writes a line in it gets nothing from a vault that doesn't know that key.

**Why that folder:** the file says which vault a browser gets its logins from, so none of the vaults may have a say in it. `lord-vault`'s
sandbox doesn't have the folder: it can't read, change, replace or add anything there (`build/vault-reach-test`, with `lord-vault`'s own
code and confinement; the kernel's sandbox doesn't hold back a change of permissions, which at most leaves the file unread). No app, no file manager and no AI agent of
LordOS reads or writes it either (`fsops_protected`, `build/fsops-test`). It is 0700, isn't followed when it is a link, and the file is read
as if a stranger had written it: whole, in its exact shape, this user's own and not writable by others, or not at all.

- **When a vault opens,** before anything else is asked of it, `lord-server` gives it the numbers of the browsers that still use it, and it
  takes the others out of its list. That is how an unlink made while it was locked gets there.
- **Unlinking counts at once,** and a login being given at that moment is cut. The row goes from the page when `lord-server` has written it, and not
  before: if it can't, the page says that the browser is still linked.
- **Which program each one is** (Chromium, Google Chrome or Firefox ESR, as `lord-server` saw it) is kept apart from its name, which the
  person can change. It is what Passwords goes by when it takes the extension away from a browser: every link of that program ends,
  whatever it is called, and no other. One linked by an earlier build has no program written, and is still read; it is filled in when that
  browser asks. While one is unknown, or if the list can't be read, the page says that a browser may be linked still.
- **If the small file can't be read, nobody is linked,** no vault is told to take anything out, and the page says so with a button to try
  again. It never says "no browsers". Linking one then makes that file anew, with only that one in it.

**When a link ends by itself,** the page says so once, with the reason, and what to do:

| What happens | The link |
|---|---|
| A new password set in Passwords, a security key added or taken out | Stays: the vault's list is sealed again. If that fails or is cut, it ends, and the new password is never held up by it |
| The vault is moved from Passwords, gets another name, or its disk isn't there for a while | Stays |
| The vault's own list hasn't that browser: a password set in another program, a copy of the vault from another computer, a file taken away | Ends, once that vault was opened and its list was read whole. A list that can't be read, an opening that was cancelled or that failed end nothing |
| Another file takes the first vault's place, or the first vault is **converted** to `.kdbx` | Ends. Passwords says it before converting and after |
| The vault is taken off the list | Ends. Added again, it is another vault for this |

**A hostile vault** (a file made to do harm, whose `lord-vault` it took over) that the person chose for a browser can learn the addresses where that
browser asks and what is typed there to be saved, show made-up accounts, give a wrong password, and say that something is already kept.
Its answers, but for a login, are taken only by the question they were asked, once, from the process it was asked of, up to 256 KB,
read whole and written again: a hundred logins at most, each member within its bounds. It can't: say that something was allowed when the person
didn't, get anything of another vault or of a browser that uses another one, unlink those, or go on once it is locked.

**A login goes from `lord-vault` straight to the browser:** the connection is lent to it for that one answer, so that `lord-server` never has
the password. So what it writes there isn't looked at by LordOS. The browser's side (`lord-pwproxy`) takes one message of 64 KB at most,
whole or not at all, and the extension accepts a user name and a password, a code, or one of its closed list of errors. LordOS cuts that
connection when the vault says it has answered, when it locks, when it leaves the list, or after 25 seconds.

**Limits, known:**

- **An old small file put back** after an unlink links that browser again, unless its vault was opened in between: opened, the vault took it
  out of its own list. Restoring both files from a backup of before does the same. Whoever can do it can already write in the person's own
  folder, outside LordOS's programs.
- A link never travels: not to another computer, nor to the same vault added again.
- A hash of a browser's key and the name given to it are readable by programs of the same person. They don't open anything.
- **For later, needing the maintainer's yes:** keeping the links when the first vault is converted. It isn't done because an older version's
  record can't always tell a conversion from another vault put in its place, and the rule is that a link changes only by linking again.

## Matching

The rules are in `match.js`, with tests, and LordOS runs its own copy again before letting go of anything. The page's
address is always the browser's word (`sender.origin`), never text from the page.

| The login was saved for | The page is | |
|---|---|---|
| `https://www.example.com` | `https://www.example.com` | **exact**: offered |
| `http://example.com` | `https://example.com` | **exact**: the site moved to https |
| `https://accounts.example.com` | `https://www.example.com` | **site**: listed apart, "Saved for accounts.example.com". Asked in the toolbar's popup: "Always Here" or "Use Once" |
| `https://example.com` | `http://example.com` | nothing |
| `https://example.com` | `https://example.com:8443` | nothing: another port is another server |
| `https://ana.github.io` | `https://eve.github.io` | nothing: `github.io` is a public suffix |
| `https://example.com` | `https://examp1e.com`, `https://example.com.evil.test`, `https://xn--…` | nothing |
| `http://192.168.1.1` | `http://192.168.1.10` | nothing: an address is only itself |

- **Public suffixes.** "The same site" means the same registrable domain, both on https and the default port. The browser
  knows the list since Chrome 153 and Firefox 153:
  [`publicSuffix`](https://developer.chrome.com/docs/extensions/reference/api/publicSuffix), a permission without a warning
  ([list](https://developer.chrome.com/docs/extensions/reference/permissions-list)) [doc]. That is why the extension asks for
  version 153. LordOS's side uses Debian's `publicsuffix` package, a dependency of LordOS's, not the browser's word. **Without its file** LordOS can't tell `accounts.example.com` from a stranger's `eve.github.io`, so it doesn't guess: a login is
  offered at its exact host only, and the page in Passwords says so. One kept for another address isn't shown: the person opens
  Passwords and copies it, or adds that address to it.
- **Look-alikes** need no list of their own: a site that isn't the saved one gets nothing, and the menu shows its real name
  (`xn--…` as such). An empty menu where there should be a login is the warning.
- **http.** The extension isn't there ([above](#what-it-may-ask)).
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

The popup asks the page what is in it now. On a computer with a lot to do that answer takes longer: it is waited for, two seconds at most, and only
then does it say that the form changed. (It gave it 0.18 s until 2026-12-29: with the processor full, sometimes nothing was filled and the popup
said so for no reason. A field was never emptied.)

**Why Chromium may fill and Firefox may not.** Any site can lay something over an extension's menu, or make it transparent, and get a
click meant for something else ("DOM-based extension clickjacking",
[Marek Tóth](https://marektoth.com/blog/dom-based-extension-clickjacking/), 2025, against eleven password managers). Our menu is
in a closed shadow root in the browser's top layer, and a click counts only if the browser says a person made it, the menu has
been still and in sight for 450 ms, nothing around it is transparent or filtered, nothing else is in the top layer (components are
looked into, closed ones too), no page transition is running and the button isn't covered at its centre or corners (`guard.js`).
That isn't enough by itself: a page's script can run after our checks and before the screen is drawn. Chromium tells us what was
really shown (`IntersectionObserver` with `trackVisibility`), and without its yes a click doesn't count. Firefox has no such
thing, so there nothing is filled from the page.

**The popup can't be covered, but it can be opened at a bad moment,** with the person clicking fast or hitting keys in a page that
asked for it. So nothing in it has the focus, no button answers until half a second after each drawing, any key or click before
that starts the half second again, and held keys don't count. Names and addresses are never cut short. Each question ends with the
popup closed or another question, never with something done that the next question would have asked.

LordOS's own question takes this popup's place whenever it is asked, so there is never one after the other. The popup is left for
a login already allowed on that site, where LordOS doesn't ask again.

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

`lord-server` and `lord-vault` keep the same rule: LordOS's questions are drawn from such a sheet, the answer carries its number
and the entry's mark, and an answer in its first half second doesn't count.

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

**The keyboard:** Alt+Down in the field opens the menu; Alt+Shift+L opens the toolbar's popup (it can be changed in the
browser). **Several accounts** are rows of the same menu.

**LordOS's own questions** are drawn by the session, over everything, with a band that says "Shown by LordOS, not Chromium". They are
black in every capture and out of an agent's reach. Escape is a no; no key is a yes.

| Question | When | Answers |
|---|---|---|
| The six digits | A browser wants to be linked | Cancel. The digits are typed in the browser |
| Let *browser* fill your account at *site*? | The first time there since the vault was opened | One account is chosen; **Fill** or **Don't Allow** |
| This account is for another address of the same site | It was chosen from the list below the others, "For another address of the same site". Never chosen beforehand | **Always Here**, **Use Once**, Back |
| This isn't your account's site | The address was made to look like one of the person's | Only closing it |
| *Browser* got nothing | They clicked just after an AI agent did (rule 6 [above](#who-is-calling-what-lordos-can-know)) | Close. It goes by itself in 12 seconds |
| Save this account? · Update the password? | "Save…" in the browser. If it is already kept, it says so to the person, and offers to update it. A new one shows its category, "Internet", which can be changed there | **Save**, **Update**, Save as New, Not Now, Never on This Site |

The person picks **one** account for each yes; another one of theirs there is "Another account…" and another yes. These cards are
dark in a light desktop too, as every question of the system is today.

**Locked.** The menu says "Contraseñas está bloqueada" and **Desbloquear…**. Passwords' own window comes to the front, with a card
of LordOS's beside it that says which browser asks and for which site ("the site is what Chromium says"), and the browser comes
back afterwards. The vault opens there as always: password, key file, recovery key or **security key**, with its PIN if it has one
and a touch. The browser has no field for any of them, isn't told which was used, and gets only `ready`.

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

**Guardar…** takes the question to LordOS's window, where it is answered: the browser doesn't know whether it is new, changed or
already there, unless that login is allowed on that site. What the extension filled itself isn't offered. The value waits at most
a minute in the extension's memory (longer only while the popup is showing it), never on disk. If it was typed inside another
site's page, only the popup offers it. A browser that shuts the extension's background down in that minute loses the offer, not
the password the person typed.

**Only what the person sends counts.** A page can send its form by itself as often as it likes, and the browser says of that what it says
of a person's. So each key or click of theirs in that page is worth one question to LordOS, for a minute: a site that checks something
before sending, or sends it from a script, is asked about as always. In a frame inside another page, such as a puzzle to prove who one is,
the press isn't seen by the form's page: there it is the browser's own word (`navigator.userActivation`), once every five seconds. The browser
says it to every frame of the page, so the extension's background counts too: **a press is worth one question for the whole tab,** however
many frames it has, and there are ten a minute at most.

**A new password.** In a new account's or a change's field the menu starts with "Sugerir una contraseña segura", shows it and
writes it in both fields.

**2FA codes.** In a code's field, the six digits of the login allowed there (or LordOS asks which). The secret never leaves
`lord-vault`.

**Copy and lock.** The toolbar's popup has "Copy Password" for a login already allowed on that page, and **Lock**, always.

**Private windows.** Browsers keep extensions out of them until the person allows it. There, filling works and saving is never
offered.

### Sites that use a security key

A site that asks for a YubiKey (WebAuthn) talks to it through the browser. Our extension has nothing there: it doesn't replace
`navigator.credentials`, asks for no such permission, and its menu never appears over the browser's own window. The key's file
(`/dev/hidrawN`) is opened by the browser, so the person needs access to it: LordOS's package has
`packaging/udev/71-lordos-fido.rules`, which gives FIDO keys to the group `plugdev`, because our sessions have no seat for
systemd's `uaccess` to use. LordOS adds each person it creates to that group. Without either, the browser says that there is no
key. Results: [Tests of the connector](#tests-of-the-connector).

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
([its guide](https://keepasspasskey.github.io/docs/user-guide/)). How each is encoded has no published specification we found: it
has to be learnt from files KeePassXC makes, not from its source (GPL), and tried in both directions before we say "compatible".

**What it needs approved:** a private key in `lord-vault` that signs for web sites; two verbs (make, sign) and a third prompt; code of
ours in every page's own world; exporting them (KeePassXC's `.passkey` files are not encrypted). **Before it:** the way out to
the security key, always one press away, and a test that a site registered with a YubiKey keeps working.

## Installing from Passwords

Approved by the maintainer on 2026-12-29, with its pictures. Passwords → **Browsers and sites** has a row for each of the three
browsers that is installed, with **Install** or **Remove**, and says what happens next: it shows up the next time that browser is
opened; then its key in the toolbar links it. Nothing is installed by updating LordOS, and nothing without that click.

**Installing is one symbolic link** in the place where that browser looks, to a file of LordOS's package:

| Browser | The link | To (in `/usr/lib/lordos/assets/browser`) | Made by | For |
|---|---|---|---|---|
| **Chromium** (Debian) | `~/.config/chromium/External Extensions/<id>.json` | `passwords.json`, which names `passwords.crx` | `lord-server` | This person |
| **Google Chrome** (Google's package) | `/usr/share/google-chrome/extensions/<id>.json` | the same | root action | Every account of the computer |
| **Firefox ESR** (Debian) | `/usr/share/mozilla/extensions/{ec8030f7-c20a-464f-9b0e-13a3a9e97384}/passwords@lordos.org` | `passwords`, the folder | root action | Every account of the computer |

- **Why for every account:** on Linux Chrome and Firefox take a package that isn't from their store only from a system folder. The page
  says it before the click. Another account finds the extension in its browser, and it can do nothing until that person links it
  with six digits of their own.
- **The root action,** `browser-ext firefox-esr|google-chrome on|off` (`webpw/wpext_admin.c`), is for administrators, sent only by
  `lord-server`'s own code for the Passwords app and never while an AI agent has the mouse or the keyboard. No path, address or text
  from the caller.
- **Only our link is ever removed:** `off` takes away a symbolic link with that exact target. A file, a folder or somebody else's link
  there is left alone, and the page says where it is. No folder on the way is followed through a link; root's must be root's alone.
- **Nothing else of LordOS writes where a browser looks:** `lord.fs` refuses to write in the person's own folders from which Chromium, Chrome or
  Firefox take an extension, a program for one, or a library (`fsprotect.h`; `docs/FILES.md`). Which ones they are was seen with each
  browser's own system calls: Firefox ESR 153 looks in `~/.mozilla` also when its profiles are in `~/.config/mozilla`, and Chrome
  takes no extension from the person's folder. Its beta and unstable folders, and those of Brave, Edge and Vivaldi, which read the same
  kind of file, are there by their names, not tried. The browsers go on as always.
- **Updates come with LordOS:** the link is the same, its target changes. A system that never pressed Install gets nothing, and there
  is nothing to migrate.
- **Removing LordOS** removes the two system links (the package's `postrm`, never on an upgrade). A link left in somebody's own folder
  for Chromium names a file that is no longer there, and Chromium takes the extension out at its next start [VM].
- **`lord-server` answers `off`** to a browser that doesn't have LordOS's link in its place.

| If the person removes it… | Chromium, Google Chrome | Firefox ESR |
|---|---|---|
| in Passwords | It goes the next time the browser is opened. **Install** brings it back | The same |
| in the browser | **It stays removed:** that browser never takes it from LordOS again, also with a newer version [VM]. The page says so beforehand | The browser only lets it be turned off, and it stays off [VM] |

**The package for Chromium and Chrome** (`tools/passwords-extension.mjs`) is a CRX3 signed with the extension's own key. The same files give
the same bytes, so **the key signs once for each content** (`tools/release/sign-extension.sh`, `docs/SIGNING.md`): the signature is
in the repository, and every build puts the package together again and checks it with the public half. If the content was changed after,
there is no package, and a release's build stops. Firefox takes the folder, not signed.

**The browser's own offer to save** (A13). The extension's options page has "Don't let the browser offer it". Only then the browser
itself asks for its permission ("Change your privacy-related settings"), which is optional; `own.js` sets one setting,
`privacy.services.passwordSavingEnabled`, and gives both back with the other button or when the extension is removed. If a policy or
another extension decides that setting, it says so and has no button.

**Other browsers,** as studied, none approved:

| Browser | How it could be | Root | Store or signature first |
|---|---|---|---|
| **Microsoft Edge** | `~/.config/microsoft-edge/External Extensions/<id>.json` ([doc](https://learn.microsoft.com/en-us/microsoft-edge/extensions/developer-guide/alternate-distribution-options)) | No | Edge's or Chrome's store; a package of ours is documented for Linux |
| **Brave** | Passwords opens the Chrome Web Store page | No | Chrome Web Store |
| **Firefox** (Mozilla's deb or tarball) | Passwords opens the signed file or its page; or a policy, not proposed | No | Mozilla's signature, as "self-distributed" (no public page needed) |
| **Vivaldi, Opera** and others | Passwords opens the store page [unverified] | No | Chrome Web Store |
| **Any Flatpak browser** | Not at first ([below](#flatpak-browsers)) | | |

Native messaging needs nothing from the person: the files that name `lord-pwproxy` come in the package, in
`/etc/chromium/native-messaging-hosts`, `/etc/opt/chrome/native-messaging-hosts` (Brave reads this one too,
[source](https://github.com/brave/brave-core/blob/master/app/brave_main_delegate.cc), and `lord-server` refuses it) and
`/usr/lib/mozilla/native-messaging-hosts`.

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

**One id everywhere.** A Chromium extension's id comes from its key: `jdkpbifmlakdgfakopchnlcdolcaldka`. Its public half is the `key` of
`manifest.json`; the private one is with the release keys. `tests/passwords_ext_test.mjs` checks that the code, the native messaging file
and the package's `postrm` name that id. If we ever publish in the Chrome Web Store, the item has to be made with this key.

**Updates.** What LordOS installs as a file updates with LordOS. What comes from a store updates from the store.

### Firefox, corrected

`docs/VIDEO.md` says Debian's Firefox only installs signed extensions, from a test with a policy and a local file. That is
true *for that way*. Debian builds it with `--with-unsigned-addon-scopes=app,system` and `--allow-addon-sideload`
([debian/browser.mozconfig.in](https://sources.debian.org/src/firefox-esr/153.5.1esr-1~deb13u1/debian/browser.mozconfig.in/)) and ships
`extensions.unsignedScopes = 12` [doc]: an extension in the system folder `/usr/share/mozilla/extensions/` needs no
signature. It is how Debian's own `webext-*` packages work. We put ours there, unsigned, on Firefox ESR 153.9: it was active at
the first start, with no question [VM], and so it does through a link in that folder. So Firefox ESR needs neither Mozilla's signature nor a policy, and the video extension
could use the same folder. Mozilla's own builds can't: they have no sideloading since Firefox 74, only ESR does ([bug
1884677](https://bugzilla.mozilla.org/show_bug.cgi?id=1884677)) [doc].

### Flatpak browsers

Not at first. A sandboxed browser can't start a program outside. Firefox 157 can ask
`xdg-native-messaging-proxy`, behind a preference that is off
([bug 1955255](https://bugzilla.mozilla.org/show_bug.cgi?id=1955255)), and its Flatpak has no permission to reach it
([bug 2078349](https://bugzilla.mozilla.org/show_bug.cgi?id=2078349)) [doc]. KeePassXC says the same: "Flatpak and Snap based
browsers are generally not supported". For Chromium-based Flatpaks we found no support at all [unverified]. We won't open
the sandbox (`flatpak-spawn --host`) to get it. When Firefox turns it on, LordOS could serve that D-Bus name itself with
the same checks: another approval, then.

## Other password managers

- **The browser's own.** Two offers to save and two menus in one field. We don't turn it off behind the person's back: the extension's
  options page has a button ([above](#installing-from-passwords)). A policy could do it too (`PasswordManagerEnabled`), but the person
  couldn't undo it, so no.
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
| Content scripts on `https://*/*` | A login can be on any site. The script finds sign-in fields and draws the menu when the person uses one |
| `nativeMessaging` | The logins are in LordOS's Passwords, on the same computer. It is the only place the extension talks to |
| `publicSuffix` | To know whether two addresses are the same site, so a login isn't offered on another one |
| `privacy`, optional | So that the browser's own manager stops offering to save the same login, if the person asks for it. One setting |

**Edge can wait:** it isn't in Debian, and Edge installs from Chrome's store too. **AMO's data question** is open: the
documentation counts data "handled outside the add-on or the local browser" and doesn't mention a program on the same
computer. We declare `authenticationInfo` and `browsingActivity` rather than argue.

## Approvals

**A1, A2, A3 and A5 (2026-12-28) and A6, A8, A9, A10, A11 and A13 (2026-12-29) are approved and written; A4, A7, A12 and A14 are neither.** Each is an exception for `AGENTS.md`.

| # | What | Why |
|---|---|---|
| A1 ✓ | **`lord-pwproxy`**: a new program, C, libc only, static, started by the browser. It copies messages to one socket | A browser can only talk to a program it starts itself |
| A2 ✓ | **A socket in `lord-server`** and its closed list ([above](#what-it-may-ask)), with the checks of the caller | `lord-server` is the only one that may talk to `lord-vault` and draw the prompts |
| A3 ✓ | **New verbs in `lord-vault`**, on the private channel only: match an address, one login for it, check, save, "never here", approved browsers, the record. The matching in C | The address is checked where the logins are. The existing `list` and `reveal` give too much |
| A4 | **Box cryptography in `lord-vault`**: HSalsa20 and XSalsa20-Poly1305, written by us, NaCl's test vectors | The published protocol needs it. Our own route doesn't: not needed, not built |
| A5 ✓ | **Two prompts of LordOS's**: allow a browser, and allow a site's logins. The first time for each site until it locks; always, if the person turns that on | They are what protects the vault from another program of the same person |
| A6 ✓ | **Native messaging files in the package**, in the system folders of Chromium, Chrome (Brave reads Chrome's) and Mozilla, naming `lord-pwproxy`. While a browser is off in Passwords it answers `off`. Edge's isn't: Edge wasn't approved | Without the file the browser doesn't find the program. In the package there is no root action for it |
| A7 | **Answering under KeePassXC's host name** (`org.keepassxc.keepassxc_browser`), after the maintainer writes to that project | Route (a). It is another project's name |
| A8 ✓ | **A root action** `browser-ext firefox-esr\|google-chrome on\|off`: puts or removes one fixed link for each, to a file of LordOS's package. No path, address or text from the caller | Those two folders are root's. They serve every account of the computer, each of which links its own browser |
| A9 ✓ | **`lord-server` puts one fixed link** in the person's own folder of Chromium (`External Extensions/<id>.json`), and removes it | It is another program's folder. No root |
| A10 ✓ | **Our extension in the package**, in the list of `tools/code-manifest.mjs`, and Debian's `publicsuffix` as a dependency | To install it without a store, checked like the rest of our code |
| A11 ✓ | **The extension's key**, kept with the release keys | Its id depends on it; whoever has it can publish as us |
| A12 | **Accounts and publishing** in each store, by the maintainer | Cost, identity and terms are his |
| A13 ✓ | **The `privacy` permission in the extension** (Chromium and Firefox). *Reason:* after a fill or a sign-in, Chromium and Chrome offer to save that login in their own manager too: a second copy of the password outside the vault, which in a Chrome signed in to a Google account goes to that account [unverified here]. In Chrome their offer opens on top of ours and hides it [VM]. *Scope:* optional, asked by the browser itself only when the person presses a button "Turn off the browser's own"; one setting, `privacy.services.passwordSavingEnabled`, set to false, and given back when they press it again or remove the extension. No other setting of that permission is touched and a test would say so. *What it costs:* the browser words it "Change your privacy-related settings", and it could reach other settings of that family | So that one login isn't kept in two places. Without it, it can only be turned off by hand |
| A14 | `xdg-native-messaging-proxy` for Flatpak browsers | When Firefox turns it on |
| ✓ | **`copy` and `lock`** in the closed list | Approved 2026-12-28, after the mock-ups |
| ✓ | **The category of a new account**, chosen in LordOS's question | Approved 2026-12-29, with its pictures |

## Stages

| Stage | What | Gate to the next |
|---|---|---|
| 0 | This design, our extension against the stand-in | The maintainer chooses the routes and the approvals |
| 1, done | A1, A2, A3, A5: program, socket, verbs, prompts, page in Passwords. Nothing installed in any browser | Fuzzing of every message; a hostile client test (another program, a traced one, a made-up browser); Claude Security with no open finding; Hands can't answer a prompt |
| 2 | Route (a): A6, A7, the person gets the extension from their store | The project's answer, or the maintainer's decision without it; fill, save, 2FA and lock on a VM with Chromium, Chrome and Firefox; KeePassXC installed at the same time keeps working |
| 3, **here** | Route (b) in Debian's Chromium and Firefox ESR and in Google Chrome, without a store: A6, A8–A11, A13 | The browser suite with the real path in place of the stand-in; installing, removing and staying removed, on a VM; texts in every language of LordOS |
| 4 | Stores (A12), then Edge, Brave and Mozilla's Firefox | Approved by each store; the same suite with the store's copy |
| 5 | Flatpak, passkeys | Each with its own design |

## The code that exists

**LordOS's side** (C, no library beyond what each program already had):

| Where | What |
|---|---|
| `server/src/webpw/pwproxy.c` | `lord-pwproxy`: one question from the browser, one answer back. Static, libc only |
| `server/src/webpw/wppeer.c` | Who is at the other end of the socket |
| `server/src/webpw/wpwire.c` | The closed list: reads a question, refuses anything else |
| `server/src/webpw/wpgate.c` | The limits and the six digits |
| `server/src/webpw/webpw.c` | The socket, the vault that is asked, the questions on the screen and their answers |
| `server/src/webpw/wplinks.c` | The small file: which vault each browser uses |
| `server/src/webpw/wpone.c` | A vault's answer, read whole and written again for the browser |
| `server/src/vault/webmatch.c` | [Matching](#matching), and the public suffix list when it is installed |
| `server/src/vault/webfill.c` | `lord-vault`'s verbs: linked browsers, what was allowed since it was opened, one login |
| `sdk/webpwprompt.jsx`, `sdk/webpwmodel.js` | LordOS's questions |
| `apps/passwords/Browsers.jsx`, `BrowserExt.jsx` | "Browsers and sites" in Passwords; installing the extension |
| `server/src/webpw/wpext.c` | The link in each browser's place: what is there, putting ours, removing only ours |
| `server/src/webpw/wpext_admin.c`, `server/src/sec/brokerext.c` | The root action; what the Passwords app may ask for |
| `packaging/browser/` | The native messaging files |
| `tools/passwords-extension.mjs` | The extension's package: made, signed once, checked at each build |

The linked browsers are in one sealed file beside the vault, not in it: a copy of a `.kdbx` taken elsewhere says nothing about them.
Three browsers may ask, each as itself and linked apart: Debian's Chromium, Debian's Firefox ESR and Google's own package of Chrome
(`/opt/google/chrome/chrome`), recognised the same way.

**The extension,** `assets/browser/passwords/`: Manifest V3, one manifest for both browsers, no library, no build step, about 1,600
lines of JavaScript.

| File | What |
|---|---|
| `match.js` | The rules of [Matching](#matching) and the verdict on what a page declares; pure |
| `detect.js` | Which fields are a sign-in, a new account, a change or a code; what is visible |
| `guard.js` | The layer our menu is in, and whether a click on it is the person's |
| `ui.js`, `content.js` | The key, the menu and the card; filling and noticing a sign-in |
| `desk.js` | The sheets: what was shown, and the only way to act on it; pure |
| `background.js`, `host.js` | Who may ask for what; the closed list and its answers |
| `key.js`, `pair.*` | The browser's own key, and the page where the six digits are written |
| `popup.*` | The toolbar's popup |
| `options.*`, `own.js` | The options page: the browser's own offer to save, and the only code that touches `privacy` |
| `_locales/` | Every language of LordOS |

It asks for `nativeMessaging` and `publicSuffix`, may ask for `privacy` later, and runs on https pages only. It keeps one thing, its key. Of what it filled it
remembers a salted digest while the tab lives, so as not to offer to save it. The pages of the extension have a policy that allows no
connection at all, and a test fails if any file contains a way to make one, to run text as code or to write HTML.

### Tests

```sh
make -C server test                    # among them: webpw-test, webmatch-test (ASan, UBSan, random messages), webpw-e2e with a
                                       # real lord-vault (.lvault and .kdbx), webpw-who, vault-reach-test, webpw-model-test, webpw-prompt-scene, wpext-test, passwords-browserext-scene, and
cd server
node tests/pwext_match_test.mjs        # the rules, with hostile addresses
node tests/pwext_detect_test.mjs       # detection over the fixture pages; permissions, forbidden calls, texts
node tests/pwext_background_test.mjs   # who gets what: frames, forged senders, look-alikes, saving, locked, nonsense answers
node tests/pwext_own_test.mjs          # one setting of `privacy` and no other, given back
node tests/passwords_ext_test.mjs      # the package: signed once, checked at each build; one id; what removing LordOS removes (in a made-up root)
node tests/pwext_approval_test.mjs     # an approval covers only what was on the screen, over random events (PWEXT_RUNS, PWEXT_SEED)
# on a test VM only, never a person's computer. The extension in real browsers against hostile pages, with a stand-in for LordOS
# (chromium, firefox-esr, openssl, Xvfb, a window manager, xdotool, ImageMagick):
node --experimental-websocket tests/pwext/browser.mjs chromium /tmp/pictures es
DISPLAY=:7 node --experimental-websocket tests/pwext/browser.mjs firefox /tmp/pictures es dark
# and a hostile program of the same account against the real connector:
python3 ../tools/vm/e2e/passwords-browser/hostile.py
```

### Tests of the connector

2026-12-28, on a test machine of our own (Debian 13.7 with LordOS from this branch, a made-up vault, sites and accounts, a certificate
authority of its own), with the mouse and keyboard as a person would use them. A build for tests that knows the id of our
extension there.

| With the real path | Chromium 156 | Google Chrome 159 | Firefox ESR 153.9 |
|---|---|---|---|
| Linking with the six digits | yes | yes | yes |
| The first fill: LordOS asks, the site gets exactly the login picked | yes | yes | yes |
| The next one there, without a question | in the page | in the page | confirmed in the toolbar's popup |
| Saving a new login | yes | yes | yes |
| Updating a password | yes | yes | not tried |
| The 2FA code | yes | yes | yes |
| Copy password, Lock | yes | Lock | not tried |
| Vault locked: opened in Passwords from the page, the browser comes back | password | password | security key and PIN |
| "Ask on every fill", removing a site and a browser | yes | removing it | yes |
| Alt+Shift+L opens the popup | yes | yes | yes |
| A site's own security key, with the extension there: registering and signing in | yes | yes | yes |
| Refused in the normal build, which has no id for them | by its unit test | yes | (it isn't) |

Chromium and Chrome were seen in Spanish, Firefox's own texts in English. The security key is a program
(`tests/fido-soft/softfido.c`, over `/dev/uhid`): **no real key was used here.** Chrome came from Google's signed repository, the
one of the Store, and was used without an account; it no longer takes `--load-extension`, so the folder was loaded from
`chrome://extensions`.

**Installed from Passwords,** 2026-12-29, on the same kind of machine (Debian 13.8, LordOS's package built from this branch with an
extension signed by a key made for the test, sessions started by `lord-sessiond`, mouse and keyboard as a person's): with *Install*
pressed in Passwords for the three, each browser took it at its next start, was linked with the six digits and filled the made-up site,
which got exactly that login: Chromium 156, Google Chrome 159, Firefox ESR 153.9. An account that isn't an administrator is refused for
Chrome and Firefox, and told; a link that LordOS didn't make is told, and left alone.

**Seen in Chromium only,** with the installed package: a new version of it keeps the link (a page that was open needs one reload), a page
without https is offered nothing, and a vault that locks while the menu is open. The last two were seen in Firefox with the stand-in too, and
none of the three in Chrome.

**One browser, one vault,** 2026-12-29, the same machine with the package built again from this branch, and two vaults, each with its own
account for the same made-up site. Chromium was linked with the second vault, Google Chrome and Firefox ESR with the first, chosen in
LordOS's question. Chrome's was locked at that moment: LordOS asked for it to be opened, then showed the six digits. Each browser
was offered the account of its own vault and no word of the other's, and the site got exactly that login from each. Firefox,
unlinked in Passwords and linked again with the second vault, got the other account. An account typed by hand and sent with Enter in
Firefox was offered to be saved, and went to its vault. Chrome's link, renamed "Firefox" and its extension then removed in
Passwords: Chrome's link ended and the real Firefox's stayed. A vault whose five idle minutes ran out about when LordOS's question was
answered was found locked, and nothing was filled. Afterwards the made-up passwords were nowhere as plain text in the person's folder nor in the logs, except in the
lists they were imported from.

Later the same day, an account typed by hand and sent with a click on the page's button was offered to be saved in Chromium and in
Chrome, and each went to its own browser's vault: Chromium's to the second, Chrome's to the first. Neither password was
in the person's folder nor in the logs as plain text.

Not tried there with several vaults: a save sent by the page's own script (seen with the stand-in only), a list of links of the
earlier format and the notice that a link couldn't be ended (their own tests only).

**The vault that the card names,** the same day, the package built again: "Personal" open in Passwords' window, and Chromium, linked with
"Trabajo", asked for its vault. The window went to "Trabajo", with its name on the lock screen. Unlocked, Chromium came back to the front.
Passwords closed and opened again started at "Personal", the one the person had used last. With Passwords closed and
"Personal" open, Firefox asked for "Trabajo" too, and the window started there. A vault taken out of the list was seen with a made-up one only.

One thing seen: when the window is already at that vault, and it locked while another window was in front, its password field needs a click
before typing.

**Known: Firefox's own list of what was typed before.** With the field already in use, a click on it opens Firefox's list, and it covers the
top of the extension's. Firefox draws it over the page, where no extension reaches. What the person can do, tried there:

- **Esc, and then the key in the field again.** Esc closes both lists, and the key opens only the extension's.
- **Make Firefox forget that entry:** go to it with the down arrow and press Shift+Delete.

Firefox's settings have a switch for all of it, "Remember search and form history" (Privacy & Security, History), not tried there.

**The package that goes away** (`dpkg` on that machine): the same package again changes no link; removed, Chrome's and Firefox's links
go, and other people's links beside them, or in their very places, stay. Chromium's, in the person's folder, stays and names nothing: at its
next start Chromium takes the extension out by itself, and with LordOS installed again it comes back.

The real key signed nothing.

**Programs of the same account** (`hostile.py`, inside the session and out of it): the socket itself, the connector's program
started by hand, a copy of it, a program with a browser's name, a namespace of its own, nonsense, 400 connections: all refused,
`lord-vault`'s memory the same afterwards. A stand-in in the socket's place while Chromium wanted to save: one connection, no
message. The made-up passwords are in no log and nowhere else outside the browsers' own folders.

**An AI agent,** through `lordos-mcp` on a private desktop, with a real `lord-vault` and a login already allowed
(`webpw_hands_e2e.py`): after its click in LordOS's Notes or in a window that maps as an Android app's does, no fill, copy, code,
save, link or lock, at the levels approve and full, 64 checks. Before that test, its click got the login if the person had pressed
something just before.

**Hostile pages in real browsers,** with a stand-in for LordOS (`pwext/browser.mjs`: covers, frames, look-alikes, forms that send
elsewhere, clicks and keys without a pause, a vault that locks while the menu is open): 2026-12-29, Chromium 74 of 74, Firefox ESR 64 of 64
(fewer because in Firefox a click in the page fills nothing, so what covers the menu has nothing to win). Not run in Chrome, which doesn't let a
test load an extension.

**One browser, one vault** (`webpw-vaults-e2e`, with real `lord-vault`s and made-up `.kdbx` files): each browser asks its own vault and no other,
each yes and each lock for itself, one unlinked with its vault locked, a small file that can't be read, one written by hand, an old one put
back, a new password, a conversion, the first vault moved. And the same with **a vault that does harm** (`webpw_evil.c` in its process's place):
an answer to a question that wasn't asked, with another question's number, a second one, one that comes late, one after it was locked or taken
off the list, one too long, nine hundred logins, one that says everything was allowed, one that says it has no browser (that ends only its
own), and a login's connection used twice, late or for something else. The page (`passwords_onevault_scene`): a list that can't be read, an unlinking
that fails, one that ended.

**Without a machine:** what a browser may write, the limits and who is calling, 14,870 checks with random messages (ASan, UBSan);
the matching, 508,032 pairs compared with the extension's own rules in JavaScript; the whole path with a real `lord-vault`,
251 checks with an `.lvault` and 258 with a `.kdbx`; ten impostors at the socket; the extension's own, 3,238 on detection and texts,
181 on who may ask for what, 11 on what a press is worth in the page (`pwext_press_test.mjs`, the real `content.js`), 110 addresses and 70,573 random events on what a yes covers; LordOS's questions, 56. The vault's own
suites pass as before.

**Not tried, or known not to work:**

- Real sites: only made-up ones. Six separate boxes for a code, and fields inside a closed shadow root, aren't filled.
- Edge, Brave, Mozilla's own Firefox and Flatpak browsers: LordOS refuses them, since only what was tried is in the list.
- **The browser's own manager gets in the way.** Chrome's offer to save opens on top of ours, and its list of addresses typed before
  covers part of our menu; after a fill, Chromium and Chrome offer to keep that same login. The extension's options page can turn off
  the offers (A13).
- **The user name and the 2FA code are copied by the browser,** with its own clipboard, so they stay in LordOS's clipboard history as anything
  a program copies. Only the password goes by LordOS's secret clipboard: the word for it (`copy`) gives `lord-server` a password and nothing
  else, and another thing in it would be a new word of the closed list.
- **A browser's own profile isn't protected** from Files and LordOS's apps: the folder where Firefox keeps an extension installed by hand
  and its `user.js`, or Chromium's `Default/Extensions` and `Secure Preferences`. They are read when the browser starts, but they are
  part of a profile that people move, copy, restore with Backups and start again from nothing, and the files next to them, which say
  the same things, would be open still. What is protected is what isn't the profile's: `docs/FILES.md`.
- For three seconds after an AI agent's click, a person's own is taken as the agent's and is refused.
- What a person types on a site not allowed yet brings the browser's card "Save this account?" even if it is already kept: before a yes
  the browser can't be told. LordOS's own question does say "You already have this account", and the browser gets the same answer
  for a new one, the same one and one with another password.
- The texts in 32 languages were written without a native speaker reading them.

## Left for the maintainer

1. **Signing the package** for Chromium and Chrome, once its content is final (`tools/release/sign-extension.sh`). Until then a build has no
   package for them, and Passwords doesn't offer to install it there.
2. **Publishing it in the stores (A12),** for the browsers that need one.
3. **The limits:** three refusals, ten questions in ten minutes, two minutes for the digits. They are numbers of ours, not measured
   with people.
4. **Keeping the links when the first vault is converted** ([limits](#one-browser-one-vault)): now they end, and Passwords says so.
