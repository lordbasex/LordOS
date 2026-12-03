<!-- Read CONTRIBUTING.md, "Pull requests", first. Anything beyond a small fix needs an issue before the code. -->

## What it changes and why

<!-- The problem, its cause, and what this does about it. Link the issue: Fixes #... -->

## Checklist

Tick what you did. An empty box with a reason is fine.

- [ ] One change, on a branch from `main`
- [ ] Builds with no warnings: `make -C server -j4` and `GPU=0 make -C server`
- [ ] `make -C server test` passes (totals pasted below)
- [ ] `npm run build` passes (when `sdk/`, `runtime/`, `apps/` or the login screen change)
- [ ] `node tools/i18n-check.mjs` passes; a new or changed text is in every language
- [ ] A test for the change; a case for any parser it touches
- [ ] English only in code, comments, commits and docs
- [ ] Every commit signed off (`git commit -s`)
- [ ] `CHANGELOG.md` entry under `[Unreleased]`
- [ ] The matching document in `docs/` updated
- [ ] No edits to pinned or generated files (`themes/<style>/`, `unidata.h`, code manifests); a style change goes to LordOS-themes-official
- [ ] No new root action, helper, library, native call or broker verb, and no wider access for an existing one
- [ ] No new dependency outside the policy table in `docs/ARCHITECTURE.md`

```
(paste the totals of make -C server test here)
```

## Tested by hand

- **What I tried, and what happened:**
- **Computer:** <!-- laptop, desktop, Raspberry Pi or VM; graphics card and driver; monitors and how they are connected -->
- **LordOS version, and how it was installed:**
- **Screenshots or log lines:**

## Not tested

<!-- Be honest: this is what we check first. For displays, focus and keyboard, sessions and input, see the minimums in CONTRIBUTING.md. -->
