// safenative.js — the native calls of safes, in one place and with no import (docs/ENCRYPTED-DISKS.md part A). This file
// is the whole contract of `lord.safe`, written in server/src/ui/js_safe.c and
// js_brokersafe.c (AGENTS.md, 2026-12-23: S1 to S5). Without it safesAvailable() is false and nothing of safes
// shows anywhere: no menu row, no icon, no text. The rules are safemodel.js's; the sheets safesheets.jsx.
//
// ---- the natives (CALLS below, checked by server/tests/safe_native_test.mjs) ----
//
// `lord.safe` lives in the desktop's own context only: never in an isolated app, never through the broker, and out of a
// community theme's `lord`. path: a .safe file of the person's. json: a string, one JSON object with the members listed
// and no other. fields: { member: handle }, secret fields' handles (docs/TEXT-INPUT-SECRET.md): lord-server reads the
// text from them in C and wipes them whatever it answers. No call takes, and none returns, a password or a PIN: a string
// in a field's place is refused here, before the native (secretsOf). The recovery key is the one secret that is ever
// given back: it is made to be shown, once, by `create` and `newRecovery`.
//
//   list()                        → [{ path, mount, readOnly }]   the open safes of this session, at most 8
//   wasOpen()                     → bool: has a safe been open in this session, closed since or not?
//   outside(path)                 → bool: is this path there now, on a disk of this computer, and not in a safe? What isn't known
//                                       to be isn't written down once one has been open (insafe.js)
//   mountOf(path)                 → the folder of the open safe it is in, by any link; '' none. What is taken out of a file to be looked at
//                                       goes there (apps/files/archive.js)
//   seen(archive, name)           → the folder for that, checked and made; '' it can't be: a link was left with its name, its disk is full
//   info(path)                    → id; done: { ways: [{ id, kind: 'password' | 'key' | 'recovery', label, added }],
//                                       uuid (LUKS's own, of this file: a copy of it has the same), size, used, kept (Passwords has its password),
//                                       closing: { sleep, lock, idle } }
//   create(path, json, fields)    → id; json { size, password, key, keep }; fields password, repeat, pin
//                                       done: { recovery, mount }: made, and open
//   open(path, json, fields)      → id; json { way: 'password' | 'key' | 'recovery' | 'passwords' }; fields password,
//                                       recovery, pin; done: { mount, readOnly }
//   close(path)                   → id; done: { spare }: how much free space stays in its file, for one that grows; error 'busy' carries by: [{ app, file }]. Never forced
//   cancel(id)                    → bool; stops waiting for a security key, or for a password being tried, or a rescue, which keeps what had come out. Of a
//                                       create or a newRecovery that was answered: the person has written the recovery key down, and lord-server forgets it
//                                       (not with an AI agent at it: then the key stays)
//   cancelRescue(id)              → bool; the person pressed Cancel: it is stopped, and what had come out is deleted
//   addWay(path, json, fields)    → id; json { kind: 'password' | 'key', label, proof }; fields password, repeat, pin
//                                       and the proof's; done: { ways }
//   removeWay(path, json, fields) → id; json { id, proof }; the proof's fields; done: { ways }
//   newRecovery(path, json, fields) → id; json { proof }; the proof's fields; done: { recovery }: the old one stops working
//   rescue(path, json, fields)    → id; json { way, to, cloud, unknown }: the files of a closed safe that a check couldn't repair (`check` was open's answer), copied to `to`, a new folder. It is never
//                                       opened. 'progress' { part: 'rescue', done }; done: { path, files, unread, bytes, how: 'all' | 'stopped' | 'space' | 'much' | 'died' }. error 'cloud': `to`
//                                       isn't only on this computer, and cloud wasn't said; 'share-unknown': it can't be known whether it is shared on the network, and unknown wasn't said;
//                                       'shared': it is; 'norescue': nothing could be read. cancelRescue deletes what it had copied; any other end keeps it (how), and it is in rescued() until it is
//                                       deleted or kept
//   rescued()                     → [{ path, name }]: folders with what came out of damaged safes, not encrypted, that the person hasn't said what to do with
//   dropRescued(path)             → id; deletes one of those, and only while it is still the folder that was made
//   keepRescued(path)             the person has seen it, and it stays
//   shrink(path, json, fields)    → id; json { way, to }: way and fields as open's, of a closed safe. Makes the new file `to` beside it, a safe with the same
//                                       ways and everything in this one, as long as what it holds, and compares every file; this one is only read.
//                                       done: { path, size, was, files }. Meanwhile 'progress' { part: 'copy' | 'compare', done, total } (bytes).
//                                       cancel(id) stops it, also in the middle, and nothing of the new one is left
//
// Optional: without one of these, what needs it isn't shown (safeCan). What each is for: docs/SAFE-SETTINGS.md
//   info's ways may say more: used, pin (its PIN is needed), hasPin, back, unverified (a 'both' that LordOS didn't make as it is now: it isn't one to count on). And info itself: neededBoth, it
//                                       needed the password and a key together, and no longer does, without a change made at this computer
//   begin(path, json, fields)     → id; json { goal: 'password' | 'key' | 'either' | 'both' | 'newpassword' | 'pin', id, proof }: one change of how it opens, confirmed once.
//                                       done: { change, ways, goes: [ids], bring: [ids], before: [ids], until }. bring: keys that have to be there once, or they stop opening it;
//                                       before: what a change that was cut had added; until: ms, 5 minutes at most. It ends one that was going on, and leaves what that one added
//   step(path, json, fields)      → id; json { change, kind: 'password' | 'key' | 'both' | 'recovery', label }: one new way, tried. done: { ways, made: [ids], bring: [ids], recovery, noPin }
//   finish(path, json, fields)    → id; json { change, proof, keep, drop: [ids] }: confirmed again, with what is new; then all that goes leaves in one write. done: { ways, kept }.
//                                       drop: the keys still in `bring`, which stop opening it: without all of them it answers 'bring-key'
//   undo(path, json)              → id; json { change }: what it added is taken off, and what `before` says. done: { ways, recovery: 'same' | 'before' }: 'before', the new recovery key it had made opens nothing
//   rename(path, json)            → bool; json { id, label }
//   tryWay(path, json, fields)    → id; json { way }: does it open it? Nothing is written in the safe
//   keep(path, json, fields)      → id; json { way: 'password' | 'both' }: its password goes to Passwords, tried first   forget(path) → id: it is taken out of there
//   check(path, json, fields)     → id; json { way }: a closed one is looked at, read only. done: { ok, header: 'both' | 'one' }
//   keyState(path)                → id; the security keys that are plugged in, at once: done { keys: 0 }, { keys: 2… }, or { keys: 1, name, pin, tries, min, always } with only one. name: the
//                                       product's, never a serial number. No touch, and no try is spent. With the path of a safe it may say mine: [ids], the
//                                       ways of it that are that key's, as the key says without its PIN; never one that needs more. path '': no safe. Only this computer's own person: else 'afar', as every optional call
//   keyPin(json, fields)          → id; json {}: gives that key its PIN, or another one. done: { tries }
//   renew(path, json, fields)     → id; json { way, to, password, key, both, keep }: everything goes to a new safe. 'progress' as shrink; done: { path, recovery, files }
//   setClosing(path, json)        → bool; json { sleep, lock, idle, key }: kept by lord-server for this safe, out of
//                                       lord.fs's reach (fsops_protected). key: 'ask' | 'close' | 'stay', when the security key that opened it is taken out; info says it only where that is known
//   keepOpen(path)                → bool; optional: "leave it open", after 'keyout'. Not asked, or refused: it closes
//
// proof: one of the ways that stays ('password', 'key', 'recovery'), with its field proofPassword, proofRecovery or
// proofPin ('both', the password and the key together, takes proofPassword and proofPin): the volume key of an open safe is only in the kernel, so changing how one opens needs a slot opened again.
//
// left: also in what addWay, removeWay and newRecovery answer, only when the disk failed in the middle (safemodel.js leftOf). 'data': what
// was taken away no longer opens the safe, but its old area isn't cleared. 'old' (newRecovery): the old key may still open it. 'unsure':
// whether the change is in the file isn't known; newRecovery's old key opens it, and the new one may. Any other word is taken for that.
// The error 'unsure' is the same with nothing to show, also when no answer came. Any other error of these three: nothing changed.
// one: true in what create, open and those three answer when the disk took only one of the two copies of the safe's header: it is done, and the
// disk is failing. path: whose answer it is, in all of these, and in the error 'unsure'.
//
// A change of style ends this JavaScript, whatever is on screen. lord-server keeps each answer with a recovery key until cancel(id) says that
// it is noted, in memory only, and tells it again, as 'done' with the same id, to the desktop that starts then: an id it never got.
//
// id: a number over 0 (0: refused before it began). What happens arrives as globalThis.__lordSafe(id, what, json):
//   'insert'   no security key yet: waiting for one        'touch'   it waits for a finger
//   'work'     touched, or being tried or checked          'done'    json: the answer above
//   'progress' of shrink, above
//   'error'    json { code, by }: a code of safemodel.js ERRORS or SILENT
// and, with id 0, what happened by itself:
//   'opened' { path, mount }   'closed' { path, why }   'left' { path, why, by }: it had to close (why: safemodel.js
//   CLOSE_EVENTS; 'gone': its disk was pulled out) but something is using it, so it stays open
//   'unnoted' { path }   its recovery key was changed, or was going to be, and that session ended before cancel(id) said that it is noted: at
//   each start, and when it opens, until another one is
//   'low' { path, left }   the disk that holds an open safe's file has under 2 GB left
//   'waiting' { path }     that disk is about to fill: who writes in the safe waits. lord.fs answers `fs.waiting` there meanwhile
//   'growing' { path }     its file is being made longer: who writes in it waits, and lord.fs's synchronous calls answer `fs.growing`   'grown' { path }   they go on
//   'keys' {}              a security key was plugged in or taken out (only with keyState)
//   'keyout' { paths, left }   the key that opened those was taken out 2 s ago, and they are set to 'ask': lord-server closes them in `left` ms ('closed' or 'left', why: 'key') unless each is
//                          kept open. It is told again to a desktop that starts meanwhile   'keyback' { paths }   it is back where it was: nothing is done
//   'broken' { path }      the disk that holds it turned read-only (errors): it can't get any larger. Once
//   'nolimit' { path }     it opened on a stick and this kernel is too old to hold back who writes: a large copy may stop with "no space". As it opens
//   'goes' { path }        there is room again, and they went on
//
// Hands: create, open, close, addWay, removeWay, newRecovery, shrink, rescue, cancelRescue, dropRescued, keepRescued and setClosing, and every optional one, are the person's only: they belong on
// hands_native_guard's refused list and refuse again in the native while an agent's input is delivered (docs/HANDS.md).
// This side refuses them too, before asking (mine). list and info say nothing a listing of the folder and of /media doesn't,
// but info reads a header: refused as well.
//
// ---- the Passwords app ----
// Passwords is an isolated app. It lists the safes and asks for New, Open, Close, Ways to open and When it closes; the
// DESKTOP draws the sheet (safesheets.jsx SafePrompt) and does the work, so no password, no recovery key and no security
// key of a safe goes through the app (AGENTS.md S5: "the desktop's own safe prompt … No app gets the device"). Two calls
// cross the broker (APP_CALLS), for the `passwords` system app only, and nothing above does:
//
//   lord.safe.rows()              → a string, the JSON list the desktop last published: [{ path, name, where, state, used, max, free }]
//                                   (where: the folder as shown, "~/Documents"; state: safemodel.js STATES; used, max and free: bytes,
//                                   safemodel.js spaceOf's, when they are known. Numbers only, never anything from inside)
//   lord.safe.ask(kind, path)     → bool: the desktop was asked. kind: 'new' (path ''), 'open', 'close', 'show', 'ways' or
//                                   'closing'; path: one of rows(). Person-only: refused while an agent owns the input, and a
//                                   path that isn't in the list is refused by the desktop again (askSafe)
//   globalThis.__lordSafeRows(json)    in the app: the list changed
//
// and on the desktop's side of lord.safe: publish(json) → bool, the list for the app; lord-server hands an app's request on
// as globalThis.__lordSafeAsk(kind, path).
//
// A password kept in Passwords is an item of the category `safe` that only lord-vault makes, inside `create` with keep:
// title the safe's name, sub the file's path, fields password and safe_file. It is Passwords' like any other item after
// that: seen, copied and deleted there. `open` with way 'passwords' has lord-vault read it for itself.

// name → the members its json may have and the fields it may be given; 'sync' answers at once
const PROOF = ['proofPassword', 'proofRecovery', 'proofPin'];
export const CALLS = Object.freeze({
  list: { sync: true },
  wasOpen: { sync: true },
  outside: { sync: true },
  mountOf: { sync: true },
  seen: { sync: true },
  info: { path: true },
  create: { path: true, json: ['size', 'password', 'key', 'both', 'keep'], fields: ['password', 'repeat', 'pin'], person: true },
  open: { path: true, json: ['way'], fields: ['password', 'recovery', 'pin'], person: true },
  close: { path: true, person: true },
  cancel: { sync: true },
  cancelRescue: { sync: true, person: true },
  addWay: { path: true, json: ['kind', 'label', 'proof'], fields: ['password', 'repeat', 'pin', ...PROOF], person: true },
  removeWay: { path: true, json: ['id', 'proof'], fields: PROOF, person: true },
  newRecovery: { path: true, json: ['proof'], fields: PROOF, person: true },
  rescued: { sync: true },
  dropRescued: { path: true, person: true },
  keepRescued: { path: true, sync: true, person: true },
  shrink: { path: true, json: ['way', 'to'], fields: ['password', 'recovery', 'pin'], person: true },
  rescue: { path: true, json: ['way', 'to', 'cloud', 'unknown'], fields: ['password', 'recovery', 'pin'], person: true },
  keepOpen: { optional: true, path: true, sync: true, person: true },
  setClosing: { path: true, sync: true, json: ['sleep', 'lock', 'idle', 'key'], person: true },
  begin: { optional: true, path: true, json: ['goal', 'id', 'proof'], fields: PROOF, person: true },
  step: { optional: true, path: true, json: ['change', 'kind', 'label'], fields: ['password', 'repeat', 'pin'], person: true },
  finish: { optional: true, path: true, json: ['change', 'proof', 'keep', 'drop'], fields: PROOF, person: true },
  undo: { optional: true, path: true, json: ['change'], person: true },
  rename: { optional: true, path: true, sync: true, json: ['id', 'label'], person: true },
  tryWay: { optional: true, path: true, json: ['way'], fields: ['password', 'recovery', 'pin'], person: true },
  keep: { optional: true, path: true, json: ['way'], fields: ['password', 'pin'], person: true },
  forget: { optional: true, path: true, person: true },
  check: { optional: true, path: true, json: ['way'], fields: ['password', 'recovery', 'pin'], person: true },
  keyState: { path: true, optional: true, person: true },
  keyPin: { optional: true, json: [], fields: ['pin', 'newPin', 'repeat'], person: true },
  renew: { optional: true, path: true, json: ['way', 'to', 'password', 'key', 'both', 'keep'], fields: ['password', 'recovery', 'pin', 'newPassword', 'repeat', 'newPin'], person: true },
  publish: { sync: true },
});
export const APP_CALLS = Object.freeze(['rows', 'ask']);
export const ASKS = Object.freeze(['new', 'open', 'close', 'show', 'ways', 'closing']);

// the desktop's lord.safe, whole; null when any call is missing, and in an isolated app
export const safeApi = () => {
  if (typeof lord === 'undefined' || typeof lord.appId === 'string') return null;       // an isolated app has none
  const s = lord.safe;
  return s && Object.keys(CALLS).every((k) => CALLS[k].optional || typeof s[k] === 'function') ? s : null;
};
// one of the optional calls: what needs it isn't shown where this lord-server doesn't have it
export const safeCan = (name) => { try { return typeof safeApi()?.[name] === 'function'; } catch (e) { return false; } };
// does this lord-server make safes that grow, and smaller copies? (server/src/safe/safe.h SAFE_GROWS). Those that grow already open either way
export const safesGrow = () => { try { return safeApi()?.grows === true; } catch (e) { return false; } };
export const safesAvailable = () => { try { return !!safeApi(); } catch (e) { return false; } };

// the app's two calls, in its own process; null anywhere else
export const safeAppApi = () => {
  if (typeof lord === 'undefined' || lord.appId !== 'passwords') return null;
  return lord.safe && APP_CALLS.every((k) => typeof lord.safe[k] === 'function') ? lord.safe : null;
};
