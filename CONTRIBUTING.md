# Contributing to LordOS

Thank you for helping. The full guide is at
**[lordos.org/legal/contributing](https://lordos.org/legal/contributing/)**; this is the short
version.

## Reporting a bug

**Security problems are not reported in issues**: see [SECURITY.md](SECURITY.md). For anything else, open an
[issue](https://github.com/lordbasex/LordOS/issues/new/choose) and include what is below. It makes the difference between a
problem we can fix and one we can only guess at.

### 1. Collect the report

Open Terminal and run:

```sh
lordos-issue
```

It only reads, sends nothing, and saves `~/lordos-issue-<date>.txt` with your LordOS version, PCI and USB devices (`lspci`, `lsusb`), CPU, memory, disks and partitions,
displays, input devices, network, sound, drivers, an integrity check (LordOS's signed code, each app's signature, changed files, kernel taint and software sources), failed services, firmware messages, the session's log, what the Linux apps you opened printed and Xwayland's log, and the errors of this boot. Addresses, your user and computer names and home paths are replaced.
It asks for your password to read the kernel log and every package file; without it, the report is shorter. **Read the file before posting it**, since issues are public. Paste it in the **Logs** box of the form.
Run it in the LordOS Terminal (not under `sudo`) so it also has the **Wayland and X11** section: the compositor's globals against LordOS's protocol table (`lordos-testbench --globals`), Xwayland's version, the variables that choose an app's backend and the programs connected to the Wayland and X11 sockets (names only). If you ran `lordos-testbench --toolkits` (how GTK and Qt apps work here, [docs/TOOLKIT-AUDIT.md](docs/TOOLKIT-AUDIT.md)), that section also sums up its last result: combination ids, scores, versions and failed check ids only. When a GTK or Qt app misbehaves, run it first; System Information's hardware report can include it too ("Include framework compatibility").

If a Linux app misbehaves, also run `lordos-issue --app <program> [arguments]`: it runs the program as you for up to 20 seconds (`--seconds N` before `--app` for longer, at most 300) with `WAYLAND_DEBUG=1` and saves its last 200 Wayland protocol lines to `~/lordos-wayland-<date>.txt`, with every title, typed text and file name replaced by `<text>` and its app id by a hash (interface names and clipboard types stay). Read it, then attach it too. `lordos-issue --gpu` prints the graphics compatibility report, now with each card's explicit sync, atomic modesetting, planes, scanout formats and drm-lease ([docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md)).

If the desktop doesn't start, press **Ctrl+Alt+F2** to get a text console, sign in and run it there (while the LordOS desktop is running, Ctrl+Alt+F2 doesn't switch consoles). On the live
system it works the same way. If `lordos-issue` isn't there (before 0.8.7.1), send the output of these:

```sh
lordos-fetch --share --color=never
grep -E '^N:' /proc/bus/input/devices
journalctl -b -p warning --no-pager | tail -n 80
tail -n 60 /var/log/lordos/users/$USER/compositor.log
```

### 2. Say what happened

- The LordOS version and how you installed it (ISO, Raspberry Pi image, or on Debian).
- The computer's model.
- The exact steps, what you expected, and what happened instead. A photo of the screen helps when nothing else can be collected.

### 3. Share how your hardware runs

If everything works, a hardware report helps too: **System Information → Report → Share on GitHub**. What has been
reported so far, and which machines nobody has reported yet (NVIDIA cards, recent Intel graphics, AMD APUs…), is in
[docs/HARDWARE-REPORT.md](docs/HARDWARE-REPORT.md).

## Ideas

Use the feature form, and say what problem it solves. Check [the open issues](https://github.com/lordbasex/LordOS/issues) first.

## Pull requests

We want to merge what you send. This is what makes that possible. It is long because LordOS is a whole desktop:
one change can behave differently on every graphics card, and the same build goes to everyone.

### Before you write the code

- **A small fix** (a crash, a wrong text, a build error, a clear bug with a clear cause): send it.
- **Anything else**: open an [issue](https://github.com/lordbasex/LordOS/issues/new/choose) first and wait for an
  answer. A change in how something behaves is decided for every person who uses LordOS, so we would rather agree
  on it before you spend your time.
- The work for the next pre-release is not public until it is released. A pull request that touches the same code
  may not apply by then, through no fault of yours. Asking first lets us tell you.

### What we don't take

- Changes to the security rules without their own request: a new root action, sandboxed helper, library, native
  call (`lord.*`) or broker verb, or more access for an existing one. Each of those is approved by the maintainer,
  one by one. Open an issue that says what you need and why; don't put it inside another change.
- Dependencies outside the policy table in [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).
- A feature that an issue already decided against.
- A change of behaviour for everyone with no option to keep the old one.
- Several unrelated changes in one pull request. One change each; they are reviewed and merged faster.

### The checklist

Copy it into the pull request (the template has it) and tick what you did. An empty box with a reason is fine;
a ticked box that isn't true is not.

- [ ] One change, on a branch from `main`, opened against `main`.
- [ ] It builds with no warnings on Debian 13, with and without the GPU path:
      `make -C server -j4` and `GPU=0 make -C server` (packages: [docs/VM-SETUP.md](docs/VM-SETUP.md)).
- [ ] `make -C server test` passes, and its totals are pasted in the pull request (`make -C server test-full` too
      when you touch a helper or the sandbox). A suite that prints "skipped: needs X" is fine; say which.
- [ ] `npm install && npm run build` passes when you touch `sdk/`, `runtime/`, `apps/` or the login screen.
- [ ] `node tools/i18n-check.mjs` passes. If you added or changed an interface text, it is in **every** language
      under `assets/locales/`, not only English.
- [ ] There is a test for the change, and it fails without it. A change to a parser (mail, the remote desktop,
      uevents, any file format) adds a case with the input that broke it.
- [ ] English only in code, comments, commit messages and docs.
- [ ] Every commit is signed off (`git commit -s`, see below).
- [ ] `CHANGELOG.md` has an entry under `[Unreleased]`: what was wrong, what changes, how it was checked.
- [ ] The document of that part in `docs/` says what the code now does ([docs/README.md](docs/README.md) lists them).
- [ ] No edits to pinned or generated files:
  - `themes/default`, `themes/classic`, `themes/workspaces` and `themes/luna` are a pinned copy of
    [LordOS-themes-official](https://github.com/lordbasex/LordOS-themes-official) ([themes/README.md](themes/README.md)).
    A change to a desktop style goes to that repository; it reaches LordOS when the pin moves.
  - `server/src/ui/unidata.h` is written by `tools/gen-unicode.mjs`.
  - the code manifests and signatures are made at release time (`tools/code-manifest.mjs`).
- [ ] Security: no new root action, helper, library, native call or broker verb, and no wider access for one that
      exists. Files are written only where they already are (the home folder and the user's mounts), and nothing
      gives the interface's JavaScript a way to run a command.
- [ ] The "Tested by hand" section below is filled in.

### Tested by hand

Tests pass on code that is wrong on real hardware, so every pull request says what a person saw. Put this in the
pull request:

- **What you tried**, step by step, and what happened.
- **On what**: laptop, desktop, Raspberry Pi or virtual machine; the graphics card (Intel, AMD, NVIDIA and which
  driver, or the VM's); how many monitors and how they are connected.
- **The LordOS version** and how it was installed, and that it ran your build (not only that it compiled).
- **Screenshots** of before and after, or the lines of the session's log, when there is something to see.
- **What you did not test.** This is the part we need most. "Plugging the monitor in and out was not tried after
  the change" tells us where to look; silence makes us find it after the release.

Never write that something works where you haven't run it.

The least we ask for, by area:

- **Displays and mode setting** (`server/src/kms.c`, `server/src/hw/display.c`, `server/src/outputs.c`, uevents):
  a monitor plugged in and out while the session runs; suspend and wake, also with a monitor plugged in or out
  while asleep; on a laptop, the lid closed and opened with and without an external monitor; two monitors or more,
  with one turned and one at another scale; switching to a text console and back; the login screen. Say which of
  Intel, AMD, NVIDIA, Raspberry Pi and a virtual machine you ran it on. One is enough to send it, but we merge
  only when the others are covered, by you or by us.
- **Focus and keyboard routing** (who gets the keys and the pointer): a full-screen app and leaving it; a window
  on each monitor; changing the virtual desktop or the activity with windows on several; a Linux app (Wayland and
  X11) next to a LordOS app; menus and dialogs that open over a window; the shortcuts that must still reach the
  desktop.
- **Sessions and input** (`lord-sessiond`, the login screen, the lock, evdev): signing in and out twice in a row;
  locking and unlocking; a second user; suspend and wake at the lock screen; a keyboard and a mouse plugged in
  while it runs; a touchpad or a touch screen if you have one; restarting and shutting down from the desktop.

For anything else: say what the change can reach, try that, and list the rest as not tested.

### Review

A maintainer reads the code, runs the suites and tries it on our own machines. We may ask for changes or for one
more test. When it is ready it is merged, and the changelog names you.

Sometimes we can't merge a pull request as it is: it no longer applies to the code of the next pre-release, it
breaks a case you could not test, or it needs a part only we can do (a security review, a signature, a
migration). Then one of these happens, and we tell you which:

- we land the fix ourselves, **as your commit, with your name and sign-off**, and add ours on top for what was
  missing;
- we keep the idea for a later release and say so in the issue, with credit when it ships;
- we close it and explain why.

A closed pull request is not a judgement of your work. Finding the cause is most of a fix, and it is yours.

## License and sign-off (DCO)

LordOS is released under the [MIT license](LICENSE). Contributions are accepted under the same
license (inbound = outbound): by contributing, you agree that your work is released under MIT.

We use the [Developer Certificate of Origin](https://developercertificate.org) (DCO): by signing
off a commit you certify that you wrote it, or otherwise have the right to submit it under the
project's license. Every commit must carry a `Signed-off-by` line with your real name and email,
which `git commit -s` adds:

```
Signed-off-by: Your Name <you@example.org>
```

Pull requests with unsigned commits can't be merged.

## Rules

- **English only** in code, comments, commit messages and documentation. Interface text goes in
  `assets/locales/<language>/` for every language in the same change (all of them complete), never hard-coded.
- **Translations** of the interface into a new language follow [docs/TRANSLATING.md](docs/TRANSLATING.md): start from
  `assets/locales/en/`, run `node tools/i18n-check.mjs`, open a pull request. A language ships only when it is
  complete, and every new or changed English text goes to every language in the same release.
- **Tests must pass:** `make -C server test` (and `make -C server test-full` when you touch the
  helpers or the sandbox), plus `node tools/i18n-check.mjs`, which also runs
  `tools/brand-check.mjs`, `tools/err-check.mjs` and `tools/native-err-check.mjs`.
- **Follow AGENTS.md** for the architecture and code rules of each part.
- **Brand rules:** use the LordOS name, the crown logo and Alma as described in
  [docs/LORDOS-BRAND.md](docs/LORDOS-BRAND.md), and don't use third-party brand or product names in
  the interface.
- Be kind: everyone here follows the [code of conduct](CODE_OF_CONDUCT.md).
