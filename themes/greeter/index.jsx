// "greeter" theme: the LordOS login screen (docs/SESSIONS.md).
//
// It is not a theme you choose in Settings: lord-sessiond loads it with `lord-server --greeter`,
// as the system user lordos-greeter, without the administration helper. It shows the date,
// a big clock, the users and the password field. Everything that needs root (verifying the
// password, opening the session, rebooting, powering off) is requested with lord.greeter.send() and the answer
// arrives through __lordGreeter: this JS never sees /etc/shadow.
//
// The password is typed into a secret field when it can be (PasswordField, docs/TEXT-INPUT-SECRET.md): lord-server takes
// the keys itself and sends the login request from its own buffer (lord.greeter.login(user, handle)), so the password
// never is in this JavaScript. Without a keyboard of this computer, with the on-screen keyboard or with nobody at it,
// the field is an ordinary password field and the request goes as before ({t:'login', user, pass}).
//
// Requests: {t:'hello'} · {t:'login', user, pass} · {t:'power', a:'reboot'|'poweroff'|'suspend'} · {t:'bootTestCancel'}
// Notices:  {t:'hello', mode, user, last, host, layouts, variants, lang, users:[{name, full, color, image, admin, open}],
//            bootTest?:{k, n, in}} (a boot time test restarts in `in` seconds; a login cancels it)
//           (last: the user whose session was last shown on the monitor)
//           {t:'mode', mode:'login'|'lock'|'switch', user, dark, off, sleep, sleepLeft} · {t:'ok'} · {t:'fail', wait} · {t:'error'}
//           · {t:'busy'} (dark, off, sleep, sleepLeft: a locked session's idle state, see idleOnLock)
import { render, screen, mainBox, onScreenChange, addListener } from '@lordos/runtime';
import {
  View, Text, Image, PasswordField, usePassword, refreshPasswordKind, ThemeProvider, useStore, locale, t, formatDate, formatTime, setLanguage, languages, CORE_LANGUAGES, keyboard, settings, LordOSWordmark,
  lordosWallpapers, findWallpaper, wallpaperSrc, GREETER_WALLPAPER, fs, osk, oskState, startOsk, OskPanel, OskIcon, oskLift, motionCodecs, media, MediaView,
  regionOf, regionCountry, ScrollView, direction, takeTextFocus, keepTextFocus, releaseTextFocus, menuAction, stepIndex, edgeIndex, typeAhead, matchIndex,
  LanguagePicker, tOptional,
} from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { createElement } from 'react';
import { makeInbox } from './inbox.js';
import { loginLanguage, menuPick } from './language.js';
import { parentLanguage } from '../../sdk/langchain.js';
import { ROW_H, PAD, BORDER, ANCHOR_BOTTOM, listHeight, viewHeight, offsetToShow, openOffset, navItems, pageIndex, searchListHeight, searchPanelWidth } from './popup.js';

const send = (msg) => { try { return lord.greeter.send(JSON.stringify(msg)); } catch (e) { return false; } };

// A locked session no longer has the monitor, so its idle deadlines move here (docs/SETTINGS.md): the
// screen goes off after `off` seconds without input, and the computer sleeps when the session's time is up
// (`sleepLeft` seconds after the lock, then `sleep` after the last input; lord-sessiond suspends,
// sdk/hardware.jsx onIdle). Locked because the screen had turned off (`dark`): this screen stays off
// until a key, the mouse or the trackpad, or until the computer wakes from sleep (lord-server turns it on, #534).
// Any other showing has none.
function idleOnLock(m) {
  try {
    const lock = m.mode === 'lock';
    lord.display.setIdle(lock ? m.off || 0 : 0, 0, lock ? m.sleep || 0 : 0, lock ? m.sleepLeft || 0 : 0);
    if (lock && m.dark) lord.display.blank();
  } catch (e) { /* an older lord-server */ }
}

// idle state as the notice comes, even before the screen has mounted (themes/greeter/inbox.js, #172)
const inbox = makeInbox(idleOnLock);
globalThis.__lordGreeter = (json) => inbox.dispatch(json);

const PALETTE = [['#5b9cff', '#2f6fe0'], ['#f0915a', '#d0602b'], ['#4cc37a', '#269653'], ['#e0609d', '#b83574'],
  ['#a77bf3', '#7a4fd6'], ['#4cc4d3', '#2391a3'], ['#f2c14e', '#d0961d']];

// A looping video behind the clock, on the main display, when the file is there. It has no sound, and it only
// covers the wallpaper once it plays: no file, no helper or a crash leave the still image, with nothing on screen.
const LOGIN_PICKED = '/var/lib/lordos/wallpapers/login.mp4';      // chosen in Settings (wallpaper-login)
const LOGIN_BUILTIN = '/usr/share/backgrounds/lordos/motion/crown';
const LOGIN_STILL = '/var/lib/lordos/wallpapers/login-still';     // a still wallpaper's id (a built-in one, or cat:<id> from the catalog): no video at all
const loginStill = () => { try { return String(fs.read(LOGIN_STILL)).trim(); } catch (e) { return ''; } };
// A picture of the user's own, kept there by wallpaper-login-image; the greeter never sees a home.
function loginImage(still) {
  const m = /^image:([0-9a-f]{16})$/.exec(still);
  if (!m) return null;
  const file = `/var/lib/lordos/wallpapers/login-${m[1]}.jpg`;
  try { return fs.stat(file) ? file : null; } catch (e) { return null; }
}
const IDLE_MS = 300000;
function LoginVideo({ box, stop }) {
  const [id, setId] = useState(0);
  useEffect(() => {
    if (stop || settings.get().reduceMotion || !media.available()) return undefined;
    let cur = 0, off = null, polls = 0, timer = 0, idle = 0, paused = false, last = Date.now();
    const start = (codecs) => {
      const files = [LOGIN_PICKED, ...codecs.map((c) => `${LOGIN_BUILTIN}.${c}.mp4`)];
      for (const f of files) {
        try { cur = media.play('greeter', f, { loop: true, audio: 0, hwOnly: 1, appName: 'LordOS' }); } catch (e) { cur = 0; }
        if (cur) break;
      }
      if (!cur) return;
      off = media.on(cur, (type, d) => {
        if (type === 'state' && d.state === 'playing') setId(cur);
        else if (type === 'error' || type === 'closed') setId(0);
      });
      // nobody at the screen for five minutes: it stops decoding until someone is back
      idle = setInterval(() => {
        const away = Date.now() - last > IDLE_MS;
        if (away !== paused) { paused = away; media.control(cur, away ? 'pause' : 'play'); }
      }, 5000);
    };
    const poll = () => {
      let c = [];
      try { c = motionCodecs(lord.media.hwDecode(), lord.media.composition()); } catch (e) { c = []; }
      if (c.length) start(c);                // hardware only: otherwise the still image stays
      else if (++polls < 40) timer = setTimeout(poll, 250);
    };
    poll();
    const seen = () => { last = Date.now(); };
    const offs = ['pointerdown', 'pointermove', 'keydown'].map((e) => addListener(e, seen));
    return () => {
      clearTimeout(timer); clearInterval(idle); offs.forEach((x) => x && x());
      if (off) off();
      setId(0);
      if (cur) media.close(cur);
    };
  }, [stop]);
  if (!id) return null;
  return <MediaView media={id} style={{ position: 'absolute', left: box.left, top: box.top, width: box.width, height: box.height }} />;
}

function hash(s) { let h = 0; for (const c of s) h = (h * 31 + c.codePointAt(0)) >>> 0; return h; }

function initials(u) {
  const words = (u.full || u.name).trim().split(/\s+/).filter(Boolean);
  const s = words.length > 1 ? words[0][0] + words[1][0] : (words[0] || u.name).slice(0, 1);
  return s.toUpperCase();
}

function shade(hex, f) {
  const n = parseInt(hex.slice(1), 16);
  const c = (v) => Math.max(0, Math.min(255, Math.round(v * f)));
  return `#${[n >> 16, (n >> 8) & 255, n & 255].map((v) => c(v).toString(16).padStart(2, '0')).join('')}`;
}

function colors(u) { return u.color ? [u.color, shade(u.color, 0.78)] : PALETTE[hash(u.name) % PALETTE.length]; }

function Avatar({ user, size, dim, onClick }) {
  const [a, b] = colors(user);
  return (
    <View onClick={onClick} style={{
      width: size, height: size, borderRadius: size / 2, alignItems: 'center', justifyContent: 'center', overflow: 'hidden',
      background: `linear-gradient(170deg, ${a}, ${b})`, opacity: dim ? 0.82 : 1,
      border: `${size > 60 ? 2 : 1}px solid rgba(255,255,255,${size > 60 ? 0.35 : 0.25})`,
      boxShadow: size > 60 ? '0 10px 30px rgba(0,0,0,0.35)' : '0 3px 10px rgba(0,0,0,0.3)',
    }}>
      {user.image
        ? <Image src={`/var/lib/lordos/users/${user.name}.png`} style={{ width: size, height: size, objectFit: 'cover' }} />
        : <Text style={{ fontSize: Math.round(size * 0.4), fontWeight: 600, color: 'rgba(255,255,255,0.95)' }}>{initials(user)}</Text>}
    </View>
  );
}

// Drawn power icon (doesn't depend on the font having ⏻)
function PowerIcon({ color }) {
  return (
    <View style={{ width: 14, height: 14 }}>
      <View style={{ position: 'absolute', left: 0, top: 1, width: 14, height: 14, borderRadius: 7, border: `1.6px solid ${color}` }} />
      <View style={{ position: 'absolute', left: 4, top: -1, width: 6, height: 5, backgroundColor: 'rgba(40,24,44,1)' }} />
      <View style={{ position: 'absolute', left: 6.2, top: -1, width: 1.6, height: 7, borderRadius: 1, backgroundColor: color }} />
    </View>
  );
}

function RoundButton({ children, onClick, label }) {
  const [hover, setHover] = useState(false);
  return (
    <View onClick={onClick} onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)} title={label}
      style={{ width: 32, height: 32, borderRadius: 16, alignItems: 'center', justifyContent: 'center',
        backgroundColor: hover ? 'rgba(255,255,255,0.22)' : 'rgba(255,255,255,0.1)', border: '1px solid rgba(255,255,255,0.12)' }}>
      {children}
    </View>
  );
}

function Pill({ label, icon, onClick, keepFocus }) {
  return (
    <View keepFocus={keepFocus} onClick={onClick} style={{ height: 26, paddingHorizontal: 10, borderRadius: 13, flexDirection: 'row', alignItems: 'center', gap: 5,
      backgroundColor: 'rgba(255,255,255,0.1)', border: '1px solid rgba(255,255,255,0.12)' }}>
      {icon || <Text style={{ fontSize: 12, fontWeight: 600, color: 'rgba(255,255,255,0.85)' }}>{label}</Text>}
    </View>
  );
}

// The language button: a drawn globe and the language's own name.
function GlobeLabel({ text }) {
  const c = 'rgba(255,255,255,0.85)';
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
      <View style={{ width: 13, height: 13, borderRadius: 7, border: `1.3px solid ${c}`, alignItems: 'center', justifyContent: 'center', overflow: 'hidden' }}>
        <View style={{ position: 'absolute', width: 5, height: 13, borderRadius: 3, border: `1.1px solid ${c}` }} />
        <View style={{ position: 'absolute', width: 13, height: 1.1, backgroundColor: c }} />
      </View>
      <Text style={{ fontSize: 12, fontWeight: 600, color: c }}>{text}</Text>
    </View>
  );
}

// A list that opens above the bottom buttons (the keyboard layouts; the languages have LanguagePopup, with a search). box: the main display inside the
// desktop ({ left, top, width, height }): the list is never taller than it allows and scrolls inside (popup.js, #337),
// opening with the checked row in sight. While it is open it has the keyboard, as the SDK's menus do: ↑ ↓ (round the
// list), Home, End, Page Up and Page Down, a name's first letters, Enter or Space to choose, Esc to close. The rows
// follow the language's direction (the check mark and the bar change sides in Arabic); the list itself stays where
// the buttons are.
function PopupList({ items, onPick, onClose, right, box }) {
  const view = viewHeight(items, box.height);
  const scroll = useRef(null);
  const [active, setActive] = useState(() => items.findIndex((it) => it[0] !== '-' && it[2]));
  const st = useRef(null);
  st.current = { items, active, onPick, onClose, view };
  const show = (i) => { const sc = scroll.current; if (sc && i >= 0) sc.scrollTo(offsetToShow(st.current.items, i, sc.offset(), st.current.view)); };
  const tok = useRef(null);
  if (!tok.current) tok.current = {};
  useEffect(() => {
    scroll.current?.scrollTo(openOffset(items, view));
    let typed = null;
    const onKey = (e) => {
      const { items: list, active: a, onPick: pickIt, onClose: close, view: v } = st.current;
      const nav = navItems(list);
      const act = e.key === 'PageDown' || e.key === 'PageUp' ? 'page' : menuAction(e, false);
      if (act !== 'type') typed = null;
      let to = -1;
      if (act === 'next' || act === 'prev') to = stepIndex(nav, a, act === 'next' ? 1 : -1);
      else if (act === 'first' || act === 'last') to = edgeIndex(nav, act === 'last');
      else if (act === 'page') to = pageIndex(list, a, e.key === 'PageDown' ? 1 : -1, v);
      else if (act === 'type') { typed = typeAhead(typed, e.char, Date.now()); to = matchIndex(nav, a, typed.buf); }
      else if (act === 'activate') { if (a >= 0 && list[a] && list[a][0] !== '-') { pickIt(list[a][0]); close(); } }
      else if (act === 'close') close();
      if (to >= 0) { setActive(to); show(to); }
    };
    takeTextFocus(tok.current, onKey);
    return () => releaseTextFocus(tok.current);
  }, []);
  return (
    <>
      {/* a click anywhere else, on any display, closes it */}
      <View onClick={onClose} style={{ position: 'absolute', left: -box.left, top: -box.top, width: screen.width, height: screen.height }} />
      <View onMouseDown={() => keepTextFocus(tok.current)} style={{ position: 'absolute', right, bottom: ANCHOR_BOTTOM, minWidth: 170, maxWidth: Math.max(170, box.width - right - 12),
        borderRadius: 12, overflow: 'hidden', direction: direction(),
        backgroundColor: 'rgba(30,22,40,0.92)', border: `${BORDER}px solid rgba(255,255,255,0.14)`, boxShadow: '0 10px 30px rgba(0,0,0,0.45)' }}>
        <ScrollView scrollRef={scroll} focusable={false} gutter={listHeight(items) > view} style={{ maxHeight: view }} contentStyle={{ padding: PAD }}>
          {items.map(([id, label, on], i) => (id === '-'
            ? <View key={`sep${i}`} style={{ height: 1, marginVertical: 4, marginHorizontal: 6, backgroundColor: 'rgba(255,255,255,0.14)' }} />
            : <View key={id} onClick={() => { onPick(id); onClose(); }} onMouseEnter={() => setActive(i)} style={{ height: ROW_H, paddingHorizontal: 10, borderRadius: 7, flexDirection: 'row',
              alignItems: 'center', gap: 8, backgroundColor: i === active ? 'rgba(255,255,255,0.2)' : on ? 'rgba(255,255,255,0.12)' : 'transparent' }}>
              <Text style={{ width: 12, fontSize: 12, color: '#fff' }}>{on ? '✓' : ''}</Text>
              <Text style={{ fontSize: 13, color: 'rgba(255,255,255,0.92)', whiteSpace: 'nowrap', textAlign: 'start' }}>{label}</Text>
            </View>
          ))}
        </ScrollView>
      </View>
    </>
  );
}

// The language list (0.8.10): a search field on top that has the keys as it opens, and the languages under it with
// their English names (sdk/langpicker.jsx: the name in any script, the English one, the code; ↑ ↓, Enter, Escape
// clears and then closes; "No language found"). What is typed stays in the list's state: nothing is read, saved or
// sent for it, before anyone has signed in. The rows follow the language's direction, as PopupList's do.
function LanguagePopup({ groups, flat, value, onPick, onClose, right, box }) {
  const list = searchListHeight(flat, box.height);
  return (
    <>
      <View onClick={onClose} style={{ position: 'absolute', left: -box.left, top: -box.top, width: screen.width, height: screen.height }} />
      <View keepTextFocus style={{ position: 'absolute', right, bottom: ANCHOR_BOTTOM, width: searchPanelWidth(box.width, right), padding: PAD,
        borderRadius: 12, overflow: 'hidden', direction: direction(),
        backgroundColor: 'rgba(30,22,40,0.92)', border: `${BORDER}px solid rgba(255,255,255,0.14)`, boxShadow: '0 10px 30px rgba(0,0,0,0.45)' }}>
        <LanguagePicker groups={groups} value={value} uiLang={value} height={list} rowHeight={ROW_H}
          onPick={(id) => { onPick(id); onClose(); }} onClose={onClose} placeholder={t('greeter.langSearch')} emptyText={t('greeter.langNone')}
          colors={{ text: 'rgba(255,255,255,0.92)', dim: 'rgba(255,255,255,0.55)', hover: 'rgba(255,255,255,0.2)', head: 'rgba(255,255,255,0.55)' }} />
      </View>
    </>
  );
}

function lanAddress() {
  try {
    for (const i of lord.net.interfaces()) {
      if (i.type === 'loopback' || /^(wg|ovpn|ips|ppp|oc|fvpn)-/.test(i.name)) continue;
      for (const a of i.addresses) if (a.family === 4 && a.scope === 'global') return a.address;
    }
  } catch (e) { /* no network */ }
  return '';
}

const capitalize = (s) => (s ? s[0].toUpperCase() + s.slice(1) : s);

// the computer's language as lord-sessiond's last hello gave it (language.js); null until the first one. Kept out of
// the component: changing the language mounts it again
let systemLang = null;

// each showing (and each start) begins with the computer's first keyboard layout: one picked in the menu is for that
// login only. Kept, it carried over to the lock screen of a session that types with another (VM test of the secret
// fields, D6: chosen US at the login screen, the lock screen showed US over a Spanish session)
function firstLayout() { if ((settings.get().keyboardIndex || 0) !== 0) settings.set({ keyboardIndex: 0 }); }

function Greeter() {
  const { lang } = useStore(locale);
  const s = useStore(settings);
  useStore(oskState);                   // the on-screen keyboard: nobody at this screen may have another
  const [now, setNow] = useState(() => new Date());
  // a display plugged in or out while it shows: lay it out again on the main one
  useEffect(() => onScreenChange(() => setNow(new Date())), []);
  // heard: lord-sessiond's first hello answered. Until then the user area stays empty: no "No users" (and no login
  // screen for a moment) while a locked session's screen comes back from a text console (QA of 0.8.9.6.2)
  const [info, setInfo] = useState({ users: [], host: '', mode: 'login', user: '', heard: false });
  const [sel, setSel] = useState('');
  const pw = usePassword();
  const [msg, setMsg] = useState('');
  const [busy, setBusy] = useState(false);
  const [shake, setShake] = useState(0);
  const [menu, setMenu] = useState(null);         // 'lang' | 'kb'
  const [entered, setEntered] = useState(false);  // the session is starting: the video stops
  const [confirm, setConfirm] = useState(null);   // 'reboot' | 'poweroff'
  const [ip, setIp] = useState(lanAddress());
  const timers = useRef([]);
  const reselect = useRef(true);                  // the next hello chooses the selected user
  // when the person last clicked an avatar (0: not since the last login). Input only reaches the
  // greeter while it's on the monitor, and until the 'mode' notice is handled the monitor still shows
  // the previous showing's last frame: a click made there a moment before the notice belongs to this
  // showing and must survive it.
  const chosen = useRef(0);
  const [focusRev, setFocusRev] = useState(0);      // when shown again, focus goes back to the field

  const doShake = () => {
    timers.current.forEach(clearTimeout);
    timers.current = [12, -11, 9, -7, 5, -3, 0].map((x, i) => setTimeout(() => setShake(x), i * 45));
  };

  useEffect(() => {
    const on = (m) => {
      if (m.t === 'hello') {
        // a boot time test restarts soon (LordBench, bench/boottest.h): when, by this screen's clock
        setInfo((old) => ({ ...old, ...m, heard: true, bootTest: m.bootTest ? { ...m.bootTest, end: Date.now() + m.bootTest.in * 1000 } : null }));
        // system keyboard and language (/etc/default/keyboard and /etc/default/locale)
        const layouts = String(m.layouts || 'us').split(',').filter(Boolean);     // no file: US, as the server's (#55)
        const variants = String(m.variants || '').split(',');
        const kbs = layouts.map((l, i) => ({ layout: l, variant: variants[i] || '' }));
        if (JSON.stringify(settings.get().keyboards) !== JSON.stringify(kbs)) keyboard.set(kbs);
        // language: the computer's, at every hello, unless one was picked in this screen's menu (language.js, #341;
        // zh_TW → zh-Hant; no catalog, or a partial language without this screen's texts yet: English)
        const lng = loginLanguage({ pick: settings.get().loginLanguage, locale: m.lang, shipped: languages().filter((l) => !l.user).map((l) => l.id),
          hasTexts: (id) => !!lord.locale.catalog(id, 'greeter'), carryEs: settings.get().loginCarryEs });
        systemLang = lng.system;
        if ((settings.get().loginLanguage || null) !== lng.pick) settings.set({ loginLanguage: lng.pick });
        if (settings.get().loginCarryEs) settings.set({ loginCarryEs: false });   // once (#405)
        if (settings.get().language !== lng.lang) setLanguage(lng.lang);
        // region: the computer's, for the clock and the date (lt_LT: 24 hours, #45). This screen has no
        // choice of its own, so it follows /etc/default/locale even when that changes while it shows.
        const reg = regionOf(m.lang || '');
        const want = regionCountry(reg) ? reg : '';
        if ((settings.get().region || '') !== want) settings.set({ region: want });
        // the selected user: the one from the locked screen, another (switch user), the last one
        // shown on the monitor, one with an open session or the first. Only when the screen is shown
        // again, and never over an avatar the person clicked: a late reply must not undo that click.
        const choose = reselect.current && !chosen.current;
        reselect.current = false;
        setSel((cur) => {
          const has = (name) => !!name && m.users.some((u) => u.name === name);
          if (!choose && has(cur)) return cur;
          if (m.mode === 'lock' && has(m.user)) return m.user;
          if (m.mode === 'switch') return (m.users.find((u) => u.name !== m.user) || m.users[0] || {}).name || '';
          if (has(m.last)) return m.last;
          return (m.users.find((u) => u.open) || m.users[0] || {}).name || '';
        });
      } else if (m.t === 'mode') {
        pw.clear(); setMsg(''); setBusy(false); setMenu(null); setConfirm(null); setFocusRev((v) => v + 1);
        setInfo((old) => ({ ...old, mode: m.mode, user: m.user }));
        firstLayout();
        reselect.current = true;
        if (Date.now() - chosen.current > 10000) chosen.current = 0;   // a click from an earlier showing
        send({ t: 'hello' });                       // who has an open session, again
        setIp(lanAddress());
      } else if (m.t === 'ok') { setEntered(true); pw.clear(); setMsg(''); setBusy(false); chosen.current = 0; osk.hide(); }
      else if (m.t === 'fail') {
        pw.clear(); setBusy(false); doShake();
        setMsg(m.wait > 0 ? t('greeter.wait', { count: m.wait }) : t('greeter.wrong'));
      } else if (m.t === 'error') { setBusy(false); setMsg(t('greeter.error')); }
      else if (m.t === 'busy') { setBusy(false); setMsg(t('greeter.busy')); }
    };
    const unlisten = inbox.listen(on);
    firstLayout();
    send({ t: 'hello' });
    // every 10 s: the network address and the user list (users can be created or deleted meanwhile)
    const id = setInterval(() => { setIp(lanAddress()); send({ t: 'hello' }); }, 10000);
    // every second: the clock, and which kind the password field is (a keyboard plugged in after this screen started,
    // someone at the remote desktop: their keys never reach a secret field, so it must become an ordinary one)
    const tick = setInterval(() => { setNow(new Date()); refreshPasswordKind(); }, 1000);
    return () => { unlisten(); clearInterval(id); clearInterval(tick); };
  }, []);

  const user = info.users.find((u) => u.name === sel);
  const others = info.users.filter((u) => u.name !== sel);
  const submit = () => {
    if (!user || busy) return;     // empty: only valid for the live ISO user (lord-sessiond decides)
    setBusy(true);
    setMsg('');
    // a secret field: lord-server sends the request from the field (handle 0: nothing typed, an empty password)
    let sent = false;
    if (pw.native) { try { sent = lord.greeter.login(user.name, pw.take()) === true; } catch (e) { sent = false; } }
    else sent = send({ t: 'login', user: user.name, pass: pw.text });
    if (!sent) { setBusy(false); setMsg(t('greeter.error')); }
  };
  useEffect(() => { if (pw.chars) setMsg(''); }, [pw.chars]);
  const pick = (name) => { chosen.current = Date.now(); reselect.current = false; setSel(name); pw.clear(); setMsg(''); };
  const anyOpen = info.users.some((u) => u.open);
  // a list closed: the keys go back to the password field (the press that opened the list took them from it)
  const closeMenu = () => { setMenu(null); setFocusRev((v) => v + 1); };
  const power = (a) => { if (anyOpen && confirm !== a) setConfirm(a); else { setConfirm(null); send({ t: 'power', a }); } };

  // with several displays the clock, the user and the buttons go on the main one (they used to be laid
  // out over the whole desktop, cut at the seam); the wallpaper covers every display
  const M = mainBox(), H = M.height, W = M.width;
  const clockSize = Math.round(Math.min(H * 0.17, W * 0.12));
  const avatarSize = Math.round(Math.max(76, Math.min(110, H * 0.12)));
  const kbs = keyboard.configured();
  const kbIdx = Math.min(s.keyboardIndex || 0, kbs.length - 1);
  // the languages LordOS ships: English, Español and Português first, then the others (Français,
  // Italiano…) after a separator; a user's packs aren't readable from the login screen
  const shipped = languages().filter((l) => !l.user);
  // a regional language right after its own (Español, Español (España), #405)
  const core = CORE_LANGUAGES.flatMap((id) => [shipped.find((l) => l.id === id), ...shipped.filter((l) => parentLanguage(l.id) === id)]).filter(Boolean);
  const langs = [...core, ...shipped.filter((l) => !core.includes(l))];
  const langName = shipped.find((l) => l.id === lang)?.name || lang.toUpperCase();
  // a row of the language list: its own name, the English one and (to be found by it) the name in the screen's language
  const langItem = (l) => ({ id: l.id, name: l.name, english: l.english, local: tOptional(`languages.${l.id}`) || tOptional(`languages.${l.id.split('-')[0]}`) });
  const locked = info.mode === 'lock' && user && user.name === info.user;
  // the column rises so the password stays above the on-screen keyboard
  const lift = oskLift(Math.round(H * 0.6) + 104 + (locked ? 16 : 0), H);

  const marked = loginStill();
  const image = loginImage(marked);
  const still = marked.startsWith('image:') ? '' : marked;
  return (
    <ThemeProvider tokens={{ mode: 'dark', accent: '#ffffff', text: '#ffffff', textDim: 'rgba(255,255,255,0.55)',
      inputBg: 'rgba(255,255,255,0.16)', separator: 'rgba(255,255,255,0.22)',
      panelBg: 'rgba(30,22,40,0.94)', control: 'rgba(255,255,255,0.18)', sidebarBg: 'rgba(255,255,255,0.09)',
      scrollBars: 'always' /* a list that doesn't fit shows it at once (#337) */ }}>
      <View style={{ width: screen.width, height: screen.height, direction: 'ltr' }}>
        {/* one picture per display, each covering its own display at its own shape and pixels (GitHub #173): one picture over
            the whole desktop showed a slice of it on each display of a laptop and an ultrawide side by side */}
        {(screen.displays && screen.displays.length ? screen.displays : [{ id: 0, x: 0, y: 0, w: screen.width, h: screen.height }]).map((d) => (
          <Image key={`${d.id}:${d.x}:${d.y}`}
            src={image || wallpaperSrc(findWallpaper(lordosWallpapers, still || GREETER_WALLPAPER, GREETER_WALLPAPER), d.w * (d.scale || 100) / 100, d.h * (d.scale || 100) / 100) || 'assets/background.jpg'}
            style={{ position: 'absolute', left: d.x, top: d.y, width: d.w, height: d.h, objectFit: 'cover' }} />
        ))}
        {still || image ? null : <LoginVideo box={M} stop={entered} />}
        <View style={{ position: 'absolute', left: M.left, top: M.top, width: W, height: H }}>

        {/* date and clock */}
        <View style={{ position: 'absolute', left: 0, top: Math.round(H * 0.085), width: W, alignItems: 'center' }}>
          <Text style={{ fontSize: Math.round(clockSize * 0.16), fontWeight: 500, color: 'rgba(255,255,255,0.88)' }}>
            {capitalize(formatDate(now, 'dayMonth'))}</Text>
          <Text style={{ fontSize: clockSize, fontWeight: 700, color: 'rgba(255,255,255,0.86)', marginTop: -Math.round(clockSize * 0.04),
            letterSpacing: -Math.round(clockSize * 0.03) }}>{formatTime(now)}</Text>
        </View>

        {/* LordBench's boot time test: which boot this was, the restart's countdown and a way to stop it */}
        {info.bootTest ? (
          <View style={{ position: 'absolute', left: Math.round(W / 2 - 230), top: 18, width: 460, padding: 12, gap: 8, borderRadius: 14,
            backgroundColor: 'rgba(30,22,40,0.88)', border: '1px solid rgba(255,255,255,0.18)', alignItems: 'center' }}>
            <Text style={{ fontSize: 13, color: '#fff', textAlign: 'center', lineHeight: 1.35 }}>
              {t('greeter.bootTest', { k: info.bootTest.k, n: info.bootTest.n, s: Math.max(0, Math.ceil((info.bootTest.end - now.getTime()) / 1000)) })}</Text>
            <Pill label={t('greeter.bootTestCancel')} onClick={() => send({ t: 'bootTestCancel' })} />
          </View>
        ) : null}

        {/* selected user and password (nothing until the first answer: never a "No users" that only means "not yet") */}
        {info.heard ? <View style={{ position: 'absolute', left: 0, top: Math.round(H * 0.6) - avatarSize - lift, width: W, alignItems: 'center' }}>
          {user ? <Avatar user={user} size={avatarSize} /> : null}
          <Text style={{ marginTop: 14, fontSize: 16, fontWeight: 600, color: '#fff', textShadow: '0 1px 6px rgba(0,0,0,0.4)' }}>
            {user ? user.full || user.name : t('greeter.noUsers')}</Text>
          {locked ? <Text style={{ marginTop: 2, fontSize: 11, color: 'rgba(255,255,255,0.65)' }}>{t('greeter.locked')}</Text> : null}
          {user ? (
            <View style={{ marginTop: 12, flexDirection: 'row', alignItems: 'center', transform: [{ translateX: shake }] }}>
              <PasswordField key={`${user.name}#${focusRev}`} field={pw} autoFocus hold onSubmit={submit}
                onCancel={() => pw.clear()} placeholder={t('greeter.password')} size={14}
                style={{ width: 210, height: 32, borderRadius: 16, paddingLeft: 14, paddingRight: 34, backgroundColor: 'rgba(255,255,255,0.16)',
                  border: '1px solid rgba(255,255,255,0.28)' }} />
              <View onClick={submit} style={{ position: 'absolute', right: 5, top: 5, width: 22, height: 22, borderRadius: 11, alignItems: 'center',
                justifyContent: 'center', backgroundColor: pw.filled && !busy ? 'rgba(255,255,255,0.85)' : 'rgba(255,255,255,0.35)' }}>
                <Text style={{ fontSize: 13, fontWeight: 700, color: '#3a2a4a', marginTop: -1 }}>{busy ? '…' : '→'}</Text>
              </View>
            </View>
          ) : null}
          <Text style={{ marginTop: 10, height: 16, fontSize: 12, color: msg ? '#ffd2d2' : 'transparent' }}>{msg || ' '}</Text>
          {others.length ? (
            <View style={{ marginTop: 18, flexDirection: 'row', gap: 12 }}>
              {others.map((u) => (
                <View key={u.name} style={{ alignItems: 'center' }}>
                  <Avatar user={u} size={36} dim onClick={() => pick(u.name)} />
                  {u.open ? <View style={{ position: 'absolute', right: -1, bottom: -1, width: 9, height: 9, borderRadius: 5,
                    backgroundColor: '#30d158', border: '1.5px solid rgba(30,20,40,0.9)' }} /> : null}
                </View>
              ))}
            </View>
          ) : null}
        </View> : null}

        {/* the LordOS logo: the crown and the wordmark as live text (docs/brand/README.md) */}
        <View style={{ position: 'absolute', left: 0, bottom: 24, width: W, height: 28, alignItems: 'center', justifyContent: 'center' }}>
          <LordOSWordmark size={17} color="#ffffff" />
        </View>

        {/* bottom: the machine's address; language, keyboard, reboot and power off */}
        <View style={{ position: 'absolute', left: 20, bottom: 20, height: 32, flexDirection: 'row', alignItems: 'center', gap: 7 }}>
          <View style={{ width: 13, height: 9, borderRadius: 2, border: '1.4px solid rgba(255,255,255,0.75)' }} />
          <Text style={{ fontSize: 12, color: 'rgba(255,255,255,0.8)' }}>{ip || info.host}</Text>
        </View>
        <View style={{ position: 'absolute', right: 20, bottom: 20, flexDirection: 'row', alignItems: 'center', gap: 10 }}>
          <Pill icon={<GlobeLabel text={langName} />} onClick={() => setMenu(menu === 'lang' ? null : 'lang')} />
          {kbs.length > 1 ? <Pill label={keyboard.label(kbs[kbIdx])} onClick={() => setMenu(menu === 'kb' ? null : 'kb')} /> : null}
          <Pill keepFocus icon={<OskIcon color="rgba(255,255,255,0.85)" size={14} />} onClick={osk.toggle} />
          <RoundButton label={t('greeter.restart')} onClick={() => power('reboot')}>
            <Text style={{ fontSize: 15, color: 'rgba(255,255,255,0.85)' }}>↻</Text>
          </RoundButton>
          <RoundButton label={t('greeter.shutdown')} onClick={() => power('poweroff')}><PowerIcon color="rgba(255,255,255,0.85)" /></RoundButton>
        </View>
        {confirm ? (
          <View style={{ position: 'absolute', right: 20, bottom: 64, width: 280, padding: 14, gap: 10, borderRadius: 14,
            backgroundColor: 'rgba(30,22,40,0.92)', border: '1px solid rgba(255,255,255,0.14)' }}>
            <Text style={{ fontSize: 13, color: '#fff', lineHeight: 1.35 }}>{t(confirm === 'reboot' ? 'greeter.confirmRestart' : 'greeter.confirmShutdown')}</Text>
            <View style={{ flexDirection: 'row', gap: 8, justifyContent: 'flex-end' }}>
              <Pill label={t('greeter.cancel')} onClick={() => setConfirm(null)} />
              <Pill label={t(confirm === 'reboot' ? 'greeter.restart' : 'greeter.shutdown')} onClick={() => power(confirm)} />
            </View>
          </View>
        ) : null}
        {menu === 'lang' ? <LanguagePopup box={M} right={20 + (kbs.length > 1 ? 160 : 100)} onClose={closeMenu} onPick={(id) => { settings.set({ loginLanguage: menuPick(id, systemLang) }); setLanguage(id); }}
          value={lang} flat={langs.flatMap((l, i) => [...(i === core.length && i > 0 ? [['-']] : []), [l.id, l.name, l.id === lang]])}
          groups={[core, langs.slice(core.length)].map((g, k) => ({ key: k ? 'others' : 'core', items: g.map(langItem) }))} /> : null}
        {menu === 'kb' ? <PopupList box={M} right={20 + 100} onClose={closeMenu} onPick={(i) => settings.set({ keyboardIndex: Number(i) })}
          items={kbs.map((k, i) => [String(i), keyboard.list().find((x) => x.id === k.layout)?.name || k.layout, i === kbIdx])} /> : null}
        </View>
        <OskPanel />
      </View>
    </ThemeProvider>
  );
}

// Changing the language remounts everything (the strings come from the catalogs).
function Root() {
  const { lang } = useStore(locale);
  return createElement(Greeter, { key: lang });
}

startOsk();
render(createElement(Root));
