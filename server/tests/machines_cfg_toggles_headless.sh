#!/bin/sh
# machines_cfg_toggles_headless.sh — Configure → Startup and shutdown's switches really switch, both ways (GitHub #267:
# "Close the window when the machine stops" could not go from On to Off). A headless lord-server runs the real Lord Flow
# bundle with a made-up lord.vm (one machine, running, under a temporary HOME whose app.json starts with closeOnStop and
# autoPause on), the library and the machine's window open beside Configure as a person has them. Each switch is
# clicked four times, 400 ms apart (most clicks inside one second); after each click app.json must hold the new value
# and keep the other keys. A switch that showed a stale value would write the same value again on its next click, so
# the alternation checks what it shows too. Nothing outside the temporary folder is read or written.
#
#   tests/machines_cfg_toggles_headless.sh       (`make test`); exit 77 when lord-server or the bundle is missing
cd "$(dirname "$0")/.." || exit 1
SERVER=${SERVER:-build/lord-server}
THEME=${THEME:-../themes/default/theme.bundle.js}
[ -x "$SERVER" ] || { echo "skipped: needs $SERVER"; exit 77; }
[ -f "$THEME" ] || { echo "skipped: needs $THEME (npm run build)"; exit 77; }
command -v node >/dev/null 2>&1 || { echo "skipped: needs node"; exit 77; }
D=$(mktemp -d "${TMPDIR:-/tmp}/lcfgt.XXXXXX") || exit 1
P=
cleanup() { [ -n "$P" ] && { kill "$P" 2>/dev/null; wait "$P" 2>/dev/null; }; [ -n "$KEEP" ] || rm -rf "$D"; }
trap cleanup EXIT
chmod 700 "$D"
M="$D/home/Machines/Debian 13.lordvm"
mkdir -p "$M" "$D/home/.config/lordos"
printf '{"os":"debian","osName":"Debian 13","closeOnStop":true,"autoPause":true,"notes":"kept"}\n' >"$M/app.json"
printf '{"schema": 9, "desktopChosen": true, "language": "en"}\n' >"$D/home/.config/lordos/settings.json"
LABELS=$(node -e "const m=require('$(cd .. && pwd)/assets/locales/en/machines.json');process.stdout.write(JSON.stringify({closeOnStop:m['cfg.closeOnStop'],autoPause:m['cfg.autoPause'],keepAwake:m['cfg.keepAwake']}))") || exit 1
{ cat <<EOF
globalThis.CFGT_L = $LABELS;
(function () {
  const dir = lord.fs.home() + '/Machines/Debian 13.lordvm';
  const deb = { arch: 'amd64', accel: 'kvm', diskGb: 64, network: 'shared', reason: 'none', error: '', graphics: '2d', display: 'window',
    firmware: 'uefi', shares: [], ports: [], dir, folder: 'Debian 13.lordvm', id: '11111111-2222-4333-8444-555555555555', name: 'Debian 13',
    vcpus: 4, memoryMb: 4096, state: 'running', agentState: 'off' };
  lord.vm.list = () => [{ ...deb }];
  lord.vm.groups = () => [];
  lord.vm.stats = () => ({ diskBytes: 12e9, baseBytes: 0 });
  lord.vm.budget = () => ({ usedMb: 4096, maxMb: 14336, freeMb: 10240, needMb: 0, running: 1, ok: true, pressure: 0 });
  lord.vm.snaps = () => ({ list: [], max: 32, warn: 16 });
  lord.vm.job = () => null;
  lord.vm.gpus = () => [];
  lord.vm.start = () => 0;
  lord.vm.startDetached = () => 0;
  lord.vm.stop = () => true;
  const texts = new Map(), parent = new Map(), kids = new Map();
  const add = (p, c) => { parent.set(c, p); if (!kids.has(p)) kids.set(p, []); kids.get(p).push(c); };
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => add(p, c));
  wrap('insertBefore', (p, c) => add(p, c));
  globalThis.__cfgt = { dir, texts, parent, kids };
})();
EOF
  cat "$THEME"
  cat <<'EOF'
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const S = globalThis.__cfgt, L = globalThis.CFGT_L;
  const log = (s) => lord.log(`CFGT ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y) => globalThis.__lordEvent(type, id, x, y, 0);
  const click = (id) => { const l = box(id); if (!l) return false; const x = l[0] + l[2] / 2, y = l[1] + l[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); return true; };
  // a Row's switch: the label's Text → its line → the Row; the switch is the Row's other child with a switch's box
  // (Toggle: 42x24, 36x20 small). The Row also holds its note's text, and the kids lists only grow (a re-insert adds the
  // child again), so "the first other child" was sometimes the note: the clicks landed on it and nothing switched
  const toggleOf = (label) => {
    for (const [raw, s] of S.texts) {
      if (s.trim() !== label) continue;
      const text = S.parent.get(raw), line = S.parent.get(text), row = S.parent.get(line);
      if (!text || !box(line)) continue;
      const k = (S.kids.get(row) || []).filter((c) => { const l = c !== line && S.parent.get(c) === row && box(c); return l && l[2] <= 48 && l[3] <= 28; });
      if (k.length) return k[0];
    }
    return null;
  };
  const disk = () => { try { return JSON.parse(lord.fs.read(`${S.dir}/app.json`)); } catch (e) { return { err: String(e) }; } };
  let bad = 0;
  (async () => {
    await sleep(2500);
    sdk.wm.open('machines', { args: { nonce: Date.now() } });
    await sleep(2500);
    sdk.wm.open('machines', { instance: 'vm-11111111-2222-4333-8444-555555555555', args: { machine: S.dir, name: 'Debian 13' } });
    await sleep(2500);
    sdk.wm.open('machines', { instance: 'cfg-11111111-2222-4333-8444-555555555555', args: { configure: S.dir, name: 'Debian 13', section: 'startup' } });
    await sleep(1500);
    const w = (sdk.windows.get() || []).find((x) => x.instance === 'cfg-11111111-2222-4333-8444-555555555555' || String(x.id).includes('cfg-'));
    if (w) { sdk.wm.resize(w.id, 1100, 860); sdk.wm.center(w.id); sdk.wm.focus?.(w.id); }
    await sleep(1500);
    const start = { closeOnStop: true, autoPause: true, keepAwake: true };
    for (const key of ['closeOnStop', 'autoPause', 'keepAwake']) {
      const t = toggleOf(L[key]);
      if (!t) { bad++; log(`${key}: switch not found`); continue; }
      let want = start[key];
      for (let i = 1; i <= 4; i++) {
        want = !want;
        click(t);
        await sleep(400);
        const got = disk()[key], v = got === undefined ? (key === 'keepAwake') : got;
        const ok = v === want && disk().notes === 'kept' && disk().os === 'debian';
        if (!ok) bad++;
        log(`${key} click ${i}: want ${want}, app.json ${JSON.stringify(got)} ${ok ? 'ok' : 'WRONG'}`);
      }
    }
    log(bad ? `FAIL ${bad}` : 'PASS');
  })();
})();
EOF
} >"$D/theme.js"
env -u WAYLAND_DISPLAY -u DISPLAY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
    XDG_RUNTIME_DIR="$D" HOME="$D/home" LORD_GPU=0 LANG=C.UTF-8 LORD_HEADLESS_DRAW=1 \
    "$SERVER" --headless 1600x1000 --theme "$D/theme.js" --timeout 90 >"$D/out.log" 2>&1 &
P=$!
LOG="$D/home/.cache/lordos/shell.log"
i=0
while [ $i -lt 160 ]; do grep -aq 'CFGT PASS\|CFGT FAIL' "$LOG" 2>/dev/null && break; kill -0 "$P" 2>/dev/null || break; sleep 0.5; i=$((i + 1)); done
grep -ah 'CFGT' "$LOG" 2>/dev/null | sed 's/.*CFGT/ /'
grep -aq 'CFGT PASS' "$LOG" 2>/dev/null
