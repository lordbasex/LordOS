# Mail roadmap: the desktop mail app with Alma

Approved by the maintainer on 2026-11-29: the whole plan, including the "later" items, built in stages.
The design reference is the mockup "LordOS Mail: correo, calendario y contactos con Alma"
(https://claude.ai/artifact/M1QnRVd4JSN1x5RH4L4PT3, 13 screens; private to the maintainer).

Ground rules for every stage:

- **The layout and the behaviour of a classic desktop client (Outlook for macOS), never its identity.**
  No Microsoft logos, icons, colors or product names. LordOS's own look, accent and fonts.
- **Alma is local.** Every Alma feature uses LordOS's local model (`server/src/llm/`); mail never leaves the
  computer for it. The fixed rules (signatures, domains, links) work with the model turned off.
- **Alma proposes; the person decides.** There are three permission tiers, shown in Settings → Alma:
  - **On its own:** read, summarize, sort into Focused/Other, flag scams, suggest replies, search, propose rules.
  - **Asks first:** move to Trash or Junk, archive in bulk, create or change rules, unsubscribe, mark read in bulk.
  - **Never:** send, delete forever, empty the Trash, open attachments or links, change accounts or passwords.

  Every Alma action is logged in "Alma activity" and can be undone.
- **Security exceptions are approved one by one** when their stage is designed (listed under each stage), and
  recorded in AGENTS.md. The approval of this plan is not the approval of those exceptions.
- **Every stage ships with:**
  - unit and e2e tests;
  - strings in all 35 languages;
  - CHANGELOG, docs/MAIL.md, the paper and the site;
  - a security review of its diff.

## Alongside the stages: what an account syncs ([#241](https://github.com/lordbasex/LordOS/issues/241))

Approved on 2026-11-30, built on the stage 2 branch so it lands with the new Mail (in development): for a provider with
mail, calendars and contacts (iCloud) the person turns Mail, Calendars and Contacts on and off apart, when adding the
account and later in its Services box; chooses which calendars sync (checkboxes, Select All / None, new ones off with a
hint, Reminders lists "not supported"); and the sidebars read "iCloud – Calendar", "iCloud – Contacts". Existing accounts
keep syncing everything (a migration). No security exception. Details in docs/MAIL.md, "Choosing what an account syncs".
Not done yet: choosing address books one by one (an account syncs all of its address books or none).

## Stage 1: the shell and the look (10–14 agent-hours)

**Progress (branch `feat/mail-stage1`, in development; docs/MAIL.md "Layout" and the sections after it):** built and
tested headless (node models, two node scenes, `mail-test`, `app_scene_headless.sh mail_window_scene` in Flow, Classic
and Arabic): the title band and its search, the command bar, the folder pane with Favorites, All Accounts, labels,
color dots, the profile switcher and the rail; Focused / Other (fixed rules in lord-maild), date sections,
conversations, pin, flag with a due date, categories, importance and the account's color on each row; the reading
pane on the side, at the bottom or off; My Day; Calendar, Contacts and Tasks inside the window (no new broker
capability); accounts' label, sending name, color, icon and notifications; profiles with their own notifications;
the Settings window with the sections that have content today. Still to do in this stage: switching profiles by
activity or by time; the Alma summary card (Stage 4 brings its content); a check on the dev VM with a real account
and a screenshot. Summarize Inbox is shown switched off until Stage 4, the Scheduled folder comes with Stage 2.

- **Unified title bar** in the account's accent, with the search field in the middle; it also takes questions for
  Alma.
- **Command bar:** New message, Delete, Archive, Move to, Flag, Mark unread, Sync, More, Summarize inbox, and a
  toggle for My Day.
- **Folder pane:**
  - Favorites, "All accounts", and each account under its label and color dot;
  - the rail, a column at the start edge of the window in every view: Mail, Calendar, Contacts, Tasks, More.
- **Message list:**
  - Focused / Other;
  - grouped by date;
  - conversations;
  - pin, flag with a due date, color categories, importance;
  - the account's color on each row.
- **Reading pane** on the right, at the bottom or off; the Alma summary card sits on top of the message.
- **My Day:** a month grid plus the agenda and tasks of every account.
- **Calendar, Contacts and Tasks views** inside Mail's window, through the rail. The standalone Calendar,
  Contacts and Reminders apps stay.
- **Accounts:** label, sending name, accent color, icon, signature and notifications per account.
- **Profiles:** groups of accounts ("Work", "Home") with their own notifications. They can switch by activity or
  by time.
- **Settings window** with these sections: General, Accounts, Reading, Composing, Signatures, Spelling &
  languages, Notifications, Rules, Automatic replies, Privacy & security, Alma, Calendar, Keyboard shortcuts.

## Stage 2: writing and sending (8–10 agent-hours)

**Progress (branch `feat/mail-stage2`, in development; docs/MAIL.md "Compose"):** built and tested headless (node models,
`mail_compose_scene`, `mail-test` parts "compose" and "outbox", `app_scene_headless.sh mail_compose_scene`): the rich text
editor without marks (fonts, sizes, colors, highlight, lists, indents, quotes, alignment, links, pictures) sent as Mail's own
HTML with a plain-text alternative and inline parts; Markdown and plain text stay as modes; From as one pop-up; signatures
(several, pictures kept by lord-maild, a contact card, per account for new messages and replies, above or below the quote,
the old one migrated); templates; Undo send (5–30 s); schedule send (presets, a day, a time, a time zone) through
lord-maild's outbox with the Scheduled folder (Edit, Send now, Change time, Cancel), sent at the next start; follow-ups kept
by lord-maild (remind or send again); autocorrect (replacements, capitals, one close suggestion), per-paragraph language and
the warning before sending. Microsoft accounts use the same local queue until Stage 5. **Stage 2 is complete (0.8.9.6.4,
in development):** spelling's wavy lines, the spell checker's suggestions and the person's dictionary, the misspelled count and
"✨ Create with Alma" reach the isolated Mail through the broker (`BOP_SPELL`, `BOP_WRITING`, `server/src/sec/brokerspell.c`;
approved by the maintainer on 2026-11-30 for every system app). Not yet: social-network links as a menu (plain links cover them), a check on the dev VM with a real account.

- **A true WYSIWYG rich text editor**, with no visible marks: bold, italic, underline, color, fonts, lists, links,
  quotes and images. Markdown and plain text stay as modes.
- **A reply keeps the original's look** (2026-12-01, the maintainer's request after ws196): in HTML mode the original
  message shows under the editor as it looked and is sent as HTML written again from the sanitizer's safe tree
  (docs/MAIL.md "The original, as it looked"). The mode is named **HTML** instead of "Rich Text".
- **Drafts never lose text** (2026-12-01): a sealed copy on this computer 1.5 s after the last key, the server draft
  after 8 s, a failed save shown, closing waits, and what never reached the server is offered when Mail opens
  (docs/MAIL.md "Drafts never lose text"). Backspace, Delete and typing over a selection work after the mouse was used
  in the body (the second press took the keys from it).
- **Appearance** (2026-12-01): Settings → General → System / Light / Dark for Mail's own windows (docs/MAIL.md
  "Appearance").
- **From** as one pop-up showing the account's label, address and color.
- **Spelling as you type** (lord-spell, system-wide, not AI):
  - per paragraph language detection;
  - autocorrect;
  - a personal dictionary and replacements;
  - a warning before sending if errors remain.
- **Signatures:** several per account, with a logo, links, a contact card and social links. One for new messages
  and one for replies; placed above or below the quote. "Create with Alma".
- **Schedule send:**
  - presets, a date and time, and a time zone;
  - the Scheduled folder, where a message can be edited, sent now or cancelled;
  - IMAP accounts: LordOS sends it, at the next start if the computer was off;
  - Microsoft accounts: the server sends it (see Stage 5).
- **Undo send:** a delay of 5–30 s.
- **Templates.**
- **Follow-ups:** "remind me if nobody answers in N days", optionally re-sending.

## Stage 3: safety (8–12 agent-hours)

**Progress (branch `feat/mail-stage3`, in development; docs/MAIL.md "Scam warnings", "Trackers in links"):** the fixed
rules engine in lord-maild with every rule below, the person's history read from the mail cache, the banner with its
reasons and buttons, blocked links and attachments, Show Anyway, blocked senders moved to Junk, local impersonation
reports, the verified badge, and tracking parameters and redirectors removed from links, built and tested headless
(`mail-test` "scam", `mail-safety-model-test`). Alma's judgement waits for stage 4 (`scam_add(…, SCAM_ALMA, …)`).
Approved on 2026-11-30 and built on the same branch: the optional domain-age lookup over RDAP ("Domain age"), and checking
received OpenPGP and S/MIME signatures in the new sandboxed helper `lord-mailsig` ("Signatures"; an opaque S/MIME
message's content is not shown yet). Signing and encrypting sent mail is designed in `docs/MAIL-SIGN-ENCRYPT.md` and waits
for its own approval.

- **Scam detector.** A fixed rules engine in C, inside lord-maild, plus Alma's judgement:
  - the display name names a brand while the domain doesn't match it. Each person's real sender domains are
    learned from the mail they already have (e.g. Banco Galicia → galicia.ar);
  - SPF, DKIM and DMARC failures, read from Authentication-Results and checked again where possible;
  - lookalike and punycode domains;
  - a Reply-To that differs from the sender, especially a free mailbox;
  - link text that doesn't match the link's real address;
  - risky attachments (.html, .htm, .zip with executables, Office macros);
  - urgency or threats combined with a request for data or a payment;
  - the first message ever from this sender.

  Each warning is a banner that shows its reasons. The message's links and attachments are blocked, with
  "Move to Junk and block", "Report impersonation" and "Show anyway". A sender that passes gets a verified
  badge.
- **Tracker blocking:** strip tracking pixels and tracking redirect parameters. Remote images stay blocked
  until the person allows them.
- **S/MIME and OpenPGP:** check signatures in place (lord-pgpv). Signing and encrypting the mail you send comes
  later in this stage.
- *Security approvals needed:* an optional domain-age lookup (RDAP) for links, which is a new network
  destination.

## Stage 4: Alma in Mail (14–18 agent-hours)

**Progress (branch `feat/mail-stage4`, in development; docs/MAIL.md "Alma in Mail"):** built and tested headless
(`tests/mail_alma_scene`): summaries of a message, a conversation and today's inbox; a mail in another language shown in
the reader's; replies sent in the sender's language with a preview, a back-translation, Send Both and the own copy kept
locally (any pair of the 35 languages from Send in Another Language); suggested replies and Answer Every Question; writing
help (correct, improve, shorten, more formal, friendlier); Focused / Other learning from the person's moves; the search
that answers questions (the words searched for, the messages, then the answer, offline); dates found in mail offered for
Calendar or Tasks; "When they'll read it"; the command panel with the three tiers, confirmation cards, Alma activity and
Undo (the exception "Alma acting on the mailbox" was approved by the maintainer on 2026-11-30); meeting prep. Not done
yet: rules written in plain words (they need stage 6's rules), commands beyond the six closed ones, and a check on a
real model and mailbox.

- **Summaries** of one message, a thread or the whole inbox ("what's important today"), with suggested actions
  (reply, create an event, remind me).
- **The Focused/Other classifier:** local, learns from the person's moves.
- **Smart replies,** and "answer every question in this mail".
- **Writing help,** on a selection or the whole draft: correct, improve, shorten, change the tone, translate.
- **Translation both ways:**
  - **Reading:** a mail in another language is shown in the system's language (Settings → Language & region),
    with the original one click away.
  - **Replying:** the person writes in their own language. The mail goes out in the sender's detected language,
    with a preview of how it will read and a back-translation to check it.
  - **The person's own copy:** their own-language version of each sent message is kept locally and never sent,
    unless they choose "Send both".
  - **Any pair** of the 35 languages from "Translate to…".
- **Search that answers questions:**
  - "how much did I pay for electricity this year";
  - Alma shows the filters it used, then the answer;
  - it searches the local index, offline too.
- **Rules written in plain words:** Alma builds the rule and shows it before saving.
- **Events and tasks found in mail** (appointments, due dates) are offered for Calendar or Tasks.
- **A suggested send time,** from when the recipient usually answers ("When they'll read it").
- **The Alma command panel:**
  - natural-language control over the mailbox ("delete all the spam", "archive newsletters older than 7 days");
  - the three permission tiers;
  - confirmation cards;
  - the activity log and undo.
- **Meeting prep:** the mail, files and last conversation with each attendee.
- *Security approvals needed:* Alma acting on the mailbox, through closed commands with the permission tiers.

## Stage 5: Microsoft accounts in full (8–10 agent-hours)

- Calendar, contacts and tasks sync through Microsoft Graph. The permissions are already registered:
  Calendars.ReadWrite and Contacts.ReadWrite.
- Server-side scheduled send.
- Automatic replies through the mailbox settings: an inside reply and an outside reply.
- Server rules where the server can run them.
- Invitations: send them and answer them.
- *Security approvals needed:* `graph.microsoft.com:443` for lord-maild, bound to the same sign-in.
- **Progress (2026-11-30, in development):** approved and built on `feat/mail-stage5` (docs/MAIL.md "Microsoft accounts in
  full"): calendars, contacts and To Do through Graph's delta queries, uploads, automatic replies, server rules (never a
  forwarding one), server-side scheduled send and invitations answered on the server. The new Graph permissions must be
  added to the Entra app registration. Not tested against a real account yet.

## Stage 6: rules, inbox care and voice (8–10 agent-hours)

**In development (2026-11-30, branch feat/mail-stage6):** the rules editor (conditions, exceptions, actions, Test on the
Last 30 Days, on new mail or Run Now, a rule written in words), automatic replies for IMAP accounts, one-click
unsubscribe and Inbox Care, focus mode, Read Aloud, and Alma's `rule` and `unsubscribe` commands are built. Dictate (lord-stt,
Whisper; docs/VOICE.md "Dictation") and Read Aloud in the isolated Mail (`BOP_VOICE`) followed on branch feat/voice-stt,
with their approvals of 2026-11-30. Details in docs/MAIL.md, "Rules, inbox care and voice".

- **The rules editor:**
  - conditions, exceptions and actions;
  - "Test on the last 30 days";
  - run on new mail or on demand.
- **Automatic replies for IMAP accounts.**
- **One-click unsubscribe** (List-Unsubscribe / RFC 8058) from what the person never opens.
- **Focus mode:** notifications only for Focused, per profile and by schedule.
- **Voice dictation and read-aloud** with LordOS's speech engines.
- *Security approvals needed:*
  - unsubscribe POSTs to the sender's host, a new network destination class;
  - the microphone for dictation.

## Stage 7: beyond the classic client (12–16 agent-hours)

Approved on 2026-11-29 (RSS feeds were declined):

**Progress (2026-11-30, branch `feat/mail-stage7`, in development):** built: the screener, snooze and reply later, quick steps
(without "create a task"), identities, import and export (mbox, .eml, Outlook .pst through the sandboxed `lord-mailimport`,
approved 2026-11-30), the command palette, VIP senders, the receipts box, the cache encrypted at rest (approved 2026-11-30), the
per-account network permission. Also built: the attachments browser, Mail ↔ Notes ↔ Tasks links, Mail in Backups (its files are in the
home folder). Large attachments through LordOS Cloud and meeting prep across Files and Notes are built too (the `cloudlink` and `localsearch` broker verbs, approved 2026-11-30). Phone alerts were declined on 2026-11-30.

- **Screener for new senders.** A first message from an unknown sender waits in "To approve". If it is turned
  down, that sender never reaches the inbox again.
- **Snooze and Reply later.** Snooze hides a message until a chosen time. Reply later keeps a stack of what
  needs an answer.
- **Quick steps:** one button that runs several actions (move to Invoices + mark read + create a task).
- **Aliases and identities per account,** each with its own signature.
- **Large attachments through LordOS Cloud:** upload and send a link.
- **Attachments browser:** every PDF, photo and spreadsheet of every account in one searchable place.
- **Import and export:** Thunderbird and Apple Mail (mbox, maildir), Outlook (.pst) and .eml, in and out.
- **Command palette (Ctrl+K)** for keyboard-first use.
- **VIP senders,** whose mail always notifies, focus mode or not.
- **A receipts box:** invoices and receipts go to their own place and skip the inbox.

Also approved on 2026-11-29: the items only an operating system can offer.
- Mail encrypted at rest with a key from LordOS's keyring.
- Mail, signatures and rules in Backups.
- Mail ↔ Notes ↔ Tasks links.
- Alma meeting prep across Files, Calendar and Notes.
- Per-account network permission.
- Focused-mail alerts on the phone.

The encryption at rest and the phone alerts each need their security exception approved first.

Target: 0.8.9.6.4-beta. 0.8.9.6.3-beta ships what already works, without this redesign.

Total: about 68–90 agent-hours, plus about 6–8 for the operating-system items.
