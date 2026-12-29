# A safe's settings: one window

**Status: the window is built, in development, in no release (section 16). Asked for by the maintainer on 2026-12-28, who also chose the name (*Ajustes de la
caja fuerte*) and the look (a machine's settings in Machines), and approved U1, W1 to W7, W9, W10, U3 and U5 for safes. Not approved: W8, U2 and U4.**
What needs a call that `lord-server` doesn't have yet isn't shown. Where this file and `AGENTS.md` differ, `AGENTS.md` wins.

What a safe is: [ENCRYPTED-DISKS.md](ENCRYPTED-DISKS.md) part A. How "password and key" works inside, and its rules: `UNLOCK-METHODS.md`, on the
branch `design/backup-jobs-keys`. Safes that grow, *Make it smaller* and the rescue are on `feat/safes-grow` (#633); destroying one, on
`feat/safe-destroy`. None of the three is in this document's base. The pictures: section 14.

Words: **Read** (in the code, not run), **Known** (tests do it today), **To test**.

## 1. Summary

| Question | Proposal |
|---|---|
| Where | One entry, *Ajustes de la caja fuerte…*, in the menu of a safe, open or closed, in Files and in Passwords → Safes; and an **i** in Files' status bar while inside an open one. It replaces *Formas de abrirla…* and *Cuándo se cierra…* |
| What | A window of its own, so Files stays usable. Four sections at the start, each with a glyph and a line that says how it is now: **Llaves y contraseña**, **Cuándo se cierra**, **Archivo y espacio**, **Copias y mantenimiento** |
| The main question | *Qué hace falta para abrirla*: password, security key, either of them, both together. It isn't a setting that is stored: it is read from the ways in the safe's file, so it can't say one thing while the safe does another |
| Going from one to another | An assistant. The new way is added, tried, and only then the old one is taken off. Every step says what opens the safe if the power goes there |
| Asking for a way in | For every change of how it opens, also when the safe is open. One proof serves for one assistant, five minutes at most, and never for a second change (section 7) |
| A key that got its PIN later | The window says that this safe still opens with a touch alone, and offers *Pedir también su PIN…* (section 6) |
| New root actions, helpers, libraries, packages | None. W7 gives one more use to a word that `safe-open` has already |

## 2. What was found

1. **The person who asked for it had it on the screen.** *Formas de abrirla…* already adds a password, adds a key, removes one and replaces the
   recovery key. They read that menu and asked for a place to do those things. "Ways" is our word. People look for *settings*, *my key*, *my
   password*. So the entry says *Ajustes*, and the first section has the words *llaves* and *contraseña* in its name.
2. **The list doesn't say what matters.** "Any of them opens it" is one line of small text, and it is exactly what decides whether adding a
   password makes the safe more secure or less. Adding one has to ask: *instead of the key, either one, or both?*
3. **A name, or a date, is kept but not shown.** `info` gives each way's date (`added`) and `addWay` takes a name (`label`); the sheet
   shows no date and always sends an empty name. Two keys of the same model can't be told apart.
4. **Names go by slot number, in `safes.json` on this computer** (Read, `learn()` in `safe.c`). On another computer the safe's ways have no
   name or date. And if a way is changed there for another one that takes the same slot, this computer goes on showing the old name for it.
   Removing "the lost key" by its name could then remove the good one. W1 ends it.
5. **The password kept in Passwords isn't updated** when the safe's password changes (Read: only `create` writes that item). *Abrir con
   Contraseñas* then fails with "that doesn't open this safe". Also, after the safe's file is renamed, its row in Passwords no longer finds
   the item, because they are matched by path and the item has the old one.
6. **The same key can't confirm and be added again in one go.** After confirming, a new key has to be *another* one while the first stays
   plugged in (Read, `look_for_key()`). Unplugging it and plugging it in again gets past it, and nothing says so. It is what somebody with one
   key and a new PIN needs.

**What works today, with nothing built:** to go from the key alone to a password alone, *Formas de abrirla… → Agregar una contraseña…*, confirming
with the key, and then *Quitar* on the key, confirming with the new password.

## 3. The window

It follows a machine's settings (`apps/machines/configure.jsx`), which people already know:

| | |
|---|---|
| Start side, 250 wide | The safe's icon with its lock, its **name** and *Abierta* or *Cerrada*; under them the sections: glyph, title, and one line with how it is now |
| The section | Its glyph, title and summary; then rounded cards of rows (`SettingsCard`), and buttons in the same pill shape |
| Changing something | Nothing is applied while it is being chosen. A section with a change not saved has a dot. At the end, *Cancelar* and *Guardar*; for how it opens, *Continuar…*, because there the change is an assistant |
| Narrow, under 760 | The sections in a menu, as Machines' side bar does |
| Title | *Ajustes de la caja fuerte*. Passwords has *Ajustes de la bóveda* already |

`SettingsWindow`, `SettingsCard`, `SettingsRow` and `PillButton` are in the SDK already (`sdk/settingswindow.jsx`). **Proposal:** Machines' `Sym`, `SideRow`,
`PaneHeader`, `Pill` and `Sheet` (`apps/machines/kit.jsx`) go there too, and `SettingsWindow` takes a glyph for each section and a header. Machines then
uses them from there, with no change to be seen. The glyphs need a folder of LordOS's own: Machines' are in a package that not everybody has.

**Who draws it:** the desktop, as today's sheets. It is never an app's: no password, recovery key or key passes through the Passwords app, which only
asks for the window with the two words it has (`ways` opens the first section, `closing` the second), so nothing new crosses the broker.
**The person's alone** at every Hands level (`handsDeny: 'never'`), whole: also reading it, as today.

**From an open safe or a closed one:** the same window. If the safe closes while it is open, it stays and says *Cerrada*.

## 4. Llaves y contraseña

### 4.1 What is needed

| Choice | What it says | In the file |
|---|---|---|
| Contraseña | The person who knows it opens it | password slots only |
| Llave de seguridad | Whoever has the key opens it. If it was added with its PIN, the PIN has to be known too. (Not "if the key has a PIN": section 6) | key slots only |
| Cualquiera de las dos | One is enough. The most comfortable, and as strong as the weakest | both kinds, each alone. It is what a safe with a password and a key is today |
| Las dos juntas (U1) | Always both. One alone doesn't open it | one slot for each key, mixed with the password |

- **Four, and not three.** `UNLOCK-METHODS.md` 4.1 has three and doesn't offer "either" for new ones. Here it is offered: it is what exists, somebody who
  has it must see it chosen, and it needs nothing new. Its line says what it costs. **To be decided with that document.**
- The four say nothing of "recommended".
- **The recovery key opens alone in the four**, and it is said next to them. With *las dos juntas*, another Linux opens the safe with the
  recovery key only.
- A combined way next to one that opens alone is a change that didn't finish: *"El cambio no se terminó: la llave sola todavía la abre"*, with
  *Terminar* and *Deshacer*.

### 4.2 What there is

A row for each password and key: its name, when it was added, whether it asks for its PIN or opens with a touch alone, and the last thing known: when
it last opened the safe on this computer, or that it hasn't yet.

| Action | What it does |
|---|---|
| **Agregar otra llave…** | Its name (suggested: the maker's), its PIN if it has one, two touches. In *las dos juntas*, the password too. At most 8, the limit that `UNLOCK-METHODS.md` proposes; today only the header's 32 ways limit it |
| **Agregar una contraseña…** | Shown when there is none. It asks first: instead of the key, either one, or both |
| **Cambiar…** (password) | One sheet: the one of now, the new one twice. The new one is tried before the old one goes. Offers to update it in Passwords |
| **Ver…** (key) | Rename (*Llave de casa*), when it was added, its PIN (section 6), the last time it opened it, *Quitar…* |
| **Quitar…** | When it can't, the button is off and the reason is there, not in an error afterwards: *"No se puede: es lo único que la abre, además de la clave de recuperación. Agregá antes otra llave o una contraseña"* |
| **Comprobar la que tengo…** (recovery) | The person types the one on their paper. It is tried and nothing changes. The day is remembered |
| **Crear una nueva…** (recovery) | Who asks, and then why: section 4.3 |
| **Guardar la contraseña en Contraseñas** | On or off, also after the safe was made. With *las dos juntas* its row says plainly what it costs: *mientras Contraseñas esté abierta, lo único que se te va a pedir es la llave: quien la tenga, entra*. With the key alone it isn't shown |

With one key only, a box stays there: if it is lost, only the recovery key opens the safe.

**Several passwords** are allowed today, for two people. They stay, with a name (*Contraseña de Ana*). Removing hers doesn't undo what she could copy.

### 4.3 The recovery key

A card of its own, asked for by the maintainer on 2026-12-28 so that replacing it is easy to find: when it was made, when it was last checked, and two buttons. The same in
Passwords and Backups later, so its pieces are the SDK's and take their texts as arguments (`sdk/recoverykey.jsx`): the question, the new key with one group to type back, and the dates.

*Crear una nueva…* asks for a way in (the recovery key too), and then **why**:

- *La perdí*: a new one is made, and the old one stops working.
- *Alguien puede tenerla*: the same, and then it says that it isn't enough. The old key opens an old copy of the file, and through it today's, because the inner key is the
  same. So it offers to move everything to a new safe (U5); without that call it says what to do instead, and shows no button.

## 5. From one to another

### 5.1 The steps

**As built, 4 and 5 are one step:** the last request asks for the new way, and that is the test, so it was being asked for twice in a row. The screen says why it is asked again. Another
key that has to be there has a step of its own, with its name, and may be left out when another one opens the safe: then what it loses is said by name before the end.

Every assistant has the same five, less the ones it doesn't need. The maintainer's case, from the key alone to both:

| | Step | What is written | If the power goes here, it opens with |
|---|---|---|---|
| 1 | *Demostrá que es tuya*: a touch | nothing | the key, the recovery key |
| 2 | *Tu clave de recuperación*: type the one there is, or make another and type a part back | nothing, or a new one next to the old one | the same |
| 3 | *La contraseña nueva*, twice; two touches | the combined way, next to the old one | the key; both; the recovery key |
| 4 | *Probar las dos juntas*: password and touch | nothing: it is read back from the disk and opened | the same |
| 5 | *Dejar solo las dos juntas* | the key alone goes, in one write of the header, first one copy and then the other | the old ways or the new ones. **Never none** |

Leaving at 1 to 4 changes nothing that was there: what step 3 added is taken off, and if that fails, 4.1 says the change didn't finish. Only step 5 closes
something. The rules of the disk are the ones in ENCRYPTED-DISKS.md 6.3b, and don't change.
Steps 2 and 4 try something without changing it, which needs W3. Without it, step 2 only offers to make another recovery key, and step 4 is the confirmation of step 5, given with
the new way.

### 5.2 All of them

| From → to | Added first | Taken off last | Needs |
|---|---|---|---|
| Key → password | password | every key | today's calls, one confirmation for each |
| Key → either | password | nothing | today's calls |
| Password → key | key (then: *agregá otra*) | password | today's calls |
| Password → either | key | nothing | today's calls |
| Either → password, or key | nothing | the other kind. Tried first with what stays | today's calls |
| Any → both | one combined way for each key | everything that opens alone but the recovery key | U1 |
| Both → password | the password alone (it can be the same one) | every combined way | U1 |
| Both → key, or either | each key alone, with its touches | the combined ways | U1 |
| Another password, in both | a combined way for each key | the old ones | U1, and U3 for a spare that isn't there |

- **A spare key kept somewhere else** can't be asked for a touch. To go to *both* from the key alone, each key has to be there once: the assistant names the
  ones that aren't, and says that they won't open it until they are added again. With U3, later changes don't need them.
- **It is said once** that it gets weaker: both → anything, and anything → either.

### 5.3 The copies there are already

No change reaches a copy made before: a backup, a stick, another computer. It opens with what opened it that day. And since the safe's inner key is
always the same, **an old copy and its old way also open today's file** (Known, `tests/safe_e2e.sh`). The last step says it, with how many copies the
person's own backups have and up to which day. What does end it is *Pasar todo a una caja fuerte nueva* (U5), in the last section.

## 6. A key that got its PIN later

**What happens (Read; to be confirmed with a real key).** When a key is added, the safe's file notes whether the PIN was used. If the key had none,
LordOS never sends one for that way (`open_by_key`: a PIN only when `f.pin == 1`), and the key answers to a touch alone, also after its owner sets a PIN
on it. So setting a PIN protects the safes made **afterwards**. It isn't a fault that can be corrected on opening: with a PIN the key may give another
answer, which opens nothing of the old way.

**What the window does:**

- **Always**, the row says it: *abre con solo tocarla*, or *pide su PIN*. It is in the file (W1).
- **There is always a way to put it right:** *Pedir también su PIN…*, in the key's own sheet (*Ver…*), whether or not LordOS knows that the key has a PIN. If it turns out
  that it has none, the assistant says so before it changes anything, and how to set one (or does it, with W10).
- **When the key is used** for this safe and lord-vault sees that it has a PIN now (W5), the same button comes out to the row, and a box at the top explains it, with
  *Dejarla así* for whoever prefers a touch. It is looked at only then, in the key that is there for that request. The window never talks to a key by itself.
- **What the button does:** it adds the same key again, with its PIN. A touch to prove it is theirs, the PIN, two touches, one more to try it, and only then the old
  way goes. Until W5 the same key can't be both, so the assistant asks to unplug it and plug it in again (or to confirm with the recovery key). The result is the same.
- **A wrong PIN counts in the key itself,** and too many block it. The sheet says how many tries are left: lord-vault reads that number already, and doesn't pass it on for safes (W5).
- It also says that the copies from before go on opening with a touch.

The opposite too: a key whose maker's program **reset** it is another key, and opens nothing of before. The row can't know; the Help page says it.

## 7. What is asked, and when

### 7.1 Open, closed, and the way in

| What | Open | Closed | Asks for a way in |
|---|---|---|---|
| See the window | yes | yes | no |
| Add, change, remove, replace, go to another mode | yes | yes | **always** |
| Check the recovery key | yes | yes | it is one |
| Keep the password in Passwords | yes | yes | the password itself, tried before it is kept. Taking it out: no, only Passwords unlocked |
| Name of a key | yes | yes | no |
| When it closes | yes | yes | no |
| Rename, move | no: its file is in use | yes | no |
| Make smaller (#633), bigger (W8) | no | yes | yes |
| Check it | it closes it first, and says so | yes | yes |
| A new one with everything in it (U5) | no | yes | yes |
| Destroy | no | yes | yes, or its name typed, as approved |

Where it has to be closed, the control is off and one box offers *Cerrarla ahora*.

**Why some things don't ask.** The name of a key, the file's name and place and the closing rules aren't protected by the safe's encryption: any program of
the person's can rename the file or write `safes.json`. Asking for the password there would promise a protection that doesn't exist. They are still the
person's only, never an agent's. **This departs from "every change has to be proved", and it is the maintainer's to decide.** The case to look at is loosening the closing rules on a
safe that was left open: whoever does it gets an open safe for longer, not a way in. If that should ask too, it is one more field in `setClosing`, only for loosening.

### 7.2 One proof for a few minutes: no; for one assistant: yes

**Not for a time.** An open safe left on the screen lets whoever sits down read it now. A change of how it opens is worse: it lets them in tomorrow,
and into every copy. If a proof served for five minutes for anything, the five minutes after the owner changed something would be when nobody is asked.

**For one assistant, yes (W4),** because the steps are one errand of the same person, seconds apart:

- `lord-vault` keeps the safe's inner key between the steps, in its locked memory, for that file and that assistant. Nothing goes to JavaScript.
- It serves only for what the assistant said at its start: no other way, no other safe.
- It goes at the end, on Cancel, when the window or the safe closes, on lock, sleep or a change of user, and after 5 minutes.
- **The step that takes something off always asks again, with the new way.** It is the test that it works, and it also means that a kept proof alone
  never closes the owner out.
- What it adds to what there is: for a closed safe, its key is in memory up to 5 minutes. For an open one the kernel has it already. It is the process that
  keeps an unlocked vault's key the same way.

**Without W4** everything works, with one confirmation for each call, as today: in 5.1, step 1 is asked for again in step 3.

## 8. The other sections

**Cuándo se cierra.** Today's four, and *Al sacar la llave de seguridad* (W9, section 8.1): only the key that opened it. If something is using the safe it stays
open and says so, like the others.

**Archivo y espacio.** The bar of today. The name and the place, renamed and moved with Files' own code, so that undo, the list and its rules follow. A place where
a safe can't be is refused with its reason (`placeFor`). *Achicar…* (#633) and *Agrandar…* (W8).

**Copias y mantenimiento.**

- Whether Backups copies it, its last copy, how many there are, and that it is copied while it is closed. The calls exist (`sdk/backup.js`): `config()` has what is left out, `list()` the
  dates, and `ls()` the safe's folder in each backup, which is only names, sizes and dates. **With encrypted backups that are locked it can't count them**, and says *no se puede saber:
  tus copias están bloqueadas*, and where to open them.
- **With several jobs and places, all of them are looked at** (`copiesOf` in `safesettingsmodel.js`). *No está en tus últimas copias* is said only when every place that should have it was read: one that is
  locked, damaged, away, made with other keys or that couldn't be read is said as what it is, and never as "it isn't there". The same when Backups' own list of jobs couldn't be read whole. The newest copy, wherever it is, is the one that counts.
- *Revisarla…*: today a safe is checked each time it opens. This would do it when asked, writing nothing (W7), and look at both copies of its header.
- *Rescatar sus archivos…* (#633), only when a check couldn't repair it.
- *Pasar todo a una caja fuerte nueva…* (U5): what to do after a loss.
- *Destruir…* (`feat/safe-destroy`), last, in a card of its own.

### 8.1 When the key is taken out

It is wanted, as long as LordOS asks. So *Al sacar la llave de seguridad* has three choices for each safe: **Preguntarme** (at first), **Cerrarla** and **No hacer nada**. It is about a safe that was opened
with a key; one opened with its password or its recovery key isn't touched.

- **The question** is a small notice, which doesn't take the keyboard: *Sacaste la llave*, *¿Cerrar la caja fuerte "Papeles"?*, with **Cerrar**, *Dejarla abierta* and *Hacer siempre lo mismo con esta caja*, which writes the choice. With
  several safes opened by that key it is one notice, with how many. It is shown under Do Not Disturb too, and isn't kept in the history, where it couldn't be answered.
- **Nobody answers in 30 seconds: it closes.** Whoever walked away with the key is who this is for. The seconds are on the notice; `lord-server` counts them, so it closes also if the desktop ends in the middle.
- **Never by force.** With a file of its own open it stays open, and it says which app has it, as when it closes for any other reason.
- **The key is back** in the same USB port before that: the notice goes and nothing is done. In another port, or with another model, it can't be known that it is the same one, and the time goes on.
- It isn't believed until it has been gone for 2 seconds: a sleep, or a USB hub that lets go for a moment, isn't somebody taking it out.
- **On a locked screen nothing is asked:** *Preguntarme* closes it, with the same rule about open files.
- Not while the safe is being opened, nor in the middle of a change, which may ask for another key.
- **Only the person at this computer answers:** an AI agent is refused, and from a remote desktop the notice says so and has no buttons. Unanswered, it closes.

`lord-server`'s part is `key` in `setClosing`, `keepOpen`, and the events `keyout` and `keyback` (`sdk/safenative.js`). Until it has them, the choice isn't shown.

## 9. What else a person may expect

From what VeraCrypt, macOS's disk images, BitLocker and 1Password offer. Ideas only: nothing of theirs was read or copied.

**Today** (it exists; the window only gives it a place)

| | |
|---|---|
| Add and remove passwords and keys; replace the recovery key | |
| Four moments when it closes | |
| Space used and maximum; show it in its folder | |
| Keep its password in Passwords, only while making it | |
| Make it smaller; rescue a damaged one | #633, not released |
| Destroy it | approved, not merged |

**Small** (the SDK and the texts; no new call)

| | |
|---|---|
| The window, its entry and the **i** | |
| What is needed to open it, in three of its four choices, and going from one to another with the calls there are | one confirmation for each call |
| A key's or a password's name **when it is added**, and its date | `addWay` takes the name already |
| Change the password: the one of now, the new one twice, and once more as its test | in one sheet, two calls |
| Why something can't be removed, before it is tried | |
| *Pedir también su PIN…*, by unplugging the key and plugging it in again, or with the recovery key | without the notice, which is W5. **To test:** read only; nothing in our request tells the key to refuse a second time |
| Rename and move it from here | `fs.rename`, `safeMoved` |
| Its last copy, how many there are, and that the older ones open with the old way | with `backup.list()` and `ls()`. Not while encrypted backups are locked; the job's name, with `feat/backup-jobs` |
| Close every open safe at once, from Files' menu | |
| Say which key a safe wants while opening: *Llave de casa* | from the names |

**Needs approval:** section 11.

**Thought of and left out**

| | Why |
|---|---|
| A hint for the password | It is in the clear in the file, and helps whoever steals it more than its owner. The recovery key is for that |
| Opening by itself at sign-in | A safe never opens by itself: approved that way |
| A copy of the header apart (VeraCrypt has it) | It opens with the old ways for ever, and defeats *Quitar*. There are two copies inside, and a backup of the file |
| A limit of wrong passwords | Nobody can put one on a file that can be copied. What helps is a long password, or a key |
| Key files, hidden volumes, another cipher | More ways to be wrong, for few people |
| Resetting a security key | It ends that key's other accounts, all of them |
| Turning the encryption off | It is copying the files out and destroying it: the window doesn't pretend that it is a switch |
| Opening by phone, fingerprint or NFC | The FIDO2 client doesn't ask for them |

### 9.1 The security key in a sheet

The first person who used a key with a PIN was left in doubt: the field was always there, with *si tiene*, so it read as optional, and nothing said whether that key needed it. Wherever a safe asks for a
key (the sheet that makes one, the one that opens it and this window), it looks first at the key that is plugged in:

| The key | Making a way | Opening |
|---|---|---|
| None | *Enchufá tu llave de seguridad*, and the button waits | the same |
| It has a PIN | *Llave conectada*, the field, what that PIN is, and the button waits for it | the field only if **the way** needs it (`pin`): one that was added without a PIN asks for the touch alone |
| It has none | *Llave conectada, sin PIN*, what that means, **Ponerle un PIN** (recommended) and *Seguir sin PIN*: one of the two is chosen | the touch alone |
| It is the one that was just used to confirm | *Enchufá la otra llave* | |
| It can't have one (`canPin: false`) | as without a PIN, with no *Ponerle un PIN*; where a PIN is needed, that its model doesn't allow it | the touch alone |
| Several, or not known | the field with *si tiene*, as in 0.8.10.5 | the same, unless no way needs a PIN |

- **It isn't watched by the clock.** It is asked when a key is wanted in an open sheet, and again when `lord-server` says that one was plugged in or taken out (`'keys'`). Never while the key is at work.
- **A wrong PIN** says how many tries are left and, from three, what happens when they run out. After three in a row the key has to be taken out and plugged in again: that is said, with no number.
- **The PIN is the key's own.** Giving it one says that every site and program that asks for that key's PIN will ask for this one. The key's name is its product's, never its serial number.
- It says nothing to a program, an agent or a remote viewer: for them `keyState` is refused, and the sheet is the one of 0.8.10.5.
- One component, `sdk/securitykey.jsx`, with its texts as arguments, so that Passwords can use the same one ("the vault's password"). Its rules are `sdk/securitykeymodel.js`.

## 10. The same in a vault and in the backups

The same window, header, section, rows, sheets, words and rules of asking. **What is needed to open it** is what differs, because it comes from each format:

| | A safe | A vault of Passwords | An encrypted set of backups |
|---|---|---|---|
| Password | yes | yes, always there | yes, the only one today |
| Key alone | yes | **no** | with U4 |
| Either | yes | yes: *la contraseña o la llave* | with U4 |
| Both | yes (U1) | **no** | with U4 |
| Why | The file is LordOS's own to open; the recovery key opens it anywhere | A vault must open whole in KeePassXC and on a phone, always, and they only know the password. The window says so instead of leaving the choice out in silence | Nobody else reads them |
| Recovery key | yes | yes, in LordOS | **none today**: a lost password loses the backups. With the key set of U4 |
| Changing the password | instant; the inner key stays | the file is saved again with another key | from the change on. The backups of before keep theirs for ever |
| An old copy and an old password | opens today's file too | opens what there was that day | opens those backups |
| Asked for when | opening it | unlocking, every few minutes | only to look inside and restore; **never to make a backup** |
| *Cuándo se cierra* | yes | *Cuándo se bloquea* | no: *Cuándo se copia* |
| Who draws it | the desktop | Passwords, isolated | Backups |
| A key with a PIN set later | the way has to be added again | the same (the block of ways notes the PIN too) | the same |

A key is one thing and is added in each place apart. The window says it, and offers nothing that changes them all: a lost key has to be taken off from
each, and a list of where a key is used would be a map for whoever finds it.

**For Passwords**, V1 to V6 stand: each vault has its own window, and this changes only its order and words. **Note:** `UNLOCK-METHODS.md` 6.2 still has "key only"
and "both" for vaults. This document follows the later rule (compatible, always); that file has to be put right.

## 11. Approvals this needs

**Approved (2026-12-28), for safes:** U1, W1 to W7, W9, W10, U3 and U5. **Not:** W8. Destroying was approved on 2026-12-27.

| | What | The reason, in one line | Exactly | Without it |
|---|---|---|---|---|
| **W1** | The window may know more about each way in | So that it says the truth: which key asks for its PIN, when each was last used, and never one key's name on another | `info`'s answer, and lord-vault's to lord-server, say for each way: PIN or not, the combined kind, a short mark of that slot. Opening says which way opened. `safes.json` keeps the mark and the last use | No PIN on the row, no "last used", and names that can be wrong after a change on another computer |
| **W2** | Rename a key or a password | So that you can call it "Llave de casa" later, and not only on the day you add it | One more call of `lord.safe`, person only. It writes `safes.json`, never the safe | A name only when it is added |
| **W3** | Check the recovery key | To know today, and not the day you need it, that the one on your paper works | One more call and request: lord-vault tries one way (this one, or the new one in an assistant), forgets it, and answers yes or no. Nothing is written | *Reemplazar…*, or trying to open the safe with it |
| **W4** | One confirmation for each change | So that you prove it is yours once for each change, and not once for each step | lord-vault keeps the safe's key for one assistant, 5 minutes at most (7.2). One request that adds and takes off in one write | One confirmation for each step |
| **W5** | *Pedir también su PIN* with the key that is plugged in, and the notice | To put the PIN right with your only key, without unplugging it | lord-vault may use the key that has just confirmed as the one to add; and says, when a key was used, that it has a PIN now, and how many tries of it are left | Unplug it and plug it in, or use the recovery key; and no notice |
| **W6** | Keep the password in Passwords whenever you like | So that it can be kept or taken out later, and is updated when you change it | lord-vault makes, updates or deletes the safe's own item, by its id, with the vault unlocked | It is kept only while making the safe, and goes stale in silence |
| **W7** | Check a safe when you ask | To find a damaged safe before it is needed, without changing anything in it | `safe-open`'s read-only word, approved only to compare a smaller copy, used also for this; `e2fsck -n` | It is checked each time it opens |
| **W8** | Make a safe bigger than its maximum | So that a safe that got short doesn't mean making another and moving everything | lord-vault writes a new maximum in the header. It changes G1's "the maximum chosen when it was made". **To test first:** ext4 keeps room for its first maximum only | A new, larger one |
| **W9** | Close when the key is taken out | So that taking your key with you leaves the safe closed | One more choice in `setClosing`; ask, close or nothing (8.1). lord-server looks at whether that key's device is still there. Never which other keys there are | One of the other four |
| **W10** | Set or change a key's PIN | So that you don't need another program to protect the key | `fido_set_pin` exists and only tests use it. A sheet of its own, that says it is the key's PIN **in every site and program**. Never a reset. `UNLOCK-METHODS.md` says today that LordOS doesn't do it | The maker's program, or a browser's settings |
| **U3** | Change the password without the spare key | So that the key you keep somewhere else goes on working | `UNLOCK-METHODS.md` 5.2 | The spare is added again |
| **U5** | Move everything to a new safe | So that a lost key or a known password, with an old copy, no longer opens what you have now | `UNLOCK-METHODS.md` 8 | Only the warning |

**Suggested order:** W1, W2, W3 and W6 first: they are small, and correct what is wrong today. Then W4 with U1, and W5. W9 when wanted. W7, W8, W10 and U5 each on its own.

**Not needed:** a new root action (W7 gives one more use to a word of `safe-open`), a helper, a system call, a permission of the sandbox, a broker verb, a library, a package, the network.

## 12. Stages

| | What | It is done when |
|---|---|---|
| **1** | The kit in the SDK; the window with what there is; password, key and either; names when adding; the guided changes with today's calls | Machines looks the same, pixel for pixel, before and after. Every row of 5.2 that says "today's calls" is done from the window with the real `lord-vault` and the software key |
| **2** | W1, W2, W3, W6 | a safe changed on another computer never shows a wrong name |
| **3** | U1 with W4 and W5: both together, the PIN | 5.1 cut at every write; two real keys, one with a PIN and one without |
| **4** | *Copias y mantenimiento* with destroy and #633, as they are merged; W9 | |
| **5** | The same order and words in Passwords, and in Backups with U4 | |
| Later | W7, W8, W10, U5 | |

Each: every language, the Help page, `CHANGELOG`, the paper and the site, the person's rules for Hands, and a security review of its own.

## 13. Tests

- **Model** (`tests/safe_model_test.mjs`): the choice read from every mix of ways, also an unfinished one; what each change adds and removes, and in which order; **for
  all of them, at every step, at least one way besides the recovery key**; why something can't be removed.
- **With the real `lord-vault` and the software key** (`tests/safe_e2e.sh`, `build/safe-srv-test`): each row of 5.2, reopened with the new way and refused with the old one; a
  cut at each write; a disk that fails once; the assistant left at each step; the 5 minutes, the lock and a sleep in the middle; two windows on the same safe.
- **PIN:** the software key added without one, the PIN set after, opened with a touch, the notice, added again, refused without the PIN. Then with a real key.
- **Names:** a slot changed by `cryptsetup` for another; a safe never seen here.
- **Hands:** each new call refused to an agent at every level (`build/hands-test`, `tests/hands_deny_test.mjs`).
- **Never seen:** `tests/safe_marker_e2e.sh` with a key's name and the new texts: nothing in a log.
- **Pictures:** the scene of the mock-ups over the real window, in Spanish, English, German and Arabic, dark and light, wide and narrow. It measures that every text is
  whole and that none is over another.

## 14. The pictures

`/mnt/HD08TB/lordos-mockups/safe-settings-20261228/`, on the branch `mock/safe-settings` (not for merging): the real theme, controls and Files, over the safes' stand-in,
which encrypts nothing. Every name, date and number is made up. Off screen, Spanish, light and dark. Rows for what isn't approved are drawn as if they were.

| | | Needs |
|---|---|---|
| 01 | The menu and the **i** in Files | |
| 02 | The first section, as the maintainer has it: one key | W1, W3 |
| 03 | Choosing *Las dos juntas* | U1 |
| 04 | The five steps | U1, W3, W4 |
| 05 | One key: its name, its PIN, and why it can't be removed | W1, W2 |
| 06 | The notice: the key has a PIN, and this safe doesn't ask for it | W1, W5 |
| 07 | Afterwards, with both, and two keys | U1, W1, W6 |
| 08 | *Pedir también su PIN* | W5 |
| 09 | Changing the password, with both | U1, W4 |
| 10 | Checking the recovery key | W3 |
| 11 | When it closes | W9, for one of its rows |
| 12 | File and space, with the safe open | W8, for *Agrandar…* |
| 13 | Copies and maintenance, with the safe closed | W7, U5 |
| 14 | A vault and a set of backups, side by side | U4, for the backups': today they have the password only, and no recovery key |
| 15 | A narrow window | |

## 15. Not verified

- Nothing here was built or measured, and nobody but us has seen the pictures.
- **What a real key does after a PIN is set on it.** Read in our code and in the standard; the software key only.
- What happens to a safe that opens with a touch alone if its owner turns on, in the key, *always ask for the PIN*, which some keys have. It could stop opening it. **To test**, and before
  W10, because it decides what the sheet may offer.
- That unplugging and plugging the same key works in the middle of *Agregar una llave*, and that a real key accepts to be added twice to the same safe (Read: our request has no list of
  keys to refuse).
- That making a safe bigger than its first maximum is possible with ext4 (W8).
- What a released LordOS does with the combined way: `UNLOCK-METHODS.md` 13.
- Whether four choices are clear. If they aren't, "either" is the one to fold under "password" or "key" as *"y también…"*.

## 16. As built

| Piece | Where |
|---|---|
| The rules: what a safe needs, what each change adds and takes off and in which order, what a power cut leaves, what confirms each step | `sdk/safesettingsmodel.js` (`tests/safe_settings_model_test.mjs`) |
| The calls, with the optional ones; which this `lord-server` has | `sdk/safenative.js` (`safeCan`) |
| Asking, who may, opening the window | `sdk/safe.js` (`openSafeSettings`, `safeChangeable`, `CHANGES`) |
| The window | `apps/safe-settings/`: `index.jsx`, a file for each section, `guided.jsx` and `checks.jsx` for what needs the optional calls, `assistant.jsx` and `sheets.jsx` for without them |
| The look | `sdk/settingskit.jsx`, which Machines uses too |
| Its glyphs | `assets/safes/symbols/`, drawn for LordOS |
| The recovery key's pieces | `sdk/recoverykey.jsx` |
| The security key in a sheet (9.1) | `sdk/securitykey.jsx`, `sdk/securitykeymodel.js` (`tests/securitykey_model_test.mjs`) |

- **Two paths.** Without `begin`, each request takes its own confirmation, and the choice *Las dos juntas* isn't there. With it, one confirmation serves for the whole change, 5 minutes at most; only
  its last minute is said. Closing the sheet or the window in the middle takes off what the change had added, also when the request was still on its way: then its answer is waited for. From a remote desktop
  nothing can be taken off, so it is done when the person is alone at this computer again, while the change lasts.
- **A change left in the middle says what opens the safe at that moment**, by name, and what no longer does. It is drawn from the list as it is, not from what the assistant meant to do: without the optional calls
  something of before may have gone already. A key that opens only together with the password is called so. Two ways with the same name are told apart by their date. When the window has gone, a notice says it.
- **Whose window it is.** The window belongs to the safe with that LUKS uuid (`info`'s `uuid`), not to a path or a name. When a file or a folder above it is renamed or moved, it goes with it only if the file that is
  there now has the same uuid, and only for moves made while it is open: *Papers* renamed *Old papers*, and a new *Papers* made after, are two safes. If the file goes, or another safe is in its place, what was read
  last stays, with why and **Try Again**, and nothing in the window acts on that file: a sheet that was open closes when it is another safe. The person asking for it again at that path opens the safe that is there.
- **A change that wasn't finished is said once,** with what opens the safe now and, where the safe already needs both together, *Terminar* and *Deshacer*.
- **Which key is which.** A key added without a name gets its model's, and *(2)*, *(3)* when that name is taken (`safeconf_newname`). Two that are called the same show the day they were added after the name, and the time if it
  was the same day. While a change to "both together" isn't finished, a key is there in two ways with the same name: it is shown as one, that *todavía la abre sola*. With a third of that name, which goes with which isn't known, and
  each one is shown. *Conectada ahora* needs `keyState`'s `mine`, which is optional: without it, nothing is said.
- **What an agent does elsewhere doesn't touch it:** a read that is refused because an agent's input was being handled is made again a moment later, and the sheet that is open stays as it was.
- **Changing a password for the same one changes nothing:** it is said, and nothing is asked of the safe.
- **A recovery key made in a change that is then cancelled opens nothing.** The window says so, or the person would keep a paper that is no use.
- **What `lord-server` can't be sure of is said.** A way that needs both and that another program may have changed (`unverified`) isn't counted as one: the window names its key, to set it up again or take it off. The same for a password that another
  program may have changed, which can only be taken off.
  A safe that needed both and no longer does, without a change made at this computer (`neededBoth`), says so at the top.
- **Only at this computer.** While somebody is at the remote desktop or the session is shared, the window opens, says why and lets nothing of sections 4 and 5, nor the closing rules, be
  changed. Opening, closing and using a safe stay as they were. This is refused in the desktop's code; `lord-server` refuses it too from the version that has the optional calls.
- **Its file** is renamed and moved with Files' code, never over another one. After a rename, Passwords still opens the safe but its own list doesn't find the item by the row (section 2.5).
- A theme that draws its own Files (Luna) has neither the sidebar's menu nor the **i**: the menu of the safe's file opens the window.
- *Achicar…* is there only where safes grow (`safesGrow`), and *Destruir…* isn't there yet.

**Checked over a stand-in that encrypts nothing** (`tests/app_scene_headless.sh safe_settings_scene`): every change made from the window with the calls of 0.8.10.5, and with the optional ones
(`SAFE_CALLS=next`), each change refused to a remote viewer and to an AI agent, and every text whole. `SAFE_CALLS=keys` goes through every state of 9.1. **Not checked:** the optional calls with the real `lord-server`, which is being written, and a
real security key.
