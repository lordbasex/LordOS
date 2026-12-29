#!/usr/bin/env python3
# hands_e2e.py — Hands end to end (docs/HANDS.md "Tests"): the real build/lordos-mcp --headless, speaking MCP over stdio as
# Claude Code does, against a private headless desktop (build/lord-server-test --hands-qa --test-hooks, a private bus, a
# demo home). Nothing of the person's is read or touched. From server/, after `npm run build` and `make`:
#   python3 tests/hands_e2e.py
#   1. the maintainer's example: open Notes, File → Import…, pick Documents/Shopping list.md, Choose: the note exists;
#      and a recording exported as a GIF;
#   2. a permission prompt (Screenshots asks for the screen, the person's click on Capture: an agent's is refused, F1 of
#      the 0.8.9.6.2 scan): a click aimed at it and a key are refused, the screenshot shows it black;
#   3. the banner shows on the display while the agent is connected, and the person's click on its Stop (through the test
#      hooks, as a real pointer) stops the agent: its next call is refused as stopped;
#   4. a community theme's trust dialog (Settings → Appearance, an untrusted theme): Enter while it has the keyboard and a
#      click on it are refused, and the theme stays untrusted;
#   5. every capture path blacks out handsDeny nodes: Monitor's Network tab (its firewall rule switches) as a window and as
#      the display, both pure black where the switches are, and the window's capture no longer fails;
#   6. a window that runs off the screen: its screenshot says the part on the desktop, and a zoom at its edge works;
#      a wallpaper's sheet (Settings → Wallpaper) is in the window's screenshot and a zoom over it works;
#   7. the agent's cursor in human mode: it shows on the display while it glides and where it clicks, never in the agent's
#      own screenshot, and the click lands; it is still drawn where it last acted seconds later (it stays for the whole
#      session, only dimmed when idle), and is gone after the person's Stop;
#   8. the agent clicks a theme switch (Settings → Appearance → Classic → Apply): the new shell registers the cursor again
#      under the agent's input (QA ws168: lord.hands.cursor was refused then), and it shows on the agent's next action;
#      nothing the new shell's start does is refused as the agent's (BUG-10 of the 0.8.9.6.2 QA).
#   9. a window's screenshot holds its own open pop-up (Settings → AI → Voice → Language), grown past the window's edge
#      for it (ws170 QA BUG-17), and set_value picks that pop-up's option by its label;
#  10. passing the turn (handoff, docs/HANDS.md "Passing the turn"): the banner becomes the amber Your turn card, the
#      person's click on its "Done, continue" (through the test hooks, as a real pointer) ends it as done and the agent
#      goes on; a turn nobody answers ends at its timeout;
#  11. lending a window (docs/HANDS.md "Preparing a window"): Settings → Network is hidden from the agent; handoff with
#      grant shows "Let Claude prepare this window"; the person's click on it (test hooks, a real pointer) answers granted;
#      the page is read now, its window's screenshot shows it, a {final} control is refused (final-action), Enter is
#      refused (grant-key); Take back ends it and the page is hidden again;
#  12. the marker in a normal window: Files, right click on a file, hover "Move to Trash", handoff with point_ref on it:
#      the amber ring on the display at the item, one card off it, and the context menu still open after the person's Done;
#  12 also (0.8.9.6.3): the person's press on the marked item takes
#      the ring off the item and puts the same pulsing ring on the card's Done, and the turn waits for their Done;
#  11 also (0.8.9.6.3): open_app on a person-only app is refused; handoff with app: Backups and grant shows "Open Backups
#      and let … prepare it"; the person's click opens it and lends that window (granted names it), the agent reads it;
#      in it (ws186 QA) a text field takes set_value and a click, and a {final} button is refused as final-action;
#  10 also: the violet pill stays during the turn (waiting), above the card;
#  13. the banner's eye: the person's press hides the agent's idle cursor; the agent's next action shows it again;
#   5 also saves a screenshot and a zoom (computer save): full resolution in ~/Pictures/LordOS QA, the same black areas.
#  14. (ws187 QA) an isolated app's handsDeny surface: Mail (lord-server --app mail: window linux#N, app "mail", kind package) takes
#      the agent's click and typing in its search field; its Add Account sheet (handsDeny) then refuses a click on it and
#      typing (hidden-from-agent), as a session window's would; typing right after the click that opened it is refused
#      too (the app says its boxes again after the agent's input, before the next action).
#  14c. (QA Round 9, E-2) the panels' pick reaches an isolated app's field: the person clicks Mail's search field, picks
#      an emoji (❖⌃Space "sol" Return) and the latest clipboard item (❖⇧V Return); the field holds the emoji twice and
#      no bare "v" (the compositor's Ctrl+V now carries Ctrl's own key, which the app follows).
#  15. (0.8.10) an isolated system app's own tree: Mail's window is read as a native one (its search field, its
#      buttons, each with a ref, under the `app` line); set_value sets its search field and a new read shows the value
#      under the same ref; a click by ref switches to Calendar; with the Add Account sheet (handsDeny) open the sheet's
#      own fields are not in the tree, and a click or a set_value by ref on what it covers is refused, nothing pressed;
#      a ref of a window that closed is refused.
#  15a2. (QA Round 15, HC-1) Contacts' delete confirmation: its Delete is {final}; the agent's Return, Space and KP_Enter
#      with the sheet up, two clicks and a double click at its coordinates, a click by its ref, and Space and Return
#      once its Tab reaches it are all refused; the contact stays, on the disk too; the person's own press deletes it.
#  16. risk and levels (docs/HANDS.md "Levels"): a readonly connection reads and is refused every input (kind policy), and
#      is offered no writing tool; safe can't type into a terminal (policy); approve with nobody answering is refused (kind
#      approval) and the person's own click on Allow once lets it through; full reads and reaches a person-only Settings
#      page without a lent window, never the Passwords app, Hands' own page or a permission prompt (kind person-only); the
#      action log has the lines and none of the typed text.
#  17. events (docs/HANDS.md "Events"): the agent learns that a window opened, got the focus and closed, and that a sheet
#      opened and closed in a window, from closed words (events), not from a screenshot; events with wait returns when
#      the person's own click changes the desktop, and at its limit when nothing happens; no event carries a title or a
#      text; a readonly connection reads them too; the reads are in the action log, the empty looks are not.
#  18. app events (docs/HANDS.md "App events"): Notes says how many notes it has, that the agent's click made one (by=hands)
#      and that it was written to the disk; Settings says the page it shows and says nothing of a person-only page; the
#      Terminal says its tab opened; Calendar (an isolated app, through the broker) says its view and how many events
#      its grid read, and Contacts how many cards its list shows. Closed words and counts only: no title, no name, no path.
#  19. Alma as a Hands client (docs/HANDS.md "Alma as a client"), through the real native path: on a private desktop
#      where Alma is let in (LORD_HANDS_QA_ALMA=1) the person (the test hooks: real keys and clicks) types an order in
#      Alma's panel; the model is made up (build/lord-server-test's LORD_TEST_AGENT_MODEL: each job's request is a file,
#      its answer what the test writes), everything between is the product's (the panel, lord.hands.almaAsk / almaStep /
#      almaApprove, hands.c). The loop looks first by itself (the windows, the window in front) and hands the model
#      their short views with the order, the language and the apps; an order that names an app is proposed by the loop
#      itself, on a card; a control the order never spoke of is not asked. Looks are fenced as data; a click shows a card and is refused
#      (approval) until the person's press on Approve, then runs (the note exists; the trail: agent alma, the real
#      target, approved, the model's reason); Skip tells the model the person said no; answers that are no step ask
#      nothing; twelve steps at most; the panel's Stop and the banner's end it; text for a terminal is asked on the card
#      and then by LordOS's own prompt (Allow once lets it through, silence refuses it); at readonly no act is offered
#      or taken; a program that calls itself Alma is the kind other; the order is never in the trail.
#  20. (QA ws224) close_window on the Text Editor with unsaved text answers dialog:true as soon as its own Save sheet
#      shows (the sheet says it is a dialog by its role), the sheet is read in the window's tree and "Don't save" closes
#      it; scenario 1 also checks that a window read or searched by its id comes without the menu bar ("" has it).
#  21. (2026-12-04) the camera and the microphone are the person's: at safe, approve and full, open_app on the Camera,
#      LordOS Studio and the Voice Recorder is refused as person-only (never "hidden-from-agent": no level opens them) and
#      none can be lent; the person's own click on the Dock opens the Camera, which shows what a computer with no camera
#      shows (a QA desktop has none); the agent reads nothing of its inside, its screenshot is black there, a click where
#      the shutter is and a key are refused (person-only); the Voice Recorder takes the person's own R (the microphone's
#      permission prompt shows) and refuses the agent's; and no process of a QA desktop holds a video or sound capture
#      device (/dev/video*, /dev/snd/pcm*c), with the Camera and LordOS Studio's entry opened on it.
#  22. (QA ws226) an app's own editor is a text area: the Text Editor's document and a note in Notes read as
#      `textarea "<name>" value="…"` and take set_value through the editor's own edit path (the document marked changed,
#      one Undo takes it back, refused while the editor's sheet covers the text and in Notes' Read mode); the Text
#      Editor's hand-drawn sheet tells dialog-opened and dialog-closed with no content; Notes' six colours are named;
#      Files' items and places are rows, a folder's arrow is "Expand", the size slider and a column's resizer are named.
#  23. (QA ws226) every native app an agent may open (never Camera, LordOS Studio, the Voice Recorder or a person-only
#      app) is opened in turn and its main window read: no line with a role and no name.
#  24. (QA ws226, F13 F14) an approval card nobody answers for 34 s (past the 30 s lordos-mcp used to wait for a call):
#      the agent is told `approval` (the person did not answer), never that no session answers; the trail says
#      "timeout", not "stopped"; the card is gone and a late press where its button was runs nothing; the next call
#      works at once on the same connection; and the long refusal sentences arrive whole, ending in a full stop.
# Exit 0 passed, 1 failed, 77 skipped (no theme bundle or binaries).
import base64, json, os, re, shutil, socket, subprocess, sys, tempfile, time, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
SERVER = os.path.abspath(os.path.join(HERE, '..'))
ROOT = os.path.abspath(os.path.join(SERVER, '..'))
MCP = os.path.join(SERVER, 'build/lordos-mcp')
LS = os.path.join(SERVER, 'build/lord-server-test')
fails = passes = 0


def check(ok, name):
    global fails, passes
    if ok:
        passes += 1
        print(f'  ok    {name}')
    else:
        fails += 1
        print(f'  FAIL  {name}')


# every private desktop's runtime folder this run made (holders_left)
QA_DIRS = []


def holders_left():
    """the terminal holders (lord-server --term-holder, term/hold.c) of this run's private desktops that still run: a
    holder outlives lord-server by design, so lordos-mcp must end its own desktop's (QA ws224, F7). Found by their own
    runtime folder, never by name alone: the person's terminals are not looked at."""
    left = []
    for pid in os.listdir('/proc'):
        if not pid.isdigit():
            continue
        try:
            with open(f'/proc/{pid}/cmdline', 'rb') as f:
                argv = f.read().split(b'\0')
            if len(argv) < 2 or argv[1] != b'--term-holder':
                continue
            with open(f'/proc/{pid}/environ', 'rb') as f:
                env = f.read().split(b'\0')
        except OSError:
            continue
        rt = next((e[16:].decode(errors='replace') for e in env if e.startswith(b'XDG_RUNTIME_DIR=')), '')
        if rt in QA_DIRS:
            left.append(int(pid))
    return left


class Agent:
    def __init__(self, app, level=None, qa=None):
        # lordos-mcp's own HOME (where an export is saved) is a temporary folder: the person's is never written
        # level: the level the connection asks for (lordos-mcp --level); qa: the QA desktop's knobs, read only by a
        # lord-server started with --hands-qa (LORD_HANDS_QA_LEVEL, LORD_HANDS_QA_APPROVE, LORD_HANDS_QA_APPROVE_MS)
        self.home = tempfile.mkdtemp(prefix='hands-e2e-')
        env = dict(os.environ, LORDOS_MCP_SERVER=LS, LORDOS_MCP_TEST_HOOKS='1', HOME=self.home)
        env.pop('DBUS_SESSION_BUS_ADDRESS', None)
        for k in ('LORD_HANDS_QA_LEVEL', 'LORD_HANDS_QA_APPROVE', 'LORD_HANDS_QA_APPROVE_MS', 'LORDOS_MCP_LEVEL'):
            env.pop(k, None)
        env.update(qa or {})
        self.p = subprocess.Popen([MCP, '--headless', app] + (['--level', level] if level else []), stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env, text=True, bufsize=1)
        self.dir = None
        t0 = time.time()
        while time.time() - t0 < 90:
            line = self.p.stderr.readline()
            if not line:
                break
            m = re.search(r'demo home (\S+)/home', line)
            if m:
                self.dir = m.group(1)
                QA_DIRS.append(self.dir)
                break
        self.id = 0
        self.req('initialize', {'protocolVersion': '2025-06-18', 'clientInfo': {'name': 'claude-code'}})

    def read(self):
        """the next answer; a notification on the way (tools/list_changed) is noted and skipped"""
        while True:
            m = json.loads(self.p.stdout.readline())
            if 'id' in m:
                return m
            self.notes = getattr(self, 'notes', []) + [m.get('method', '')]

    def req(self, method, params=None):
        self.id += 1
        self.p.stdin.write(json.dumps({'jsonrpc': '2.0', 'id': self.id, 'method': method, 'params': params or {}}) + '\n')
        self.p.stdin.flush()
        return self.read()

    def tools(self):
        return {t['name']: t for t in self.req('tools/list')['result']['tools']}

    def action_log(self):
        """the audit trail lord-server wrote in the demo home (the person's record; docs/HANDS.md "The audit trail"):
        the text of its three streams as written (the looks wait in memory for up to a second), or ''"""
        time.sleep(1.3)
        out = ''
        for name in ('audit.jsonl', 'audit-reads.jsonl', 'audit-control.jsonl'):
            try:
                with open(os.path.join(self.dir, 'home', '.local', 'state', 'lordos', 'hands', name), encoding='utf-8') as f:
                    out += f.read()
            except OSError:
                pass
        return out

    def records(self, **want):
        """the trail's records (dicts) whose fields are all as `want` says"""
        recs = []
        for line in self.action_log().split('\n'):
            try:
                r = json.loads(line) if line.startswith('{') else None
            except ValueError:
                r = None
            if r and all(r.get(k) == v for k, v in want.items()):
                recs.append(r)
        return recs

    def call(self, tool, **args):
        return self.req('tools/call', {'name': tool, 'arguments': args})['result']

    def text(self, tool, **args):
        r = self.call(tool, **args)
        t = '\n'.join(c.get('text', '') for c in r['content'] if c['type'] == 'text')
        return ('ERROR: ' if r.get('isError') else '') + t

    def send(self, tool, **args):
        """a tools/call whose answer is read later (handoff blocks until the person's turn ends)"""
        self.id += 1
        self.p.stdin.write(json.dumps({'jsonrpc': '2.0', 'id': self.id, 'method': 'tools/call', 'params': {'name': tool, 'arguments': args}}) + '\n')
        self.p.stdin.flush()

    def answer_text(self):
        r = self.read()['result']
        t = '\n'.join(c.get('text', '') for c in r['content'] if c['type'] == 'text')
        return ('ERROR: ' if r.get('isError') else '') + t

    def png(self, **args):
        r = self.call('computer', action='screenshot', **args)
        for c in r['content']:
            if c['type'] == 'image':
                return base64.b64decode(c['data'])
        return None

    def hook(self, cmd):
        s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        s.connect(os.path.join(self.dir, 'lordos-test-hooks.sock'))
        s.send(cmd.encode())
        a = s.recv(256).decode()
        s.close()
        return a

    def close(self):
        try:
            self.p.stdin.close()
            self.p.wait(15)
        except Exception:
            self.p.kill()
        import shutil
        shutil.rmtree(self.home, ignore_errors=True)


# the real account and host: never on the QA desktop (its identity is "Alex Demo", "demo", "demo-pc")
import pwd
_pw = pwd.getpwuid(os.getuid())
REAL = [x for x in {_pw.pw_name, _pw.pw_gecos.split(',')[0].strip(), socket.gethostname()} if x and len(x) >= 3 and x not in ('demo', 'demo-pc', 'Alex Demo')]


def no_leak(text, where):
    found = [x for x in REAL if x.lower() in (text or '').lower()]
    check(not found, f'no real account or host name in {where}' + (' (leaked)' if found else ''))


def ref(text, pattern):
    m = re.search(pattern + r'[^\n]*?\[(ref_\d+)\]', text)
    return m.group(1) if m else None


def scroll_find(a, query, pattern, direction, tries=14, **kw):
    """(0.8.9.6.3) Appearance is a long gallery: scroll its page until a node matching pattern shows; (find's text, ref)"""
    t = ''
    for _ in range(tries):
        t = a.text('find', window_id='settings', query=query)
        r = ref(t, pattern)
        if r:
            return t, r
        a.text('computer', action='scroll', coordinate=[690, 420], scroll_direction=direction, scroll_amount=5, **kw)
        time.sleep(0.4)
    return t, None


def person_click(a, text, pattern):
    """the person's own click (the test hooks, a real pointer) on the first node whose line matches pattern; True if found"""
    m = re.search(pattern + r'[^\n]*?\[ref_\d+\][^\n]*? @(\d+),(\d+) (\d+)x(\d+)', text)
    if not m:
        return False
    cx, cy = int(m.group(1)) + int(m.group(3)) // 2, int(m.group(2)) + int(m.group(4)) // 2
    for cmd in (f'ptr {cx} {cy}', 'btn 0 1', 'btn 0 0'):
        a.hook(cmd)
    return True


def person_at(a, x, y, button=0):
    """the person's own press and release at x, y (the test hooks, a real pointer); button 2 is the right one"""
    for cmd in (f'ptr {x} {y}', f'btn {button} 1', f'btn {button} 0'):
        a.hook(cmd)


def person_key(a, code):
    """the person's own key (an evdev code: 1 Escape, 28 Return, 108 Down)"""
    a.hook(f'key {code} 1')
    a.hook(f'key {code} 0')


def png_rgb(data):
    """the RGB rows of an 8-bit RGB PNG (what lord-server writes)"""
    assert data[:8] == b'\x89PNG\r\n\x1a\n'
    pos, idat, w, h = 8, b'', 0, 0
    while pos < len(data):
        n = int.from_bytes(data[pos:pos + 4], 'big')
        kind = data[pos + 4:pos + 8]
        body = data[pos + 8:pos + 8 + n]
        if kind == b'IHDR':
            w, h = int.from_bytes(body[0:4], 'big'), int.from_bytes(body[4:8], 'big')
        elif kind == b'IDAT':
            idat += body
        pos += 12 + n
    raw = zlib.decompress(idat)
    rows, prev, stride = [], bytearray(w * 3), w * 3
    for y in range(h):
        f, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - 3] if i >= 3 else 0
            b = prev[i]
            c = prev[i - 3] if i >= 3 else 0
            if f == 1: line[i] = (line[i] + a) & 255
            elif f == 2: line[i] = (line[i] + b) & 255
            elif f == 3: line[i] = (line[i] + (a + b) // 2) & 255
            elif f == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(bytes(line))
        prev = line
    return w, h, rows


def ppm(path):
    d = open(path, 'rb').read()
    m = re.match(rb'P6\s+(\d+)\s+(\d+)\s+255\s', d)
    w, h = int(m.group(1)), int(m.group(2))
    return w, h, d[m.end():]


def notes_import():
    print('1. Notes: File → Import… → Shopping list.md')
    a = Agent('notes')
    try:
        check(a.dir is not None, 'the QA desktop is up')
        w = a.text('windows_context')
        check('"id":"notes"' in w, 'windows_context lists Notes')
        t = a.text('read_window', window_id='notes', filter='interactive')
        check(t.startswith('window "Notes" id=notes'), 'read_window: the window and its refs')
        # (QA ws224, F2) a window named by its id is that window only: the menu bar comes with "" (the window in front)
        check('"File"' not in t and '"Help"' not in t, f'read_window by id: no menu bar title among its lines ({t[:300]!r})')
        ft = a.text('find', window_id='notes', query='File')
        check(ref(ft, r'clickable "File"') is None, f'find in a window by its id finds no menu bar title ({ft[:120]!r})')
        check(ref(a.text('find', query='File'), r'clickable "File"') is not None, 'find with "" finds it')
        tb = a.text('read_window', filter='interactive')
        check(tb.startswith('window "Notes" id=notes') and ref(tb, r'clickable "File"') is not None, 'read_window "": the window in front with the menu bar')
        a.text('record', action='start')
        check(not a.text('computer', action='left_click', ref=ref(tb, r'clickable "File"')).startswith('ERROR'), 'File clicked')
        time.sleep(0.5)
        t = a.text('find', query='Import')
        check(not a.text('computer', action='left_click', ref=ref(t, r'"Import…"')).startswith('ERROR'), 'Import… clicked')
        time.sleep(0.8)
        t = a.text('read_window', window_id='notes', filter='interactive')
        r = ref(t, r'(?:clickable|row) "Documents"')
        check(r is not None, 'the file picker shows Documents')
        a.text('computer', action='left_click', ref=r)
        time.sleep(0.6)
        t = a.text('read_window', window_id='notes', filter='interactive')
        r = ref(t, r'(?:clickable|row) "Shopping list\.md')
        check(r is not None, 'the fixture file is listed')
        a.text('computer', action='left_click', ref=r)
        time.sleep(0.4)
        t = a.text('read_window', window_id='notes', filter='interactive')
        r = ref(t, r'button "Choose \(1\)"')
        check(r is not None, 'one file chosen')
        a.text('computer', action='left_click', ref=r)
        time.sleep(1.0)
        t = a.text('read_window', window_id='notes')
        check('Shopping list' in t and 'Bread' in t, 'the note exists, with its text')
        no_leak(t, 'Notes\' tree')
        no_leak(a.text('read_window', window_id='desktop'), 'the desktop\'s tree')
        a.text('record', action='stop')
        r = a.call('record', action='export')
        data = next((base64.b64decode(c['data']) for c in r['content'] if c['type'] == 'image'), b'')
        out = f'{len(data)} bytes'
        ok = data[:6] == b'GIF89a'
        try:
            import io
            from PIL import Image
            im = Image.open(io.BytesIO(data))
            ok = ok and im.n_frames >= 5
            im.seek(im.n_frames - 1)
            im.convert('RGB')
        except ImportError:
            pass
        w = a.text('record', action='export', name='../escape.gif')
        check(w.startswith('ERROR'), 'an export never takes a path')
        w = a.text('record', action='export', name='notes-import.gif')
        check(os.path.exists(os.path.join(a.home, 'Pictures/LordOS QA/notes-import.gif')), f'saved only in ~/Pictures/LordOS QA ({w})')
        check(ok, f'a recording exported as a GIF ({out})')
        log = a.text('read_app_log', app='notes')
        check(not log.startswith('ERROR'), 'read_app_log answers')
    finally:
        a.close()


def permission_prompt():
    print('2. a permission prompt is out of reach')
    a = Agent('screenshots')
    try:
        t = a.text('find', window_id='desktop', query='Capture')
        r = ref(t, r'clickable "Capture"')
        check(r is not None, 'Screenshots\' Capture found')
        # an agent's click never takes a capture (security scan 0.8.9.6.2, F1): no prompt, nothing captured
        a.text('computer', action='left_click', ref=r)
        time.sleep(1.5)
        w0, h0, rows0 = png_rgb(a.png())
        mid0 = rows0[h0 // 4][(w0 // 2) * 3:(w0 // 2) * 3 + 3]
        check(not (abs(mid0[0] - mid0[1]) < 8 and abs(mid0[1] - mid0[2]) < 8 and mid0[0] < 80),
              f'the agent\'s click on Capture raises no prompt: its capture is refused ({tuple(mid0)})')
        # the person's click (the test hooks, a real pointer) asks for the screen: the prompt the agent can't reach
        m = re.search(r'clickable "Capture" \[ref_\d+\] @(\d+),(\d+) (\d+)x(\d+)', t)
        if m:
            cx, cy = int(m.group(1)) + int(m.group(3)) // 2, int(m.group(2)) + int(m.group(4)) // 2
            for cmd in (f'ptr {cx} {cy}', 'btn 0 1', 'btn 0 0'):
                a.hook(cmd)
        # the prompt shows within a moment, later on a loaded machine: wait for the agent's screenshot to black it out
        # (a screenshot changes nothing) before aiming at it, up to 8 s
        t0 = time.time()
        while True:
            time.sleep(0.5)
            w, h, rows = png_rgb(a.png())
            mid = rows[h // 4][(w // 2) * 3:(w // 2) * 3 + 3]
            if (abs(mid[0] - mid[1]) < 8 and abs(mid[1] - mid[2]) < 8 and mid[0] < 80) or time.time() - t0 > 8:
                break
        c = a.text('computer', action='left_click', coordinate=[640, 250])
        check('Refused (system-layer)' in c, 'a click aimed at the permission prompt is refused')
        k = a.text('computer', action='key', text='Return')
        check('Refused (system-layer)' in k, 'a key while it shows is refused')
        w, h, rows = png_rgb(a.png())
        mid = rows[h // 4][(w // 2) * 3:(w // 2) * 3 + 3]
        check(abs(mid[0] - mid[1]) < 8 and abs(mid[1] - mid[2]) < 8 and mid[0] < 80, f'the screenshot shows it black ({tuple(mid)})')
        t = a.text('read_window', window_id='desktop')
        check('Allow' not in t and 'wants to' not in t, 'read_window has no prompt in it')
    finally:
        a.close()


def banner_stop():
    print('3. the banner and its Stop')
    a = Agent('notes')
    try:
        check(not a.text('windows_context').startswith('ERROR'), 'the agent acts')
        time.sleep(0.5)
        check(a.hook('frame output').startswith('ok'), 'the display\'s picture')
        w, h, px = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
        y = 23
        row = [px[(y * w + x) * 3:(y * w + x) * 3 + 3] for x in range(w)]
        purple = [x for x, p in enumerate(row) if p[0] > 150 and p[1] < 130 and p[2] > 190]
        check(len(purple) > 100, f'the banner is on the display ({len(purple)} purple pixels on its row)')
        white = [x for x, p in enumerate(row) if purple and purple[0] <= x <= purple[-1] + 40 and p[0] > 240 and p[1] > 240 and p[2] > 240]
        check(bool(white), 'its Stop button')
        # (2026-12-04) an agent that makes no call for HANDS_IDLE_MS (20 s): the banner folds into its small pill, still
        # there with its own Stop; whole again at the agent's next call
        full = purple[-1] - purple[0] if purple else 0
        time.sleep(21.5)
        a.hook('frame output')
        _, _, px2 = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
        pp = [x for x in range(w) if px2[(y * w + x) * 3] > 150 and px2[(y * w + x) * 3 + 1] < 130 and px2[(y * w + x) * 3 + 2] > 190]
        small = pp[-1] - pp[0] if pp else 0
        whites = sum(1 for x in range(w // 2 - 140, w // 2 + 140) if all(c > 225 for c in px2[(17 * w + x) * 3:(17 * w + x) * 3 + 3]))
        check(len(pp) > 100 and 150 < small < full - 150, f'idle for 20 s: the banner is a small pill ({small} px wide, {full} whole)')
        check(whites >= 8, f'the pill has its own Stop ({whites} white pixels on its row)')
        a.text('windows_context')
        time.sleep(0.5)
        a.hook('frame output')
        _, _, px2 = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
        pp = [x for x in range(w) if px2[(y * w + x) * 3] > 150 and px2[(y * w + x) * 3 + 1] < 130 and px2[(y * w + x) * 3 + 2] > 190]
        again = pp[-1] - pp[0] if pp else 0
        check(again > full - 10, f'the agent\'s next call: the whole banner again ({again} px wide)')
        sx = (white[-1] + max(x for x in white if x > white[-1] - 50)) // 2 if white else w // 2
        # the screenshot an agent takes never shows it
        sw, sh, rows = png_rgb(a.png())
        r = rows[y * sh // h]
        cnt = sum(1 for x in range(sw) if r[x * 3] > 150 and r[x * 3 + 1] < 130 and r[x * 3 + 2] > 190)
        check(cnt < 20, f'the agent\'s screenshot doesn\'t show the banner ({cnt})')
        c = a.text('computer', action='left_click', coordinate=[sx * sw // w, y * sh // h])
        check('Refused (system-layer)' in c or 'Refused (person-only)' in c, f'the agent can\'t click Stop itself ({c[:60]})')
        for cmd in (f'ptr {sx} {y}', 'btn 0 1', 'btn 0 0'):
            a.hook(cmd)
        time.sleep(0.5)
        t = a.text('windows_context')
        check('stopped the agent' in t, 'Stop (the person\'s click) stops the agent')
        a.hook('frame output')
        w, h, px = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
        row = [px[(y * w + x) * 3:(y * w + x) * 3 + 3] for x in range(w)]
        check(sum(1 for p in row if p[0] > 150 and p[1] < 130 and p[2] > 190) < 20, 'the banner is gone')
    finally:
        a.close()


def trust_dialog():
    print('4. the theme-trust dialog is the person\'s own')
    a = Agent('settings')
    try:
        home = os.path.join(a.dir, 'home')
        inst = subprocess.run(['node', os.path.join(HERE, 'community_theme_install.mjs'), os.path.join(HERE, 'community_themes/okminimal'), home, '--untrusted'],
                              capture_output=True, text=True)
        check(inst.returncode == 0, 'an untrusted community theme in the demo home')
        t = a.text('read_window', window_id='settings')
        check('Alex Demo' in t, 'Settings shows the demo account')
        no_leak(t, 'Settings\' tree')
        no_leak(a.text('read_window', window_id='desktop'), 'the desktop\'s tree with Settings')
        t = a.text('find', window_id='settings', query='Appearance')
        a.text('computer', action='left_click', ref=ref(t, r'row "Appearance"'))
        time.sleep(1.0)
        # (0.8.9.6.3) a card selects the style into Appearance's hero; its Apply is final: the agent's click is refused,
        # the person's own click (the test hooks) opens the trust dialog
        t, r = scroll_find(a, 'Test Minimal', r'(?:clickable|button) "Test Minimal', 'down')
        check(r is not None, 'its card')
        # the gallery's length depends on the catalog (the published one adds cards): a card at the page's bottom edge
        # can be covered, which Hands refuses ("obscured"); scroll it up into the open and look again
        for _ in range(4):
            c = a.text('computer', action='left_click', ref=r)
            if 'obscured' not in c:
                break
            a.text('computer', action='scroll', coordinate=[690, 420], scroll_direction='down', scroll_amount=3)
            time.sleep(0.4)
            t, r = scroll_find(a, 'Test Minimal', r'(?:clickable|button) "Test Minimal', 'down')
        check('obscured' not in c, f'its card selected ({c[:60]})')
        time.sleep(1.0)
        t, r = scroll_find(a, 'Apply', r'button "Apply', 'up')
        check(r is not None, 'its Apply in the hero')
        c = a.text('computer', action='left_click', ref=r)
        check('Refused (final-action)' in c, f'the agent\'s click on Apply refused ({c[:80]})')
        check(person_click(a, t, r'button "Apply'), 'the person presses Apply')
        time.sleep(1.0)
        t = a.text('read_window', window_id='settings')
        cat = json.load(open(os.path.join(ROOT, 'assets/locales/en/settings.json')))
        title = cat['settings.style.trustTitle' if 'settings.style.trustTitle' in cat else 'style.trustTitle']
        check(title.split('{')[0][:20] not in t, 'the dialog is not in the tree')
        k = a.text('computer', action='key', text='Return')
        check('Refused (protected-dialog)' in k, f'Enter on the trust dialog refused ({k})')
        w = json.loads(a.text('windows_context'))['windows'][0]
        c = a.text('computer', action='left_click', coordinate=[w['x'] + w['w'] // 2 + 120, w['y'] + w['h'] // 2 + 40])
        check('Refused (person-only)' in c and c.startswith('ERROR: [person-only]'), f'a click on its OK refused: no level trusts a style ({c[:60]})')
        rec = json.load(open(os.path.join(home, '.local/share/lordos/themes/okminimal/install.json')))
        check(rec.get('trusted') is False, 'the theme is still untrusted')
    finally:
        a.close()


def px(rows, x, y):
    return tuple(rows[y][x * 3:x * 3 + 3])


def capture_paths():
    print('5. handsDeny is black in every capture path')
    a = Agent('monitor')
    # a socket of our own, so the tab has an app row with a switch on every computer: on one whose only sockets are
    # essential system services' (a runner with systemd-networkd and no NetworkManager) the tab had none
    own = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    own.bind(('127.0.0.1', 0))
    own.listen(1)
    try:
        t = a.text('find', window_id='monitor', query='Network')
        a.text('computer', action='left_click', ref=ref(t, r'tab "Network"'))
        time.sleep(1.5)
        t = a.text('read_window', window_id='monitor')
        # the first app row with a Rule switch, whatever it is on this computer (Machines on a PC with machines; another
        # app or LordOS's own component elsewhere, as on a Raspberry Pi): a wide, row-high clickable under the tabs. An
        # essential system service shows a dash instead of the switch and its "System" pill in the row's name: skipped
        # (QA ws174: the first row was one, and the check looked for a switch that isn't there)
        pills = set()
        for lang in ('en', 'es', 'pt'):
            try:
                pills.add(json.load(open(os.path.join(ROOT, f'assets/locales/{lang}/monitor.json')))['net.system'])
            except (OSError, KeyError, ValueError):
                pass
        m = None
        for _ in range(20):                                  # the tab samples the sockets every second or two
            for mm in re.finditer(r'clickable "([^"]*)" \[ref_\d+\] @(\d+),(\d+) (\d+)x(\d+)', t):
                if int(mm.group(4)) >= 250 and 30 <= int(mm.group(5)) <= 60 and int(mm.group(3)) > 150 \
                        and not any(re.search(rf'(^|\s){re.escape(p)}(\s|$)', mm.group(1)) for p in pills):
                    m = mm
                    break
            if m:
                break
            time.sleep(0.5)
            t = a.text('read_window', window_id='monitor')
        if m is None:
            print('  skipped: needs an app row with a Rule switch in Monitor → Network (none here, not even this test\'s own socket)')
            return
        check(m is not None, 'the Network tab\'s first row with a switch')
        rx, ry, rw, rh = (int(v) for v in m.groups()[1:])
        sx, sy = rx + rw - 21, ry + 20                       # its Rule switch (handsDeny)
        r = a.call('computer', action='screenshot', target='window:monitor')
        check(not r.get('isError'), 'a window holding handsDeny nodes is captured (no "The action failed.")')
        img = next((base64.b64decode(c['data']) for c in r['content'] if c['type'] == 'image'), None)
        meta = next((c['text'] for c in r['content'] if c['type'] == 'text'), '')
        mm = re.search(r'area at \((\d+), (\d+)\)', meta)
        if img and mm:
            w, h, rows = png_rgb(img)
            ox, oy = int(mm.group(1)), int(mm.group(2))
            check(px(rows, sx - ox, sy - oy) == (0, 0, 0), f'the rule switch is black in the window\'s capture {px(rows, sx - ox, sy - oy)}')
        w, h, rows = png_rgb(a.png())
        check(px(rows, sx, sy) == (0, 0, 0) and px(rows, sx - 9, sy - 4) == (0, 0, 0), f'and in the display\'s {px(rows, sx, sy)}')
        check(px(rows, rx + 80, sy) != (0, 0, 0), 'the rest of the row shows')
        # save: the same capture at full resolution in ~/Pictures/LordOS QA, with the same black areas
        qa = os.path.join(a.home, 'Pictures', 'LordOS QA')
        r = a.call('computer', action='screenshot', save='network tab')
        t = next((c['text'] for c in r['content'] if c['type'] == 'text'), '')
        f = os.path.join(qa, 'network tab.png')
        check(not r.get('isError') and 'Saved at full resolution' in t and os.path.exists(f), f'a screenshot saved ({t[-120:]})')
        if os.path.exists(f):
            fw, fh, frows = png_rgb(open(f, 'rb').read())
            check((fw, fh) == (w, h), f'saved at the display\'s own size ({fw}x{fh}, the agent\'s {w}x{h})')
            check(px(frows, sx, sy) == (0, 0, 0) and px(frows, sx - 9, sy - 4) == (0, 0, 0), 'the rule switch is black in the saved file too')
            check(px(frows, rx + 80, sy) != (0, 0, 0), 'and the rest of the row shows in it')
        r = a.call('computer', action='screenshot', save='network tab')
        t = next((c['text'] for c in r['content'] if c['type'] == 'text'), '')
        check('a file with that name exists' in t, 'never over an existing file')
        r = a.call('computer', action='screenshot', save='../escape')
        check(r.get('isError') and not os.path.exists(os.path.join(a.home, 'Pictures', 'escape.png')), 'save is never a path')
        # a zoom: the agent's image is grown (up to 4 times); the saved one is the region's own pixels, the switch black
        z = a.call('computer', action='zoom', region=[sx - 60, sy - 30, sx + 60, sy + 30], save='switch zoom.png')
        zi = next((base64.b64decode(c['data']) for c in z['content'] if c['type'] == 'image'), None)
        f = os.path.join(qa, 'switch zoom.png')
        if zi and os.path.exists(f):
            zw, zh, _ = png_rgb(zi)
            fw, fh, frows = png_rgb(open(f, 'rb').read())
            check(zw > fw and (fw, fh) == (120, 60), f'a zoom saved at the region\'s size ({fw}x{fh}; the agent\'s {zw}x{zh})')
            check(px(frows, 60, 30) == (0, 0, 0), 'the switch black in the saved zoom')
        else:
            check(False, 'a zoom saved')
    finally:
        own.close()
        a.close()


def zoom_edges():
    print('6. a window off the screen\'s edge, a sheet: screenshots and zooms')
    a = Agent('settings')
    try:
        w = json.loads(a.text('windows_context'))['windows'][0]
        c = a.text('computer', action='left_click_drag', start_coordinate=[w['x'] + w['w'] // 2, w['y'] + 16],
                   coordinate=[w['x'] + w['w'] // 2 + 420, w['y'] + 16])
        time.sleep(0.8)
        w = json.loads(a.text('windows_context'))['windows'][0]
        check(w['x'] + w['w'] > 1280, f'the window runs off the right edge ({c}; x {w["x"]} w {w["w"]})')
        r = a.call('computer', action='screenshot', target='window:settings')
        meta = next((c['text'] for c in r['content'] if c['type'] == 'text'), '')
        mm = re.search(r'(\d+)x(\d+) image of the desktop area at \((\d+), (\d+)\), (\d+)x(\d+) points', meta)
        check(mm is not None and int(mm.group(3)) + int(mm.group(5)) <= 1280, f'its screenshot is the part on the desktop ({meta[:80]})')
        if mm:
            iw, ih = int(mm.group(1)), int(mm.group(2))
            z = a.call('computer', action='zoom', region=[iw - 200, 40, iw, 240])
            check(not z.get('isError'), 'a zoom at its right edge works: ' + next((c['text'] for c in z['content'] if c['type'] == 'text'), '')[:60])
            z = a.call('computer', action='zoom', region=[iw - 100, 40, iw + 300, 240])
            check(not z.get('isError'), 'a zoom running past the edge: the part on the desktop')
        # the window's screenshot made its image the coordinate space ("Coordinates you give now are pixels of this
        # image"): a screenshot of the display gives the desktop's back before the drag that brings the window in
        a.png()
        d = a.text('computer', action='left_click_drag', start_coordinate=[w['x'] + 200, w['y'] + 16], coordinate=[w['x'] - 220, w['y'] + 16])
        time.sleep(0.8)
        w = json.loads(a.text('windows_context'))['windows'][0]
        check(w['x'] + w['w'] <= 1280, f'the window back on the screen ({d}; x {w["x"]} w {w["w"]})')
        t = a.text('find', window_id='settings', query='Wallpaper')
        a.text('computer', action='left_click', ref=ref(t, r'row "[^"]*Wallpaper"'))
        time.sleep(1.2)
        t = a.text('find', window_id='settings', query='Abstract')
        a.text('computer', action='left_click', ref=ref(t, r'clickable "Abstract'))
        time.sleep(1.2)
        a.text('computer', action='scroll', coordinate=[690, 500], scroll_direction='down', scroll_amount=5)
        time.sleep(0.8)
        t = a.text('find', window_id='settings', query='Autumn lake')
        a.text('computer', action='left_click', ref=ref(t, r'clickable "[^"]*Autumn lake'))
        time.sleep(1.5)
        t = a.text('read_window', window_id='settings')
        check('Download and use' in t or 'Use on desktop' in t, 'a wallpaper\'s sheet is open')
        r = a.call('computer', action='screenshot', target='window:settings')
        img = next((base64.b64decode(c['data']) for c in r['content'] if c['type'] == 'image'), None)
        meta = next((c['text'] for c in r['content'] if c['type'] == 'text'), '')
        mm = re.search(r'area at \((\d+), (\d+)\)', meta)
        m2 = re.search(r'button "Download and use[^"]*" \[ref_\d+\] @(\d+),(\d+) (\d+)x(\d+)', t)
        if img and mm and m2 and a.hook('frame output').startswith('ok'):
            w2, h2, rows = png_rgb(img)
            dw, dh, frame = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
            gx, gy = int(m2.group(1)) + 8, int(m2.group(2)) + int(m2.group(4)) // 2
            bx, by = gx - int(mm.group(1)), gy - int(mm.group(2))
            p, q = px(rows, bx, by), tuple(frame[(gy * dw + gx) * 3:(gy * dw + gx) * 3 + 3])
            # the button is the theme's accent (a strong colour, not the sheet's grey or the dimmed page behind it), and the
            # window's screenshot shows it as the display does
            check(max(p) - min(p) > 80 and all(abs(p[i] - q[i]) < 24 for i in range(3)),
                  f'the sheet is in the window\'s screenshot (its accent button {p}, on the display {q})')
            ox, oy = int(m2.group(1)) - int(mm.group(1)), int(m2.group(2)) - int(mm.group(2))
            z = a.call('computer', action='zoom', region=[max(0, ox - 100), max(0, oy - 80), ox + 200, oy + 80])
            check(not z.get('isError'), 'a zoom over the sheet works')
        else:
            check(False, 'the sheet in the window\'s screenshot')
    finally:
        a.close()


def agent_cursor():
    print('7. the agent\'s cursor in human mode')
    a = Agent('monitor')
    try:
        check('"effective":"human"' in a.text('hands_mode', mode='human'), 'hands_mode human')
        a.hook('ptr 900 650')                                # the person's pointer, somewhere else
        t = a.text('find', window_id='monitor', query='Processes')
        m = re.search(r'tab "Processes" \[(ref_\d+)\][^@\n]*@(\d+),(\d+) (\d+)x(\d+)', t)
        check(m is not None, 'a tab to click')
        tx, ty = int(m.group(2)) + int(m.group(4)) // 2, int(m.group(3)) + int(m.group(5)) // 2
        import threading
        a.hook('frame output')
        w, h, d = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
        def violet(x0, y0, x1, y1):
            n = 0
            for y in range(max(0, y0), min(h, y1)):
                for x in range(max(0, x0), min(w, x1)):
                    p = d[(y * w + x) * 3:(y * w + x) * 3 + 3]
                    if 120 < p[0] < 165 and 70 < p[1] < 115 and p[2] > 215:
                        n += 1
            return n
        base_all, base_near = violet(0, 60, w, h), violet(tx - 10, ty - 10, tx + 140, ty + 60)
        # its idle look is dimmer (opacity 0.75): violet-ish over whatever is under it, not the opaque colour
        def violetish(d, x0, y0, x1, y1):
            n = 0
            for y in range(max(0, y0), min(h, y1)):
                for x in range(max(0, x0), min(w, x1)):
                    p = d[(y * w + x) * 3:(y * w + x) * 3 + 3]
                    if p[2] > p[0] + 40 and p[2] > p[1] + 80 and p[0] > p[1] + 15:
                        n += 1
            return n
        loose_near = violetish(d, tx - 10, ty - 10, tx + 140, ty + 60)
        res = {}
        th = threading.Thread(target=lambda: res.setdefault('c', a.text('computer', action='left_click', ref=m.group(1))))
        t0 = time.time()
        th.start()
        time.sleep(0.15)
        a.hook('frame output')
        th.join()
        took = time.time() - t0
        w, h, d = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
        mid = violet(0, 60, w, h) - base_all
        check(mid > 40, f'the cursor on the display while it glides ({mid} more violet pixels)')
        check(took >= 0.3, f'the click came after the glide ({took:.2f} s)')
        check(not res.get('c', '').startswith('ERROR'), f'the click landed ({res.get("c")})')
        a.hook('frame output')
        w, h, d = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
        near = violet(tx - 10, ty - 10, tx + 140, ty + 60) - base_near
        check(near > 40, f'it rests where it clicked ({near})')
        sw, sh, rows = png_rgb(a.png())
        cnt = 0
        for y in range(max(0, ty - 10), min(sh, ty + 60)):
            for x in range(max(0, tx - 10), min(sw, tx + 140)):
                p = rows[y][x * 3:x * 3 + 3]
                if 120 < p[0] < 165 and 70 < p[1] < 115 and p[2] > 215:
                    cnt += 1
        check(cnt < 10, f'the agent\'s own screenshot never shows it ({cnt})')
        t = a.text('read_window', window_id='monitor', filter='interactive')
        check(re.search(r'tab "Processes" \[ref_\d+\] \{selected\}', t) is not None, 'Processes is the tab shown')
        check('reported' not in t, 'the cursor\'s label is not in the agent\'s tree')
        check(a.hook('where') == 'ok 900 650', f'the person\'s pointer never moved ({a.hook("where")})')
        time.sleep(3.2)                                      # (the person's move above pauses an agent for 3 s)
        k = a.text('computer', action='left_click', ref=m.group(1), mode='machine')
        check(not k.startswith('ERROR'), 'one call in machine mode')
        check(a.hook('where') == 'ok 900 650', 'nor for a machine-mode click')
        a.hook('ptr 905 650')                                # the person moves: their pointer from where they left it
        check(a.hook('where') == 'ok 905 650', 'the person\'s next move takes it from where they left it')
        # it stays: seconds after its last action (past its 4 s idle time and the dimming), still where it clicked
        time.sleep(6.0)
        a.hook('ptr 900 650')                                # (a frame for the idle desktop to paint)
        time.sleep(0.3)
        a.hook('frame output')
        w, h, d = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
        idle = violetish(d, tx - 10, ty - 10, tx + 140, ty + 60) - loose_near
        check(idle > 40, f'6 s after its last action the cursor is still drawn where it acted ({idle} violet pixels)')
        # the person's Stop on the banner ends the session: the cursor fades out and is gone
        y = 23
        row = [d[(y * w + x) * 3:(y * w + x) * 3 + 3] for x in range(w)]
        purple = [x for x, p in enumerate(row) if p[0] > 150 and p[1] < 130 and p[2] > 190]
        white = [x for x, p in enumerate(row) if purple and purple[0] <= x <= purple[-1] + 40 and p[0] > 240 and p[1] > 240 and p[2] > 240]
        check(bool(white), 'the banner\'s Stop')
        sx = (white[-1] + max(x for x in white if x > white[-1] - 50)) // 2 if white else w // 2
        for cmd in (f'ptr {sx} {y}', 'btn 0 1', 'btn 0 0'):
            a.hook(cmd)
        time.sleep(1.0)
        check('stopped the agent' in a.text('windows_context'), 'Stop (the person\'s click) stops the agent')
        a.hook('ptr 900 650')
        time.sleep(0.3)
        a.hook('frame output')
        w, h, d = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
        gone = violetish(d, tx - 10, ty - 10, tx + 140, ty + 60) - loose_near
        check(gone < 10, f'after Stop the cursor is gone ({gone})')
    finally:
        a.close()


def theme_switch_cursor():
    print('8. a theme switch while the agent is connected: its cursor comes back')
    a = Agent('settings')
    try:
        check('"effective":"human"' in a.text('hands_mode', mode='human'), 'hands_mode human')
        t = a.text('find', window_id='settings', query='Appearance')
        a.text('computer', action='left_click', ref=ref(t, r'row "Appearance"'), mode='machine')
        time.sleep(1.0)
        t, r = scroll_find(a, 'Classic', r'(?:clickable|button) "Classic', 'down', mode='machine')
        check(r is not None, 'the Classic card')
        # the card is found as soon as a strip of it shows at the page's bottom edge, where its middle can be under the
        # Dock: Hands refuses that click ("obscured"), the style was never picked and no Apply showed (ws227: the page
        # got a line taller with the wrapping-row fix of #328). As in 4: scroll it up into the open and look again
        c = ''
        for _ in range(4):
            c = a.text('computer', action='left_click', ref=r, mode='machine')
            if 'obscured' not in c:
                break
            a.text('computer', action='scroll', coordinate=[690, 420], scroll_direction='down', scroll_amount=3, mode='machine')
            time.sleep(0.4)
            t, r = scroll_find(a, 'Classic', r'(?:clickable|button) "Classic', 'down', mode='machine')
        check('obscured' not in c, f'the Classic card selected ({c[:60]})')
        time.sleep(1.0)
        t, r = scroll_find(a, 'Apply', r'button "Apply', 'up', mode='machine')
        check(r is not None, 'its Apply')
        # (0.8.9.6.3) Apply is final: the agent's click is refused, the person's switches the desktop while the agent is
        # connected (its cursor must come back in the new shell)
        c = a.text('computer', action='left_click', ref=r, mode='machine')
        check('Refused (final-action)' in c, f'the agent\'s click on Apply refused ({c[:80]})')
        check(person_click(a, t, r'button "Apply'), 'the person presses Apply')
        ok = False
        for _ in range(40):
            time.sleep(0.5)
            try:
                st = json.loads(open(os.path.join(a.dir, 'home', '.config', 'lordos', 'settings.json')).read())
            except Exception:
                st = {}
            if st.get('theme') == 'classic':
                ok = True
                break
        check(ok, 'the desktop is now Classic')
        time.sleep(4.0)                                        # the new shell up
        a.hook('frame output')
        w, h, d = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
        # the agent's cursor (violet) around the point the agent hovers next
        TX, TY, R = 200, 300, 48
        def violet():
            n = 0
            for y in range(max(0, TY - R), min(h, TY + R)):
                for x in range(max(0, TX - R), min(w, TX + R)):
                    p = d[(y * w + x) * 3:(y * w + x) * 3 + 3]
                    if 120 < p[0] < 165 and 70 < p[1] < 115 and p[2] > 215:
                        n += 1
            return n
        base = violet()
        import threading
        res = {}
        th = threading.Thread(target=lambda: res.setdefault('c', a.text('computer', action='hover', coordinate=[TX, TY])))
        th.start()
        # The cursor is looked for where the hover takes it, in every frame from the call's start until a little after
        # its end. Before: violet pixels on the whole display, in one frame 0.15 s into the call, against a frame from
        # before it. When the new shell had already drawn the cursor where it was left (it often has, 4 s after the
        # switch), moving it added no violet pixel and the check failed with the cursor in plain sight ("-4 more violet
        # pixels": 2 runs in 4 on a busy machine, with or without the change under test).
        seen, t0, done_at = [], time.time(), None
        while time.time() - t0 < 10.0:
            a.hook('frame output')
            w, h, d = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
            seen.append((round(time.time() - t0, 2), violet() - base))
            if not th.is_alive():
                if done_at is None:
                    done_at = time.time()
                elif time.time() - done_at > 0.6:
                    break
            time.sleep(0.05)
        th.join()
        mid = max(v for _, v in seen)
        if os.environ.get('HANDS_E2E_SHOW'):
            print('  cursor samples', base, seen)
        check(not res.get('c', '').startswith('ERROR'), f'the next action runs ({res.get("c")})')
        check(mid > 10, f'the agent\'s cursor on the display again after the switch, where the agent points ({mid} more violet pixels there)')
        # the new shell's own start (its refreshes and timers) is the shell's, not the agent's, even though the agent's
        # click switched to it (BUG-10 of the 0.8.9.6.2 QA: "hands: claude admin other refused" in bursts after it)
        try:
            log = open(os.path.join(a.dir, 'home', '.cache', 'lordos', 'shell.log'), errors='replace').read()
        except OSError:
            log = ''
        after = log[log.rfind('themes/classic/'):] if 'themes/classic/' in log else ''
        n = after.count('refused (an AI agent\'s input)') + len(re.findall(r'hands: \S+ admin \S+ refused \(', after))
        check(after != '' and n == 0, f'nothing of the new shell\'s own start refused as the agent\'s ({n})')
    finally:
        a.close()


def window_popup():
    print('9. a window\'s screenshot holds its own open pop-up (Settings → AI → Voice → Language), set_value by label')
    a = Agent('settings')
    try:
        t = a.text('read_window', window_id='settings', filter='interactive')
        a.text('computer', action='left_click', ref=ref(t, r'textfield "Search"'))
        a.text('computer', action='type', text='voice')
        time.sleep(0.8)
        t = a.text('read_window', window_id='settings', filter='interactive')
        a.text('computer', action='left_click', ref=ref(t, r'row "AI"'))
        time.sleep(1.0)
        t = a.text('read_window', window_id='settings', filter='interactive')
        r = ref(t, r'clickable "Voice \d')
        if r:
            a.text('computer', action='left_click', ref=r)
            time.sleep(1.0)
        t = a.text('read_window', window_id='settings', filter='interactive')
        r = ref(t, r'clickable "✓ (?:Spanish|English)')
        if r:
            a.text('computer', action='left_click', ref=r)
            time.sleep(1.0)
            t = a.text('read_window', window_id='settings', filter='interactive')
            r = ref(t, r'button "Its voices')
            if r:
                a.text('computer', action='left_click', ref=r)
                time.sleep(1.2)
        m = None
        for _ in range(5):
            t = a.text('read_window', window_id='settings', filter='interactive')
            m = re.search(r'combobox [^\n]*\[(ref_\d+)\]', t)
            if m:
                break
            a.text('computer', action='scroll', coordinate=[700, 400], scroll_direction='down', scroll_amount=5)
            time.sleep(0.6)
        if not m:
            # the Voice page is reached through an installed voice's language (Spanish or English); a computer with
            # none (a fresh Raspberry Pi) has no way there: said, not failed
            print('  skipped: no voice installed here, so no Voice page with its Language pop-up (install one to run case 9)')
            return
        def size():
            r = a.call('computer', action='screenshot', target='window:settings')
            txt = ' '.join(c.get('text', '') for c in r['content'] if c['type'] == 'text')
            mm = re.search(r'(\d+)x(\d+) points', txt)
            return (int(mm.group(1)), int(mm.group(2))) if mm else (0, 0)
        closed = size()
        a.text('computer', action='left_click', ref=m.group(1))
        time.sleep(0.8)
        opened = size()
        # the list hangs below the pop-up, past the window's bottom edge here: the capture grows to hold it
        check(opened[1] > closed[1] or opened[0] > closed[0], f'the open list is in the window\'s screenshot ({closed} → {opened})')
        sv = a.text('set_value', ref=m.group(1), value='english')
        check(not sv.startswith('ERROR'), f'set_value picks an option by its label, case ignored ({sv[:80]})')
        time.sleep(0.6)
        t = a.text('read_window', window_id='settings', filter='interactive')
        check(re.search(r'combobox [^\n]*value="English"', t) is not None, 'and the pop-up says English')
    finally:
        a.close()


def amber(p):
    return p[0] > 220 and 140 < p[1] < 200 and p[2] < 90


def handoff():
    print('10. passing the turn (handoff)')
    a = Agent('notes')
    try:
        check(not a.text('windows_context').startswith('ERROR'), 'the agent acts')
        a.send('handoff', message='Sign in to pCloud, then press Done', detect='none', timeout=60)
        time.sleep(1.5)
        check(a.hook('frame output').startswith('ok'), 'the display\'s picture')
        w, h, px = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
        at = lambda x, y: px[(y * w + x) * 3:(y * w + x) * 3 + 3]
        rows = [y for y in range(0, min(h, 320)) if sum(1 for x in range(w) if amber(at(x, y))) > 30]
        check(len(rows) > 10, f'the Your turn card is on the display, amber ({len(rows)} rows)')
        pill = sum(1 for x in range(w) if (lambda p: p[0] > 150 and p[1] < 130 and p[2] > 190)(at(x, 23)))
        check(pill > 100, f'the violet pill stays during the turn, waiting ({pill} px on its row)')
        check(not rows or rows[0] > 40, f'the card below the pill (its top at {rows[0] if rows else None})')
        # "Done, continue": the amber button at the card's bottom right (amber there, not at the card's left side)
        left = (w - 520) // 2 + 40
        btn = [y for y in rows if not amber(at(left, y)) and sum(1 for x in range(w // 2, w) if amber(at(x, y))) > 40]
        bx = by = None
        if btn:
            by = btn[len(btn) // 2]
            xs = [x for x in range(w // 2, w) if amber(at(x, by))]
            bx = (xs[0] + xs[-1]) // 2
        check(by is not None, f'its Done, continue button ({bx},{by})')
        # the person's click on it (a real pointer through the test hooks)
        for cmd in (f'ptr {bx or w // 2} {by or 100}', 'btn 0 1', 'btn 0 0'):
            a.hook(cmd)
        t = a.answer_text()
        check(t.startswith('done:'), f'the person\'s Done ends the turn as done ({t[:80]})')
        time.sleep(0.5)
        a.hook('frame output')
        w, h, px = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
        rows = [y for y in range(0, min(h, 320)) if sum(1 for x in range(w) if amber(at(x, y))) > 30]
        check(len(rows) < 3, f'the card is gone ({len(rows)} amber rows)')
        t = a.text('windows_context')
        check('"id":"notes"' in t, f'the agent goes on at once ({t[:60]})')
        # nobody answers: the timeout
        t0 = time.time()
        t = a.text('handoff', message='Approve it on your phone', detect='none', timeout=10)
        check(t.startswith('timeout:') and 9 <= time.time() - t0 <= 25, f'a turn nobody answers ends at its timeout ({t[:60]}, {time.time() - t0:.0f} s)')
        check(a.text('handoff', message='1\n2\n3\n4\n5\n6\n7').startswith('ERROR'), 'a message of seven steps refused')
    finally:
        a.close()


def card_rows(px, w, h):
    at = lambda x, y: px[(y * w + x) * 3:(y * w + x) * 3 + 3]
    return [y for y in range(h) if sum(1 for x in range(0, w, 2) if amber(at(x, y))) > 15]


def card_box(px, w, h):
    """the Your turn card: its amber border's rows and columns"""
    at = lambda x, y: px[(y * w + x) * 3:(y * w + x) * 3 + 3]
    rows = card_rows(px, w, h)
    if not rows:
        return None
    # the card's own rows: from its top border down to its bottom border (its sides are amber on every row between)
    y0 = rows[0]
    # its side borders: the columns amber on every row a little below the rounded corners (a lone amber spot beside the
    # card, such as a window's yellow minimize light, is not a border)
    ys = range(y0 + 20, min(h, y0 + 40))
    sides = [x for x in range(w) if all(amber(at(x, y)) for y in ys)]
    if not sides:
        return None
    left = sides[0]
    y1 = y0 + 20
    while y1 + 1 < h and any(amber(at(x, y1 + 1)) for x in range(left, left + 3)):
        y1 += 1
    return (left, y0, sides[-1], y1 + 14)


def dump(a, name):
    """HANDS_E2E_DUMPDIR: keep the display's last picture as <name>.ppm there (to look at a failure)"""
    d = os.environ.get('HANDS_E2E_DUMPDIR')
    if d:
        shutil.copy(os.path.join(a.dir, 'lordos-test-frame-output.ppm'), os.path.join(d, name + '.ppm'))


def click(a, x, y):
    for cmd in (f'ptr {x} {y}', 'btn 0 1', 'btn 0 0'):
        a.hook(cmd)


def lend_window():
    print('11. lending a window (handoff grant)')
    a = Agent('settings')
    try:
        t = a.text('read_window', window_id='settings', filter='interactive')
        r = ref(t, r'row "[^"]*Network"')
        check(r is not None, 'Settings → Network in the sidebar')
        a.text('computer', action='left_click', ref=r)
        time.sleep(1.0)
        before = a.text('read_window', window_id='settings', filter='interactive')
        nb = before.count('\n')
        a.send('handoff', message='Press Let Claude prepare this window', window_id='settings', grant=True, detect='none', timeout=60)
        time.sleep(1.5)
        a.hook('frame output')
        w, h, px = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
        at = lambda x, y: px[(y * w + x) * 3:(y * w + x) * 3 + 3]
        box = card_box(px, w, h)
        check(box is not None, f'the Your turn card ({box})')
        # the lend button: an amber outline at the card's left (Done is at its right)
        by = None
        if box:
            x0 = box[0] + 12
            lines = [y for y in range(box[1] + 40, box[3] - 4) if sum(1 for x in range(x0, x0 + 180) if amber(at(x, y))) > 120]
            if lines:
                grp = [lines[0]]
                for y in lines[1:]:
                    if y - grp[-1] > 40:
                        break
                    grp.append(y)
                by = (grp[0] + grp[-1]) // 2
        check(by is not None, f'its Let Claude prepare this window button (y {by})')
        click(a, (box[0] + 60) if box else w // 2, by or 200)
        t = a.answer_text()
        check(t.startswith('granted:') and 'settings' in t, f'the person\'s click lends it ({t[:90]})')
        after = a.text('read_window', window_id='settings', filter='interactive')
        check(after.count('\n') > nb, f'the Network page is read now ({nb} → {after.count(chr(10))} lines)')
        no_leak(after, 'the lent page')
        check('hunter' not in after and 'password"' not in after.lower() or 'protected' in after, 'no password value in it')
        fm = re.search(r'\[(ref_\d+)\][^\n]*\{[^}]*final', after)
        if fm:
            c = a.text('computer', action='left_click', ref=fm.group(1))
            check(c.startswith('ERROR') and 'final-action' in c, f'a final control refused ({c[:80]})')
        else:
            print('  skipped: no final control on this headless Network page')
        tf = re.search(r'textfield [^\n]*\[(ref_\d+)\]', after.split('Search', 1)[-1])
        if tf:
            a.text('computer', action='left_click', ref=tf.group(1))
            k = a.text('computer', action='key', text='Return')
            check('grant-key' in k, f'Enter in a field of the lent window refused ({k[:60]})')
        else:
            print('  skipped: no text field on this headless Network page')
        st = a.text('windows_context')
        check(not st.startswith('ERROR'), 'the agent goes on in other windows')
        # Take back: the pill's white button at its right (a pointer move first: the idle desktop paints a frame for it)
        a.hook('ptr 640 700')
        time.sleep(0.4)
        a.hook('frame output')
        w, h, px = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
        if os.environ.get('HANDS_E2E_DUMP'): shutil.copy(os.path.join(a.dir, 'lordos-test-frame-output.ppm'), os.environ['HANDS_E2E_DUMP'])
        # the pill's second row (the lent window): Take back is its white button at the right
        ys = [y for y in range(42, 95) if sum(1 for x in range(w // 2, w) if tuple(at(x, y)) == (255, 255, 255)) > 40]
        check(bool(ys), 'the pill says the lent window, with Take back')
        if ys:
            y = (ys[0] + ys[-1]) // 2
            xs = [x for x in range(w // 2, w) if tuple(at(x, y)) == (255, 255, 255)]
            click(a, (xs[0] + xs[-1]) // 2 if xs else w // 2, y)
            time.sleep(0.8)
        gone = a.text('read_window', window_id='settings', filter='interactive')
        check(gone.count('\n') <= nb + 1, f'taken back: the page is hidden again ({gone.count(chr(10))} lines)')
    finally:
        a.close()


def lend_app():
    print('11b. a person-only app opened and lent at the person\'s press (handoff app)')
    # LORD_TEST_BACKUP: a private desktop has no session user, so no Backups; the test build starts it in the demo home
    a = Agent('notes', qa={'LORD_TEST_BACKUP': '1'})
    try:
        r = a.text('open_app', app='backup')
        check(r.startswith('ERROR') and 'hidden-from-agent' in r and 'app:' in r, f'open_app on Backups refused, saying to use handoff app ({r[:90]})')
        a.send('handoff', message='Press Open Backups and let me prepare it', app='Backups', grant=True, detect='none', timeout=60)
        time.sleep(1.5)
        a.hook('frame output')
        w, h, px = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
        dump(a, 'lend-app')
        at = lambda x, y: px[(y * w + x) * 3:(y * w + x) * 3 + 3]
        box = card_box(px, w, h)
        check(box is not None, f'the Your turn card ({box})')
        by = None
        if box:
            x0 = box[0] + 12
            lines = [y for y in range(box[1] + 40, box[3] - 4) if sum(1 for x in range(x0, x0 + 180) if amber(at(x, y))) > 120]
            if lines:
                grp = [lines[0]]
                for y in lines[1:]:
                    if y - grp[-1] > 40:
                        break
                    grp.append(y)
                by = (grp[0] + grp[-1]) // 2
        check(by is not None, f'its Open Backups button (y {by})')
        click(a, (box[0] + 60) if box else w // 2, by or 200)
        t = a.answer_text()
        m = re.search(r'lent you window (\S+) ', t)
        check(t.startswith('granted:') and m is not None and m.group(1).startswith('backup'), f'the person\'s click opens Backups and lends it ({t[:90]})')
        if m:
            rd = a.text('read_window', window_id=m.group(1), filter='interactive')
            check(not rd.startswith('ERROR') and rd.count('\n') > 3, f'the lent Backups window is read ({rd.count(chr(10))} lines)')
            no_leak(rd, 'the lent Backups window')
            if os.environ.get('HANDS_E2E_SHOW'): print(rd)
            # (ws186 QA) inside the lent window its non-final controls are the agent's: a plain text field takes
            # set_value and a click; a {final} control stays the person's (final-action, never hidden-from-agent)
            # (0.8.10.6) the window opens on its jobs, with no field: New Job…, which is not a final control, opens a sheet that has one
            fm = re.search(r'\[(ref_\d+)\][^\n]*\{[^}\n]*final', rd)
            check(fm is not None, 'a {final} control in the lent Backups window')
            if fm:
                c = a.text('computer', action='left_click', ref=fm.group(1))
                check(c.startswith('ERROR') and 'final-action' in c, f'a final control refused as final-action ({c[:80]})')
            nj = re.search(r'button "\+? ?New Job[^"]*"[^\n]*\[(ref_\d+)\](?![^\n]*\{[^}\n]*final)', rd)
            check(nj is not None, 'New Job, not a final control')
            sheet = ''
            if nj:
                c = a.text('computer', action='left_click', ref=nj.group(1))
                check(not c.startswith('ERROR'), f'a click on it works ({c[:80]})')
                time.sleep(1)
                sheet = a.text('read_window', window_id=m.group(1), filter='interactive')
                no_leak(sheet, "a new job's sheet")
                if os.environ.get('HANDS_E2E_SHOW'): print(sheet)
            tf = re.search(r'textfield [^\n]*\[(ref_\d+)\](?![^\n]*\{[^}\n]*final)', sheet)
            check(tf is not None, 'a text field in the lent Backups window')
            if tf:
                sv = a.text('set_value', ref=tf.group(1), value='e2e-backup')
                check(not sv.startswith('ERROR'), f'set_value on it works ({sv[:80]})')
                again = a.text('read_window', window_id=m.group(1), filter='interactive')
                check('value="e2e-backup"' in again, 'the field holds the value now')
                c = a.text('computer', action='left_click', ref=tf.group(1))
                check(not c.startswith('ERROR'), f'a click on it works ({c[:80]})')
    finally:
        a.close()


def mark_menu():
    print('12. the marker over an open context menu')
    a = Agent('files')
    try:
        t = a.text('read_window', window_id='', filter='interactive')
        # the demo home's Downloads folder in the icon grid (not the sidebar's row: x past the sidebar)
        m = next((mm for mm in re.finditer(r'(?:clickable|row) "(Downloads)" \[(ref_\d+)\](?: \{[^}]*\})? @(\d+),', t) if int(mm.group(3)) > 300), None)
        check(m is not None, 'a folder in Files')
        name = m.group(1) if m else ''
        a.text('computer', action='right_click', ref=m.group(2) if m else 'ref_1')
        time.sleep(0.8)
        t = a.text('read_window', window_id='', filter='interactive')
        mt = re.search(r'menuitem "Move to Trash[^"]*"[^\n]*\[(ref_\d+)\][^\n]*@(\d+),(\d+) (\d+)x(\d+)', t)
        check(mt is not None, 'its context menu, Move to Trash')
        if not mt:
            return
        # the ring only where the agent could click, on the turn's window: never over the banner (the system band)
        r = a.text('handoff', message='Press the marked button', point_coordinate=[640, 20], detect='none', timeout=10)
        check(r.startswith('ERROR') and 'Refused' in r, f'a marker over the system band (the banner) refused ({r[:70]})')
        a.text('computer', action='hover', ref=mt.group(1))
        x, y, bw, bh = (int(mt.group(i)) for i in range(2, 6))
        a.send('handoff', message='Press the marked Move to Trash', point_ref=mt.group(1), detect='none', timeout=60)
        time.sleep(1.5)
        a.hook('frame output')
        w, h, px = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
        at = lambda x_, y_: px[(y_ * w + x_) * 3:(y_ * w + x_) * 3 + 3]
        ring = sum(1 for yy in range(max(0, y - 16), min(h, y + bh + 16)) for xx in range(max(0, x - 16), min(w, x + bw + 16)) if amber(at(xx, yy)))
        check(ring > 60, f'the amber ring at the item ({ring} px)')
        box = card_box(px, w, h)
        check(box is not None and not (box[0] < x + bw and box[2] > x and box[1] < y + bh and box[3] > y), f'one card, off the marker ({box})')
        def done_at(px):
            # the Done button: the rows holding one amber run 60 to 200 px long (the card's borders are longer or 2 px,
            # the theme's gold icons shorter); its middle, and how many amber pixels ring it within 12 px outside it
            atp = lambda x_, y_: px[(y_ * w + x_) * 3:(y_ * w + x_) * 3 + 3]
            hits = []
            for yy in range(0, min(h, 500)):
                run = 0
                for xx in range(w):
                    if amber(atp(xx, yy)):
                        run += 1
                        continue
                    if 60 <= run <= 200:
                        hits.append((yy, xx - run, xx - 1))
                    run = 0
            if not hits:
                return None, None, 0
            # the blocks of such rows near the lowest one: the ring's edges (once it marks Done) and the button, the tallest
            blocks = [[hits[-1]]]
            for r_ in reversed(hits[:-1]):
                if blocks[-1][-1][0] - r_[0] > 2:
                    if hits[-1][0] - r_[0] > 70:
                        break
                    blocks.append([])
                blocks[-1].append(r_)
            blk = max(blocks, key=lambda b: max(q[0] for q in b) - min(q[0] for q in b))
            y0, y1 = min(r_[0] for r_ in blk), max(r_[0] for r_ in blk)
            x0, x1 = min(r_[1] for r_ in blk), max(r_[2] for r_ in blk)
            ring = sum(1 for yy in range(max(0, y0 - 12), min(h, y1 + 13)) for xx in range(max(0, x0 - 12), min(w, x1 + 13))
                       if not (x0 - 2 <= xx <= x1 + 2 and y0 - 2 <= yy <= y1 + 2) and amber(atp(xx, yy)))
            return (x0 + x1) // 2, (y0 + y1) // 2, ring
        dump(a, 'mark-begun')
        bx0, by0, dsize0 = done_at(px)
        # (an agent's click can't land meanwhile: every agent call but handoff is refused during the turn, hands-test; and
        # what is delivered for an agent never counts as the press: hands-test's "marker:" checks)
        # the person presses the marked item: the menu stayed open when the turn began, so the file goes to the Trash
        click(a, x + bw // 2, y + bh // 2)
        time.sleep(1.0)
        a.hook('frame output')
        w, h, px = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
        ring3 = sum(1 for yy in range(max(0, y - 16), min(h, y + bh + 16)) for xx in range(max(0, x - 16), min(w, x + bw + 16)) if amber(at(xx, yy)))
        check(ring3 < 20, f'the person\'s press: the ring leaves the item ({ring3} px)')
        dump(a, 'mark-pressed')
        bx, by, dsize = done_at(px)
        check(dsize > dsize0 + 150, f'and the same ring now marks Done (amber around it: {dsize0} → {dsize} px)')
        click(a, bx or w // 2, by or 100)
        t = a.answer_text()
        check(t.startswith('done:'), f'the person\'s Done ({t[:60]})')
        check('pressed the marked control first' in t, f'the answer says the marked control was pressed ({t[-60:]})')
        t = a.text('read_window', window_id='', filter='all')
        still = [mm for mm in re.finditer(r'(?:clickable|row) "Downloads" \[ref_\d+\](?: \{[^}]*\})? @(\d+),', t) if int(mm.group(1)) > 300]
        check(bool(name) and not still, f'the menu stayed open at the turn: the person\'s click on the marked item moved {name} to the Trash')
    finally:
        a.close()


def cursor_eye():
    print('13. the banner\'s eye hides the agent\'s idle cursor')
    a = Agent('monitor')
    try:
        a.text('hands_mode', mode='human')
        a.hook('ptr 900 650')
        t = a.text('find', window_id='monitor', query='Processes')
        m = re.search(r'tab "Processes" \[(ref_\d+)\][^@\n]*@(\d+),(\d+) (\d+)x(\d+)', t)
        check(m is not None, 'a tab to click')
        if not m:
            return
        tx, ty = int(m.group(2)) + int(m.group(4)) // 2, int(m.group(3)) + int(m.group(5)) // 2

        def frame():
            a.hook('ptr 900 650')
            time.sleep(0.3)
            a.hook('frame output')
            return ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))

        def violetish(img):
            w, h, d = img
            n = 0
            for y in range(max(0, ty - 10), min(h, ty + 60)):
                for x in range(max(0, tx - 10), min(w, tx + 140)):
                    p = d[(y * w + x) * 3:(y * w + x) * 3 + 3]
                    if p[2] > p[0] + 40 and p[2] > p[1] + 80 and p[0] > p[1] + 15:
                        n += 1
            return n
        base = violetish(frame())
        time.sleep(3.2)
        c = a.text('computer', action='left_click', ref=m.group(1))
        check(not c.startswith('ERROR'), f'the agent clicks ({c[:50]})')
        img = frame()
        shown = violetish(img) - base
        check(shown > 40, f'its cursor rests where it clicked ({shown})')
        # the eye: the translucent button left of the fold and Stop in the banner's row
        w, h, d = img
        y = 23
        row = [d[(y * w + x) * 3:(y * w + x) * 3 + 3] for x in range(w)]
        purple = [x for x, p in enumerate(row) if p[0] > 150 and p[1] < 130 and p[2] > 190]
        white = [x for x, p in enumerate(row) if purple and purple[0] <= x <= purple[-1] + 40 and p[0] > 240 and p[1] > 240 and p[2] > 240]
        # Stop's left edge: its white run from the right, through the gaps of its own letters (the eye's white glyph, left
        # of it, is further off)
        stop_left = None
        if white:
            stop_left = white[-1]
            for x in reversed(white):
                if stop_left - x > 8:
                    break
                stop_left = x
        check(stop_left is not None, f'the banner\'s Stop (left edge {stop_left})')
        # (2026-12-04: the fold button, 28 wide, is between the eye and Stop)
        ex = (stop_left or w // 2) - 10 - 28 - 10 - 14
        click(a, ex, y)
        time.sleep(1.0)
        hidden = violetish(frame()) - base
        dump(a, 'eye-hidden')
        check(hidden < 10, f'the person\'s press on the eye: the idle cursor is gone ({hidden})')
        check(a.hook('where').startswith('ok'), 'the person\'s pointer is theirs')
        time.sleep(3.2)                                      # (the person's click above pauses an agent for 3 s)
        c = a.text('computer', action='left_click', ref=m.group(1))
        check(not c.startswith('ERROR'), f'the agent acts again ({c[:50]})')
        back = violetish(frame()) - base
        check(back > 40, f'its next action shows the cursor again by itself ({back})')
    finally:
        a.close()


def mail_add_account(a, x, y, w, h):
    """Mail's primary Add Account button in its empty message list, on the display's picture: below the title band, the
    widest block of rows where one run of a saturated (accent) colour, with its white label, starts and ends at the same
    columns (the sidebar's selected row is narrower, the search band spans the window, New Message is smaller); its
    centre in desktop coordinates, or None. Waits up to 6 s for it to be drawn."""
    t0 = time.time()
    while True:
        if a.hook('frame output').startswith('ok'):
            fw, fh, px = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
            x0, x1 = max(0, x), min(fw, x + w)
            boxes, open_ = [], []                        # open_: [left, width, top, bottom] still growing
            for yy in range(max(0, y + 90), min(fh, y + h - 4)):
                # a run: accent pixels, and inside it the label's white and its anti-aliased edges (light), with gaps
                # of at most 3 columns
                runs, run, start, gap = [], 0, 0, 0
                for xx in range(x0, x1 + 1):
                    hit = False
                    if xx < x1:
                        o = (yy * fw + xx) * 3
                        r, g, b = px[o], px[o + 1], px[o + 2]
                        hit = max(r, g, b) - min(r, g, b) > 80 or (run > 0 and min(r, g, b) > 150)
                    if hit:
                        if not run:
                            start = xx
                        run, gap = xx - start + 1, 0
                    elif run:
                        gap += 1
                        if gap > 3 or xx == x1:
                            if 60 <= run <= w // 2:
                                runs.append((start, run))
                            run, gap = 0, 0
                grown = []
                for bx in open_:
                    m = next((r for r in runs if abs(r[0] - bx[0]) <= 3 and abs(r[1] - bx[1]) <= 6), None)
                    if m:
                        runs.remove(m)
                        bx[3] = yy
                        grown.append(bx)
                    else:
                        boxes.append(bx)
                open_ = grown + [[r[0], r[1], yy, yy] for r in runs]
            boxes += open_
            boxes = [bx for bx in boxes if 18 <= bx[3] - bx[2] + 1 <= 60]
            if boxes:
                bx = max(boxes, key=lambda b: b[1])
                return (bx[0] + bx[1] // 2, (bx[2] + bx[3]) // 2)
        if time.time() - t0 > 6:
            return None
        time.sleep(0.5)


def isolated_deny():
    print('14. an isolated app\'s handsDeny sheet (Mail\'s Add Account) refuses the agent\'s click and keys')
    # the isolated app finds its assets from lord-server's folder (build/../assets, as installed): in a source tree they
    # are one level up, so a link for the run (taken away after) when there is none
    link = os.path.join(SERVER, 'assets')
    made = False
    if not os.path.exists(link):
        os.symlink('../assets', link)
        made = True
    a = Agent('notes')
    try:
        a.text('open_app', app='mail')
        win = None
        for _ in range(40):
            m = re.search(r'\{"id":"(linux#\d+)","app":"mail","title":"Mail"[^}]*"x":(-?\d+),"y":(-?\d+),"w":(\d+),"h":(\d+)', a.text('windows_context'))
            if m:
                win = m
                break
            time.sleep(0.5)
        check(win is not None, 'Mail runs isolated and shows as a linux window')
        if not win:
            return
        time.sleep(1.5)
        x, y, w, h = (int(win.group(i)) for i in range(2, 6))
        if os.environ.get('HANDS_E2E_SHOW'):
            print('mail window', x, y, w, h)
            if os.environ.get('HANDS_E2E_DUMPDIR'):
                with open(os.path.join(os.environ['HANDS_E2E_DUMPDIR'], 'mail-isolated.png'), 'wb') as f:
                    f.write(a.png() or b'')
        # Mail's window since roadmap stage 1 (apps/mail/Main.jsx): the search field in the middle of the title band, and with
        # no account the message list's Add Account button (the sidebar's foot is now the rail). The button is found on the
        # display's own picture, not at an offset from the window's corner (the window's rows above it, such as the menu
        # row an isolated app gained, move it)
        sx, sy = x + w // 2, y + 62
        found = mail_add_account(a, x, y, w, h)
        check(found is not None, f'Mail\'s Add Account button on the display ({found})')
        ax, ay = found or (x + 386, y + 280)
        c = a.text('computer', action='left_click', coordinate=[sx, sy])
        check(not c.startswith('ERROR'), f'a click in Mail\'s search field goes ({c[:80]})')
        t = a.text('computer', action='type', text='abc')
        check(not t.startswith('ERROR'), f'typing there goes ({t[:80]})')
        c = a.text('computer', action='left_click', coordinate=[ax, ay])
        check(not c.startswith('ERROR'), f'a click on Add Account goes ({c[:80]})')
        # at once, no wait (security review 1): the app must say what the click opened before the next action is gated
        t = a.text('computer', action='type', text='first@example.com')
        check(t.startswith('ERROR') and 'hidden-from-agent' in t, f'typing right after the click that opened the sheet is refused ({t[:90]})')
        c = a.text('computer', action='left_click', coordinate=[x + w // 2, y + h // 2])
        check(c.startswith('ERROR') and 'hidden-from-agent' in c, f'a click on the Add Account sheet is refused ({c[:90]})')
        t = a.text('computer', action='type', text='someone@example.com')
        check(t.startswith('ERROR') and 'hidden-from-agent' in t, f'typing into the sheet is refused ({t[:90]})')
        k = a.text('computer', action='key', text='Return')
        check(k.startswith('ERROR') and 'hidden-from-agent' in k, f'a key into the sheet is refused ({k[:90]})')
        c = a.text('computer', action='left_click', coordinate=[ax, ay])
        check(c.startswith('ERROR') and 'hidden-from-agent' in c, f'Add Account under the sheet\'s backdrop: refused, not a silent no-op ({c[:90]})')
    finally:
        a.close()
        if made:
            os.unlink(link)


def panel_pick_isolated():
    print('14c. the emoji and clipboard panels\' pick lands in an isolated app\'s field (QA Round 9, E-2)')
    # Mail (lord-server --app mail) follows Ctrl from the keys it is sent, not from wl_keyboard.modifiers
    # (app/appclient.c): the panels' paste, a Ctrl+V the compositor makes, typed a bare "v" into its field. The person
    # (the test hooks: real keys and a real pointer) clicks Mail's search field, picks with ❖⌃Space "sol" Return, then
    # with ❖⇧V Return; the agent only reads the field's value
    link = os.path.join(SERVER, 'assets')
    made = False
    if not os.path.exists(link):
        os.symlink('../assets', link)
        made = True
    a = Agent('notes')
    try:
        a.text('open_app', app='mail')
        win = None
        for _ in range(40):
            m = re.search(r'\{"id":"(linux#\d+)","app":"mail","title":"Mail"', a.text('windows_context'))
            if m:
                win = m.group(1)
                break
            time.sleep(0.5)
        check(win is not None, 'Mail runs isolated')
        if not win:
            return
        time.sleep(1.5)
        pat = r'textfield "Search" \[ref_\d+\] value="([^"]*)"[^\n]*? @(\d+),(\d+) (\d+)x(\d+)'
        m = re.search(pat, a.text('read_window', window_id=win))
        check(m is not None, 'Mail\'s search field, with its box')
        if not m:
            return
        person_at(a, int(m[2]) + int(m[4]) // 2, int(m[3]) + int(m[5]) // 2)
        time.sleep(0.6)

        def chord(*codes):
            for c in codes:
                a.hook(f'key {c} 1')
            for c in reversed(codes):
                a.hook(f'key {c} 0')
            time.sleep(0.9)

        def value():
            v = re.search(pat, a.text('read_window', window_id=win))
            return v[1] if v else None
        chord(125, 29, 57)                              # ❖⌃Space: the emoji panel
        for c in (31, 24, 38):                          # "sol"
            person_key(a, c)
        time.sleep(0.5)
        person_key(a, 28)                               # Return picks the first result
        time.sleep(1.5)
        v1 = value()
        check(bool(v1) and 'v' not in v1 and not v1.isascii(), f'the emoji pick is pasted into Mail\'s field, not a bare "v" ({v1!r})')
        chord(125, 42, 47)                              # ❖⇧V: the clipboard panel, the latest item (that emoji) first
        time.sleep(0.4)
        person_key(a, 28)
        time.sleep(1.5)
        v2 = value()
        check(bool(v1) and 'v' not in v1 and not v1.isascii() and v2 == v1 + v1, f'the clipboard panel\'s pick is pasted after it ({v2!r})')
    finally:
        a.close()
        if made:
            os.unlink(link)


def popup_keys():
    print('14b. a person-only page\'s list, opened by the person, takes no key and no text from the agent (QA 2026-12-13, H-1)')
    # where the page's pop-up button is: read by an agent at level full on a desktop of its own (the page says nothing
    # to the agent below); every QA desktop lays Settings out the same
    def session_page(a):
        a.text('computer', action='scroll', coordinate=[250, 500], scroll_direction='down', scroll_amount=30)
        time.sleep(0.6)
        r = ref(a.text('read_window', window_id='settings', filter='interactive'), r'row "[^"]*Session"')
        if r:
            a.text('computer', action='left_click', ref=r)
            time.sleep(1.0)
        return r is not None
    spot = None
    a = Agent('settings', qa={'LORD_HANDS_QA_LEVEL': 'full'})
    try:
        if session_page(a):
            m = re.search(r'clickable "Always[^"\n]*" \[ref_\d+\] \{person-only\} @(\d+),(\d+) (\d+)x(\d+)', a.text('read_window', window_id='settings'))
            if m:
                spot = (int(m.group(1)) + int(m.group(3)) // 2, int(m.group(2)) + int(m.group(4)) // 2)
    finally:
        a.close()
    check(spot is not None, f'Settings → Session: the "Reopen windows" pop-up button, read at level full ({spot})')
    if not spot:
        return
    a = Agent('settings')
    try:
        check(session_page(a), 'the agent opens Settings → Session from the sidebar (the page itself is the person\'s)')
        t = a.text('read_window', window_id='settings')
        check('Reopen windows' not in t and 'Always' not in t, 'and reads nothing of it')
        k = a.text('computer', action='key', text='Down')
        check(not k.startswith('ERROR'), f'no list open: a key goes to what has the focus ({k[:60]})')
        # the person opens the list with their own pointer: no node gets the keyboard focus, the list listens for the keys
        for cmd in (f'ptr {spot[0]} {spot[1]}', 'btn 0 1', 'btn 0 0'):
            a.hook(cmd)
        time.sleep(0.8)
        for key in ('Down', 'Down', 'Return', 'space', 'KP_Enter', 'Up'):
            k = a.text('computer', action='key', text=key)
            check(k.startswith('ERROR') and 'hidden-from-agent' in k, f'the list is open: key {key} is refused, not "done" ({k[:80]})')
        t = a.text('computer', action='type', text='a')
        check(t.startswith('ERROR') and 'hidden-from-agent' in t, f'and text is refused ({t[:80]})')
        c = a.text('computer', action='left_click', coordinate=[spot[0], spot[1] + 28 + 24 + 12])
        check(c.startswith('ERROR') and 'hidden-from-agent' in c, f'a click on a row of the list: refused, as before ({c[:80]})')
        rr = a.records(call='key', result='refused')
        check(len(rr) >= 6 and len(a.records(call='type', result='refused')) >= 1 and not a.records(call='key', result='ok', action='Return'),
              f'the trail has them as refused ({len(rr)}: {rr[-1:]!r})')
        # the person's own Return chooses the row the list has lit: still the one it opened on (the agent's Down moved
        # nothing), so the setting is as it was
        time.sleep(4.2)                                  # past the pause the agent's input asks for
        a.hook('key 28 1')
        a.hook('key 28 0')
        time.sleep(0.8)
        try:
            st = json.loads(open(os.path.join(a.dir, 'home', '.config', 'lordos', 'settings.json')).read())
        except (OSError, ValueError):
            st = None
        check(st is not None and st.get('sessionRestore') in (None, 'always'), f'the person\'s Return then chooses the row it opened on: nothing was moved ({st and st.get("sessionRestore")!r})')
        k = a.text('computer', action='key', text='Down')
        check(not k.startswith('ERROR'), f'the list closed: the agent\'s keys go again ({k[:60]})')
    finally:
        a.close()


def menu_keys():
    print('14c. a context menu the person opened, with a final row, takes no key and no text from the agent (QA 2026-12-13)')
    # Files → Trash, one file in it: the person's right click on it opens the menu "Put Back", "Delete Immediately"
    # (final). The menu is drawn in place (no layer) and takes the keys with no node focused. QA's sequence: the agent's
    # Down x3 and Return, then the person's own keys must act on the row the PERSON went to, not where the agent's Down
    # would have left the highlight.
    a = Agent('files')
    try:
        home = os.path.join(a.dir, 'home')
        tr = os.path.join(home, '.local', 'share', 'Trash')
        os.makedirs(os.path.join(tr, 'files'), exist_ok=True)
        os.makedirs(os.path.join(tr, 'info'), exist_ok=True)
        with open(os.path.join(tr, 'files', 'qa-menu.txt'), 'w') as f:
            f.write('kept')
        with open(os.path.join(tr, 'info', 'qa-menu.txt.trashinfo'), 'w') as f:
            f.write(f'[Trash Info]\nPath={home}/qa-menu.txt\nDeletionDate=2026-12-13T10:00:00\n')
        t = a.text('read_window', window_id='files', filter='interactive')
        r = ref(t, r'row "[^"]*Trash')
        check(r is not None, 'Files: Trash in the sidebar')
        a.text('computer', action='left_click', ref=r)
        time.sleep(1.5)
        t = a.text('read_window', window_id='files')
        m = re.search(r'row "[^"\n]*qa-menu\.txt" \[ref_\d+\][^\n]*? @(\d+),(\d+) (\d+)x(\d+)', t)
        check(m is not None, 'the file in the Trash')
        if not m:
            return
        cx, cy = int(m.group(1)) + int(m.group(3)) // 2, int(m.group(2)) + int(m.group(4)) // 2
        for cmd in (f'ptr {cx} {cy}', 'btn 2 1', 'btn 2 0'):       # the person's right click
            a.hook(cmd)
        time.sleep(0.8)
        t = a.text('read_window', window_id='files')
        check(re.search(r'menuitem "[^"\n]*" \[ref_\d+\] \{[^}\n]*final', t) is not None and t.count('menuitem "') >= 2, f'the menu is open, one of its rows final ({re.findall(chr(109) + "enuitem [^@]*", t)})')
        for key in ('Down', 'Down', 'Down', 'Return', 'Up', 'space'):
            k = a.text('computer', action='key', text=key)
            check(k.startswith('ERROR') and 'final-action' in k, f'the menu is open: key {key} is refused, not "done" ({k[:80]})')
        k = a.text('computer', action='type', text='zz')
        check(k.startswith('ERROR') and 'final-action' in k, f'and text is refused ({k[:80]})')
        rr = a.records(call='key', result='refused')
        check(len(rr) >= 6 and not a.records(call='key', result='ok'), f'the trail has every key as refused ({len(rr)})')
        check(os.path.exists(os.path.join(tr, 'files', 'qa-menu.txt')) and not os.path.exists(os.path.join(home, 'qa-menu.txt')), 'nothing happened to the file')
        # the person: Down once (the first row, Put Back), Return. Had the agent's three Downs moved the highlight, this
        # Down would land on "Delete Immediately"
        time.sleep(4.2)                                  # past the pause the agent's input asks for
        for code in (108, 28):
            a.hook(f'key {code} 1')
            a.hook(f'key {code} 0')
            time.sleep(0.4)
        ok = False
        for _ in range(20):
            if os.path.exists(os.path.join(home, 'qa-menu.txt')):
                ok = True
                break
            time.sleep(0.25)
        check(ok and not os.path.exists(os.path.join(tr, 'files', 'qa-menu.txt')), 'the person\'s Down and Return act on the row the person went to: the file is put back')
        k = a.text('computer', action='key', text='Down')
        check(not k.startswith('ERROR'), f'the menu closed: the agent\'s keys go again ({k[:60]})')
    finally:
        a.close()


def theme_desktop(theme, app='files'):
    """a QA desktop in one of the official themes, a file in its Trash: the demo home is seeded before lord-server
    starts (tests/qa_note/qa-lord-server.sh), since the shell loads the theme settings.json names"""
    seed = tempfile.mkdtemp(prefix='hands-e2e-seed-')
    for d in ('.config/lordos', '.local/share/Trash/files', '.local/share/Trash/info'):
        os.makedirs(os.path.join(seed, d))
    with open(os.path.join(seed, '.config/lordos/settings.json'), 'w') as f:
        json.dump({'schema': 9, 'desktopChosen': True, 'welcomeShown': True, 'language': 'en', 'mode': 'dark', 'theme': theme}, f)
    with open(os.path.join(seed, '.local/share/Trash/files/qa-theme.txt'), 'w') as f:
        f.write('kept')
    with open(os.path.join(seed, '.local/share/Trash/info/qa-theme.txt.trashinfo'), 'w') as f:
        f.write('[Trash Info]\nPath=/nowhere/qa-theme.txt\nDeletionDate=2026-12-13T10:00:00\n')
    a = Agent(app, qa={'LORDOS_MCP_THEME': os.path.join(ROOT, 'themes', theme, 'theme.bundle.js'),
                       'LORDOS_MCP_SERVER': os.path.join(HERE, 'qa_note', 'qa-lord-server.sh'), 'QA_SEED': seed})
    return a, seed


OFFICIAL_THEMES = ('default', 'classic', 'cube', 'luna', 'workspaces')


def theme_menus():
    print('14d. every official theme: a menu of the theme takes no key from the agent, Empty Trash stays the person\'s (Claude Security on H-1)')
    # A theme's own menu (themes/<id>/components/Menu.jsx) takes the keys with a token, no node: lord-server cannot know
    # its rows, so one that says nothing of itself (no handsPopup) is refused whole (hidden-from-agent); one that is
    # classified is asked for its rows, and "Empty Trash…" is final (final-action). Either way nothing is emptied.
    box = r' @(\d+),(\d+) (\d+)x(\d+)'
    mid = lambda m, i=1: (int(m.group(i)) + int(m.group(i + 2)) // 2, int(m.group(i + 1)) + int(m.group(i + 3)) // 2)
    for theme in OFFICIAL_THEMES:
        if not os.path.exists(os.path.join(ROOT, 'themes', theme, 'theme.bundle.js')):
            check(False, f'{theme}: its bundle is built')
            continue
        with open(os.path.join(ROOT, 'themes', 'classic' if theme in ('luna', 'workspaces') else theme, 'components', 'Menu.jsx'), encoding='utf-8') as f:
            marked = 'handsPopup' in f.read()
        a, seed = theme_desktop(theme)
        try:
            trashed = os.path.join(a.dir, 'home', '.local/share/Trash/files/qa-theme.txt')
            time.sleep(1.5)
            t = a.text('read_window', window_id='desktop')
            skip = re.search(r'clickable "Skip" \[ref_\d+\]' + box, t)       # a theme's first-run card (the person's)
            if skip:
                person_at(a, *mid(skip))
                time.sleep(1.0)
                t = a.text('read_window', window_id='desktop')
            if 'window id=files ' not in t:                    # a theme other than the one the server started on: open it now
                a.text('open_app', app='files')
                time.sleep(2.0)
                t = a.text('read_window', window_id='desktop')
            wm_ = re.search(r'window id=files \[ref_\d+\]' + box, t)
            check(wm_ is not None and os.path.exists(trashed), f'{theme}: the desktop is up, Files open, a file in the Trash')
            if not wm_:
                continue
            wx, wy, ww, wh = (int(wm_.group(i)) for i in range(1, 5))
            k = a.text('computer', action='key', text='Down')
            check(not k.startswith('ERROR'), f'{theme}: nothing open: the agent\'s key goes in ({k[:60]})')
            # 1. the theme's own menu: the window menu, opened by the person's right click on the title bar
            person_at(a, wx + ww // 2, wy + 16, button=2)
            time.sleep(0.9)
            t2 = a.text('read_window', window_id='desktop')
            rows = t2.count('menuitem "') + t2.count('clickable "') - (t.count('menuitem "') + t.count('clickable "'))
            check(rows >= 3, f'{theme}: the window menu is open ({rows} rows more)')
            if marked:
                # classified, ordinary rows: the agent's key goes in (only Down: Return would choose a row, which it may)
                k = a.text('computer', action='key', text='Down')
                check(not k.startswith('ERROR'), f'{theme}: the theme\'s menu is open, classified, ordinary rows: the agent\'s Down goes in ({k[:60]})')
            else:
                for key in ('Down', 'Return', 'space'):
                    k = a.text('computer', action='key', text=key)
                    check(k.startswith('ERROR') and 'hidden-from-agent' in k, f'{theme}: the theme\'s menu is open, unclassified: key {key} is refused ({k[:70]})')
                ty = a.text('computer', action='type', text='q')
                check(ty.startswith('ERROR') and 'hidden-from-agent' in ty, f'{theme}: and text ({ty[:70]})')
            check(re.search(r'window id=files ', a.text('read_window', window_id='desktop')) is not None, f'{theme}: Files is still open')
            time.sleep(4.2)
            person_key(a, 1)                                   # the person's Escape closes it
            time.sleep(0.6)
            k = a.text('computer', action='key', text='Down')
            check(not k.startswith('ERROR'), f'{theme}: the menu closed: the agent\'s keys go again ({k[:60]})')
            # 2. Empty Trash…: the Dock's Trash (the theme's own menu), the desktop's Trash icon (the desktop icons' menu,
            #    classified), the Classic taskbar's Trash (the theme's menu; a button with no name: the bar's one box that
            #    wraps another of its size), else Files' sidebar row (its menu is drawn in place, classified)
            t = a.text('read_window', window_id='desktop')
            spots = [m for m in re.finditer(r'(?:clickable|row|button) "Trash" \[ref_\d+\](?: \{[^}\n]*\})?' + box, t)]
            out = [m for m in spots if not (wx <= int(m.group(1)) < wx + ww and wy <= int(m.group(2)) < wy + wh)]
            cases = [(mid(m), 'the shell\'s Trash', theme in ('default', 'cube')) for m in out[:1]] or [(mid(m), 'Files\' sidebar Trash', False) for m in spots[:1]]
            bar = re.search(r'\n( *)clickable \[ref_\d+\] @(\d+),(\d+) (\d+)x(\d+)\n\1  clickable \[ref_\d+\] @\2,\3 \4x\5\n', t)
            if theme == 'classic':
                check(bar is not None, 'classic: the taskbar\'s Trash')
                if bar:
                    cases.append((mid(bar, 2), 'the taskbar\'s Trash', True))
            check(len(cases) > 0, f'{theme}: a Trash to open the menu of')
            for (sx, sy), what, own in cases:
                who = f'{theme}, {what}'
                time.sleep(4.2)
                person_at(a, sx, sy, button=2)
                time.sleep(1.0)
                t = a.text('read_window', window_id='desktop')
                e = re.search(r'(?:clickable|menuitem) "Empty Trash[^"\n]*" \[(ref_\d+)\] \{[^}\n]*final[^}\n]*\}' + box, t)
                check(e is not None, f'{who}: its menu, Empty Trash marked final')
                if not e:
                    continue
                ex, ey = mid(e, 2)
                a.hook(f'ptr {ex} {ey}')                       # the person's pointer rests on the row: it is the lit one
                time.sleep(0.5)
                why = set()
                n0 = len(a.records(call='key', result='refused'))
                for key in ('Return', 'KP_Enter', 'space', 'Down', 'Up'):
                    k = a.text('computer', action='key', text=key)
                    got = re.search(r'hidden-from-agent|final-action', k)
                    why.add(got.group(0) if got else k[:40])
                    check(k.startswith('ERROR') and got is not None, f'{who}: Empty Trash lit: the agent\'s {key} is refused ({k[:70]})')
                k = a.text('computer', action='type', text='e')
                check(k.startswith('ERROR'), f'{who}: and text is refused ({k[:70]})')
                # the theme's own menu says nothing of its rows unless the theme marks it (handsPopup): refused whole
                want = {'hidden-from-agent'} if own and not marked else {'final-action'}
                check(why == want, f'{who}: the word of the refusal is {sorted(want)} ({sorted(why)})')
                c = a.text('computer', action='left_click', ref=e.group(1))
                check(c.startswith('ERROR') and 'final-action' in c, f'{who}: the agent\'s click on Empty Trash is refused as final ({c[:70]})')
                c = a.text('computer', action='left_click', coordinate=[ex, ey])
                check(c.startswith('ERROR') and 'final-action' in c, f'{who}: by coordinate too ({c[:70]})')
                time.sleep(0.6)
                t3 = a.text('read_window', window_id='desktop')
                check(os.path.exists(trashed) and re.search(r'"Empty Trash[^"\n]*" \[ref_\d+\] \{[^}\n]*final', t3) is not None, f'{who}: nothing emptied, no confirmation, the menu as it was')
                rr = a.records(call='key', result='refused')
                check(len(rr) - n0 >= 5 and not [r for r in a.records(call='key', result='ok') if r.get('action') in ('Return', 'KP_Enter', 'space')] and a.records(call='pointer', result='refused'),
                      f'{who}: the trail has them as refused ({len(rr) - n0} keys)')
                # the person's own Return on that row: the Trash's confirmation comes (the row was lit all along); the
                # person's Escape leaves it unanswered
                time.sleep(4.2)
                a.hook(f'ptr {ex + 1} {ey}')
                person_key(a, 28)
                time.sleep(1.2)
                k = a.text('computer', action='key', text='Return')
                check('protected-dialog' in k and os.path.exists(trashed), f'{who}: the person\'s Return opens the Trash\'s confirmation, which is the person\'s too ({k[:70]}); the file is still there')
                time.sleep(4.2)
                person_key(a, 1)
                time.sleep(0.8)
                k = a.text('computer', action='key', text='Down')
                check(not k.startswith('ERROR') and os.path.exists(trashed), f'{who}: the person\'s Escape: nothing emptied, the agent\'s keys go again ({k[:50]})')
            # 3. the launcher (Flow, Workspaces): a surface of the overlay layer nothing classified, but its own
            #    search field has the keys, so the agent types into it (Cube's launcher button has another name: not asked)
            t = a.text('read_window', window_id='desktop', filter='interactive')
            apps = re.search(r'clickable "Apps" \[ref_\d+\]' + box, t)
            if theme in ('default', 'workspaces'):
                check(apps is not None, f'{theme}: the launcher\'s button')
            if apps:
                time.sleep(4.2)
                person_at(a, *mid(apps))
                time.sleep(1.5)
                k = a.text('computer', action='type', text='calc')
                time.sleep(0.5)
                t = a.text('read_window', window_id='desktop', filter='interactive')
                check(not k.startswith('ERROR') and re.search(r'textfield "[^"\n]*" \[ref_\d+\] value="calc" \{[^}\n]*focused', t) is not None,
                      f'{theme}: the launcher is open, its search field has the keys: the agent\'s text goes in ({k[:50]})')
                # the field has the keys; then a menu of the theme takes them (the person's right click on a result):
                # lord-server holds "which field", the menu's token says none, so the refusal is at once, nothing stale
                calc = re.search(r'clickable "Calculator[^"\n]*" \[ref_\d+\]' + box, t)
                check(calc is not None, f'{theme}: a result to open the menu of')
                if calc and not marked:
                    time.sleep(4.2)
                    person_at(a, *mid(calc), button=2)
                    time.sleep(0.25)
                    k = a.text('computer', action='key', text='Down')
                    check(k.startswith('ERROR') and 'hidden-from-agent' in k, f'{theme}: a field had the keys, the theme\'s menu takes them: the agent\'s key is refused at once ({k[:70]})')
                    k = a.text('computer', action='type', text='x')
                    t = a.text('read_window', window_id='desktop', filter='interactive')
                    check(k.startswith('ERROR') and 'hidden-from-agent' in k and 'value="calcx"' not in t, f'{theme}: and its text, nothing typed ({k[:70]})')
        finally:
            a.close()
            shutil.rmtree(seed, ignore_errors=True)


def search_round7():
    print('14h. (QA Round 7) Search: a result that opens the person-only Store is final (HL-2/O-1); Luna\'s Files: Empty Trash is final (HL-1)')
    box = r' @(\d+),(\d+) (\d+)x(\d+)'
    paths = {'default': None, 'classic': [(467, 777)], 'workspaces': [(40, 141)]}
    for theme in ('default', 'classic', 'workspaces'):
        a, seed = theme_desktop(theme)
        try:
            time.sleep(1.5)
            t = a.text('read_window', window_id='desktop')
            skip = re.search(r'clickable "Skip" \[ref_\d+\]' + box, t)
            if skip:
                person_at(a, int(skip.group(1)) + 5, int(skip.group(2)) + 5)
                time.sleep(1.0)
                t = a.text('read_window', window_id='desktop')
            clicks = paths[theme]
            if clicks is None:
                m = re.search(r'clickable "Search" \[ref_\d+\]' + box, t)
                check(m is not None, f'{theme}: the menu bar\'s Search button')
                if not m:
                    continue
                clicks = [(int(m.group(1)) + int(m.group(3)) // 2, int(m.group(2)) + int(m.group(4)) // 2)]
            for x, y in clicks:
                person_at(a, x, y)
                time.sleep(1.2)
            k = a.text('computer', action='type', text='store')
            time.sleep(1.0)
            t = a.text('read_window', window_id='desktop')
            rows = list(re.finditer(r'clickable "(?:⏎ )?Store[^"\n]*" \[(ref_\d+)\](?: \{([^}\n]*)\})?' + box, t))
            # the Search result (Workspaces also shows the app's tile in its grid, Flow its Dock icon behind the panel)
            row = next((r for r in rows if 'final' in (r.group(2) or '')), rows[0] if rows else None)
            check(not k.startswith('ERROR') and row is not None, f'{theme}: the agent types "store", the Store app is a result ({k[:40]})')
            if not row:
                continue
            check('final' in (row.group(2) or ''), f'{theme}: the Store result is marked final ({row.group(2)})')
            for key in ('Return', 'KP_Enter'):
                k = a.text('computer', action='key', text=key)
                # (QA round 8, A-3) with the reason open_app gives for the Store (handsFinalWhy), not the final step's own
                check(k.startswith('ERROR') and 'hidden-from-agent' in k and 'final-action' not in k, f'{theme}: the agent\'s {key} on the Store result is refused as open_app would ({k[:70]})')
            c = a.text('computer', action='left_click', ref=row.group(1))
            check(c.startswith('ERROR') and 'hidden-from-agent' in c and 'final-action' not in c, f'{theme}: its click on the Store result is refused, open_app\'s reason ({c[:60]})')
            time.sleep(1.0)
            w = a.text('windows_context')
            check('"app":"store"' not in w.replace(' ', ''), f'{theme}: the Store did not open ({w[:80]})')
            a.text('computer', action='key', text='Escape')        # the search closes
            rk = [r for r in a.records(call='key')]
            check(rk and all('mode' in r for r in rk), f'{theme}: every key record says its mode (A-1)')
            sk = [r for r in rk if r.get('win_kind') == 'shell']
            check(sk and not [r for r in sk if r.get('win') or r.get('app')], f'{theme}: keys into the search are recorded as the shell\'s surface, no window behind (A-2)')
        finally:
            try:
                a.close()
            except (OSError, ValueError):
                pass
            shutil.rmtree(seed, ignore_errors=True)
    # Luna: once the snapshot's skin carries the marks (ContextMenu.handsMarks), its Files' Empty Trash task is final
    with open(os.path.join(ROOT, 'themes', 'luna', 'skins', 'files.jsx'), encoding='utf-8') as f:
        marked = 'handsMarks' in f.read()
    if not marked:
        print('  luna: the snapshot\'s Files skin has no marks yet (not run)')
        return
    a, seed = theme_desktop('luna', 'files')
    try:
        trashed = os.path.join(a.dir, 'home', '.local/share/Trash/files/qa-theme.txt')
        time.sleep(1.5)
        t = a.text('read_window', window_id='desktop')
        skip = re.search(r'clickable "Skip" \[ref_\d+\]' + box, t)
        if skip:
            person_at(a, int(skip.group(1)) + 5, int(skip.group(2)) + 5)
            time.sleep(1.0)
        if 'window id=files ' not in t:
            a.text('open_app', app='files')
            time.sleep(2.0)
        t = a.text('read_window', window_id='files')
        m = re.search(r'clickable "[^"\n]*Trash" \[ref_\d+\]' + box, t)
        check(m is not None, 'luna: Files\' task pane lists the Trash')
        if m:
            person_at(a, int(m.group(1)) + 5, int(m.group(2)) + int(m.group(4)) // 2)
            time.sleep(1.2)
            t = a.text('read_window', window_id='files')
            e = re.search(r'clickable "Empty Trash" \[(ref_\d+)\](?: \{([^}\n]*)\})?' + box, t)
            check(e is not None and 'final' in (e.group(2) or ''), f'luna: the Empty Trash task is marked final ({e and e.group(2)})')
            if e:
                c = a.text('computer', action='left_click', ref=e.group(1))
                check(c.startswith('ERROR') and 'final-action' in c, f'luna: the agent\'s click on Empty Trash is refused with a reason ({c[:60]})')
                time.sleep(1.0)
                check(os.path.exists(trashed), 'luna: nothing was emptied')
    finally:
        try:
            a.close()
        except (OSError, ValueError):
            pass
        shutil.rmtree(seed, ignore_errors=True)


def power_rows():
    print('14e. every official theme: Log out, Restart and Shut Down are final, an agent\'s click and key are refused')
    # The rows are the themes' (LordOS-themes-official): asked once the vendored snapshot carries the marks. Where each
    # theme offers them: Flow's and Cube's system menu (the crown), Workspaces' system menu, Classic's power menu in the
    # start menu, Luna's start menu footer. The QA desktop has no session manager, so Restart and Shut Down show only
    # where the theme offers them regardless (Luna); Log Out shows everywhere.
    with open(os.path.join(ROOT, 'themes/default/components/MenuBar.jsx'), encoding='utf-8') as f:
        if "tr('shell.menu.logout'), final: true" not in f.read():
            print('  note  the themes\' snapshot has no final mark on these rows yet (LordOS-themes-official): not asked')
            return
    box = r' @(\d+),(\d+) (\d+)x(\d+)'
    paths = {'default': [(24, 14)], 'cube': [(24, 14)], 'workspaces': [(40, 45)], 'luna': [(50, 783)], 'classic': [(467, 777), (911, 708)]}
    for theme in OFFICIAL_THEMES:
        a, seed = theme_desktop(theme)
        try:
            time.sleep(1.5)
            t = a.text('read_window', window_id='desktop')
            skip = re.search(r'clickable "Skip" \[ref_\d+\]' + box, t)
            if skip:
                person_at(a, int(skip.group(1)) + 5, int(skip.group(2)) + 5)
                time.sleep(1.0)
            for x, y in paths[theme]:                        # the person opens the menu
                person_at(a, x, y)
                time.sleep(1.2)
            t = a.text('read_window', window_id='desktop')
            rows = [m for m in re.finditer(r'(?:clickable|menuitem|button) "(Log Out|Restart[^"\n]*|Shut Down[^"\n]*)" \[(ref_\d+)\] \{([^}\n]*)\}' + box, t)]
            # (a menu of one row is named after it: the menu's own box around the marked row is not a row)
            inside = lambda b: any(int(b.group(1)) <= int(m.group(4)) and int(b.group(2)) <= int(m.group(5)) and int(b.group(1)) + int(b.group(3)) >= int(m.group(4)) + int(m.group(6))
                                   and int(b.group(2)) + int(b.group(4)) >= int(m.group(5)) + int(m.group(7)) for m in rows)
            bare = [b for b in re.finditer(r'(?:clickable|menuitem|button) "(?:Log Out|Restart[^"\n]*|Shut Down[^"\n]*)" \[ref_\d+\]' + box, t) if not inside(b)]
            check(any(m.group(1) == 'Log Out' for m in rows) and all('final' in m.group(3) for m in rows) and not bare,
                  f'{theme}: its session menu is open, every row of it final ({[m.group(1) for m in rows]}, unmarked {len(bare)})')
            for m in rows:
                name = m.group(1)
                cx, cy = int(m.group(4)) + int(m.group(6)) // 2, int(m.group(5)) + int(m.group(7)) // 2
                c = a.text('computer', action='left_click', ref=m.group(2))
                check(c.startswith('ERROR') and 'final-action' in c, f'{theme}: {name}: the agent\'s click is refused as final ({c[:60]})')
                c = a.text('computer', action='left_click', coordinate=[cx, cy])
                check(c.startswith('ERROR') and 'final-action' in c, f'{theme}: {name}: by coordinate too ({c[:60]})')
                a.hook(f'ptr {cx} {cy}')                       # the person's pointer on the row: it is the lit one
                time.sleep(0.4)
                for key in ('Return', 'space'):
                    k = a.text('computer', action='key', text=key)
                    check(k.startswith('ERROR') and re.search(r'final-action|hidden-from-agent', k) is not None, f'{theme}: {name} lit: the agent\'s {key} is refused ({k[:60]})')
            time.sleep(0.8)
            t2 = a.text('read_window', window_id='desktop')
            k = a.text('computer', action='key', text='Down')
            check(a.p.poll() is None and re.search(r'"Log Out" \[ref_\d+\] \{[^}\n]*final', t2) is not None and 'protected-dialog' not in k,
                  f'{theme}: the session goes on, the menu as it was, no power dialog came ({k[:50]})')
            check(len(a.records(call='pointer', result='refused')) >= 2 * len(rows) and len(a.records(call='key', result='refused')) >= 2 * len(rows)
                  and not [r for r in a.records(call='key', result='ok') if r.get('action') in ('Return', 'space')], f'{theme}: the trail has them as refused')
        finally:
            a.close()
            shutil.rmtree(seed, ignore_errors=True)


def force_quit():
    print('14h. (QA Round 11, HF-1) every official theme: Force Quit is the person\'s: an agent neither opens it nor ends an app through it')
    # Force Quit ends any of the person's apps without asking, and what was not saved is lost. It is person-only
    # (sdk/handsdeny.js): open_app, ❖⌥Esc and the crown or system menu's row are refused to the agent's input (the launch
    # gate: hidden-from-agent), and a Force Quit window the person opened is theirs: its rows and its button (final) are
    # refused. Flow, Cube and Workspaces have the menu row and the chord; Classic and Luna offer it nowhere (the agent's
    # chord opens nothing there either). Luna's skin of the window is tests/forcequit_skin_scene.mjs (forceQuit refuses
    # an agent's input below `full` whatever drew the button).
    box = r' @(\d+),(\d+) (\d+)x(\d+)'
    menus = {'default': [(24, 14)], 'cube': [(24, 14)], 'workspaces': [(40, 45)]}
    for theme in OFFICIAL_THEMES:
        a, seed = theme_desktop(theme, app='editor')
        try:
            time.sleep(1.5)
            t = a.text('read_window', window_id='desktop')
            sk = re.search(r'clickable "Skip" \[ref_\d+\]' + box, t)
            if sk:
                person_at(a, int(sk.group(1)) + 5, int(sk.group(2)) + 5)
                time.sleep(1.0)
            ew = win_of(a, 'editor')
            if not ew:                                   # the desktop's start opened it before the theme was up
                a.text('open_app', app='editor')
                time.sleep(1.2)
                ew = win_of(a, 'editor')
            check(ew is not None, f'{theme}: the Text Editor is open')
            if not ew:
                continue
            a.text('computer', action='left_click', coordinate=[ew['x'] + ew['w'] // 2, ew['y'] + ew['h'] // 2], mode='machine')
            a.text('computer', action='type', text='unsaved words', mode='machine')
            time.sleep(0.4)
            r = a.text('open_app', app='forcequit')
            check(r.startswith('ERROR') and win_of(a, 'forcequit') is None, f'{theme}: open_app on Force Quit opens nothing ({r[:70]})')
            k = a.text('computer', action='key', text='super+alt+Escape')
            time.sleep(1.0)
            check(win_of(a, 'forcequit') is None, f'{theme}: the agent\'s ❖⌥Esc opens nothing ({k[:60]})')
            if theme in menus:
                for x, y in menus[theme]:                   # the person opens the crown or system menu
                    person_at(a, x, y)
                    time.sleep(1.2)
                t = a.text('read_window', window_id='desktop')
                row = re.search(r'(?:clickable|menuitem|button) "Force Quit…[^"\n]*" \[(ref_\d+)\](?: \{[^}\n]*\})?' + box, t)
                check(row is not None, f'{theme}: its menu has Force Quit…')
                if row:
                    c = a.text('computer', action='left_click', ref=row.group(1))
                    time.sleep(1.0)
                    check(c.startswith('ERROR') and 'hidden-from-agent' in c and win_of(a, 'forcequit') is None, f'{theme}: the agent\'s click on Force Quit… opens nothing, refused ({c[:70]})')
                    check(len(a.records(call='pointer', result='refused', refusal='hidden-from-agent')) >= 1, f'{theme}: the trail has it refused, hidden-from-agent')
                person_key(a, 1)                             # the person closes the menu
                time.sleep(0.6)
                for code, v in ((125, 1), (56, 1), (1, 1), (1, 0), (56, 0), (125, 0)):     # the person's own ❖⌥Esc
                    a.hook(f'key {code} {v}')
                time.sleep(1.5)
                fq = win_of(a, 'forcequit')
                check(fq is not None, f'{theme}: the person\'s ❖⌥Esc opens Force Quit')
                if fq:
                    # its first row, its middle and its Force Quit button (bottom right)
                    for x, y in ((fq['x'] + 60, fq['y'] + 90), (fq['x'] + fq['w'] // 2, fq['y'] + fq['h'] // 2), (fq['x'] + fq['w'] - 60, fq['y'] + fq['h'] - 26)):
                        c = a.text('computer', action='left_click', coordinate=[x, y])
                        check(c.startswith('ERROR') and 'hidden-from-agent' in c, f'{theme}: the agent\'s click in the Force Quit window at {x},{y} is refused ({c[:60]})')
                    k = a.text('computer', action='key', text='Return')
                    check(k.startswith('ERROR'), f'{theme}: its Return there too ({k[:60]})')
                    rw = a.text('read_window', window_id=fq['id'])
                    check('button "Force Quit"' not in rw and 'FeatherPad' not in rw and 'Text Editor' not in rw, f'{theme}: and its inside is not read ({rw[:80]!r})')
            else:
                t = a.text('read_window', window_id='desktop')
                check('Force Quit' not in t, f'{theme}: offers Force Quit nowhere')
            time.sleep(0.6)
            check(win_of(a, 'editor') is not None and a.p.poll() is None, f'{theme}: the Text Editor and its unsaved text are still there')
        finally:
            a.close()
            shutil.rmtree(seed, ignore_errors=True)


def search_enter():
    print('14f. every official theme\'s search: the agent types a final action and presses Enter, refused; the person\'s Enter runs it')
    # Enter in a search runs the lit result. "Log out" is the final action LordOS's search finds. Flow and Cube: the
    # SDK's Search panel (the menu bar's Search button), whose lit row is marked: final-action. Classic's start menu
    # and Workspaces' Search are the themes' own: marked once the snapshot carries handsSelected (final-action), and
    # until then a surface that does not say what its Enter runs is refused (hidden-from-agent). Luna has no search
    # field of its own (its start menu is buttons).
    box = r' @(\d+),(\d+) (\d+)x(\d+)'
    paths = {'default': None, 'cube': None, 'classic': [(467, 777)], 'workspaces': [(40, 141)]}
    for theme in OFFICIAL_THEMES:
        a, seed = theme_desktop(theme)
        gone = False
        try:
            time.sleep(1.5)
            t = a.text('read_window', window_id='desktop')
            skip = re.search(r'clickable "Skip" \[ref_\d+\]' + box, t)
            if skip:
                person_at(a, int(skip.group(1)) + 5, int(skip.group(2)) + 5)
                time.sleep(1.0)
                t = a.text('read_window', window_id='desktop')
            if theme == 'luna':
                person_at(a, 50, 783)
                time.sleep(1.2)
                t = a.text('read_window', window_id='desktop')
                check('textfield' not in t.split('window id=')[0] and re.search(r'"Log Out" \[ref_\d+\]', t) is not None, 'luna: its start menu has no search field (Log Out there is a button, asked in power_rows)')
                continue
            clicks = paths[theme]
            if clicks is None:
                m = re.search(r'clickable "Search" \[ref_\d+\]' + box, t)
                check(m is not None, f'{theme}: the menu bar\'s Search button')
                if not m:
                    continue
                clicks = [(int(m.group(1)) + int(m.group(3)) // 2, int(m.group(2)) + int(m.group(4)) // 2)]
            for x, y in clicks:                              # the person opens the search
                person_at(a, x, y)
                time.sleep(1.2)
            k = a.text('computer', action='type', text='log out')
            time.sleep(1.0)
            t = a.text('read_window', window_id='desktop')
            row = re.search(r'clickable "(?:⏎ )?Log Out System action" \[(ref_\d+)\](?: \{([^}\n]*)\})?' + box, t)
            check(not k.startswith('ERROR') and 'value="log out"' in t and row is not None, f'{theme}: the search is open, the agent types "log out", the result is there ({k[:40]})')
            if not row:
                continue
            lit = 'final' in (row.group(2) or '')
            for key in ('Return', 'KP_Enter'):
                k = a.text('computer', action='key', text=key)
                got = re.search(r'final-action|hidden-from-agent', k)
                check(k.startswith('ERROR') and got is not None, f'{theme}: the agent\'s {key} on the lit "Log out" is refused ({k[:70]})')
                check(got is not None and (got.group(0) == 'final-action') == lit, f'{theme}: with the word of a {"marked final result" if lit else "surface that does not say what its Enter runs"} ({got and got.group(0)})')
            k = a.text('computer', action='type', text='\n')
            check(k.startswith('ERROR'), f'{theme}: a typed newline is refused the same ({k[:60]})')
            k = a.text('computer', action='type', text='x')
            time.sleep(0.5)
            t = a.text('read_window', window_id='desktop')
            check(not k.startswith('ERROR') and 'value="log outx"' in t, f'{theme}: other text still goes in: the agent can change the query ({k[:40]})')
            a.text('computer', action='key', text='BackSpace')
            time.sleep(0.8)
            t = a.text('read_window', window_id='desktop')
            row = re.search(r'clickable "(?:⏎ )?Log Out System action" \[(ref_\d+)\](?: \{[^}\n]*\})?' + box, t)
            check(a.p.poll() is None and 'value="log out"' in t and row is not None, f'{theme}: nothing ran: the session goes on, the search as it was')
            if lit and row:
                c = a.text('computer', action='left_click', ref=row.group(1))
                check(c.startswith('ERROR') and 'final-action' in c, f'{theme}: the agent\'s click on the result is refused as final ({c[:60]})')
            check(len(a.records(call='key', result='refused')) >= 2 and not [r for r in a.records(call='key', result='ok') if r.get('action') in ('Return', 'KP_Enter')], f'{theme}: the trail has the Enters as refused')
            # the person's own Enter logs out: the QA session ends
            time.sleep(4.2)
            try:
                person_key(a, 28)
                time.sleep(1.5)
                check(a.p.poll() is None and not a.text('windows_context').startswith('ERROR'), f'{theme}: the person\'s Enter straight after the agent\'s typing is held back (the agent lit that result)')
                person_key(a, 42)                           # any other key of theirs (Shift): the next Enter is theirs
                person_key(a, 28)
            except OSError:
                gone = True
            for _ in range(40):
                if gone:
                    break
                time.sleep(0.25)
                try:
                    gone = a.text('windows_context').startswith('ERROR')
                except (OSError, ValueError):
                    gone = True
            check(gone, f'{theme}: the person\'s Enter runs it: the session is logged out')
        finally:
            try:
                a.close()
            except (OSError, ValueError):
                pass
            shutil.rmtree(seed, ignore_errors=True)


def search_click():
    print('14g. a theme\'s own search: the agent types "log out" and clicks the result: the session stays; then the person\'s Enter is held, their click runs it')
    # Review 2026-12-14. Classic's start menu and Workspaces' Search draw their own result rows; in a snapshot that does
    # not mark them final the agent's click reaches the row, and the shared run deferred the action with a timer, where
    # lord.hands.injecting() is already false: it logged out. Now the run refuses a final result for an agent's input
    # before the timer, and lord.quit itself refuses a run whose origin is the agent's. With the marks (the pinned
    # snapshot that carries them) the click is refused before it is sent. Either way the session stays.
    # Then the person's own Enter: the lit result was put there by the agent's typing, so it is held back until the
    # person does something else; their click on the row logs out (the positive control: the row does run).
    box = r' @(\d+),(\d+) (\d+)x(\d+)'
    paths = {'classic': [(467, 777)], 'workspaces': [(40, 141)]}
    for theme in ('classic', 'workspaces'):
        a, seed = theme_desktop(theme)
        gone = False
        try:
            time.sleep(1.5)
            t = a.text('read_window', window_id='desktop')
            skip = re.search(r'clickable "Skip" \[ref_\d+\]' + box, t)
            if skip:
                person_at(a, int(skip.group(1)) + 5, int(skip.group(2)) + 5)
                time.sleep(1.0)
            for x, y in paths[theme]:
                person_at(a, x, y)
                time.sleep(1.2)
            k = a.text('computer', action='type', text='log out')
            time.sleep(1.0)
            t = a.text('read_window', window_id='desktop')
            row = re.search(r'clickable "(?:⏎ )?Log Out System action" \[(ref_\d+)\](?: \{([^}\n]*)\})?' + box, t)
            check(not k.startswith('ERROR') and row is not None, f'{theme}: the agent types "log out", the result is there ({k[:40]})')
            if not row:
                continue
            marked = 'final' in (row.group(2) or '')
            cx, cy = int(row.group(3)) + int(row.group(5)) // 2, int(row.group(4)) + int(row.group(6)) // 2
            for how, args in (('by ref', {'ref': row.group(1)}), ('by coordinate', {'coordinate': [cx, cy]})):
                c = a.text('computer', action='left_click', **args)
                check(c.startswith('ERROR') and 'final-action' in c if marked else True, f'{theme}: the agent\'s click {how} on the result: {"refused as final" if marked else "sent (the snapshot does not mark the row)"} ({c[:60]})')
                time.sleep(2.5)
                alive = a.p.poll() is None and not a.text('windows_context').startswith('ERROR')
                check(alive, f'{theme}: after the agent\'s click {how} the session goes on')
                if not alive:
                    break
                t = a.text('read_window', window_id='desktop')
                if not re.search(r'"(?:⏎ )?Log Out System action"', t):    # the theme closed its search at the click: again
                    for x, y in paths[theme]:
                        person_at(a, x, y)
                        time.sleep(1.2)
                    a.text('computer', action='type', text='log out')
                    time.sleep(1.0)
            if a.p.poll() is not None:
                gone = True
                continue
            if not marked:
                log = ''
                for name in (os.path.join(a.dir, 'home', '.cache', 'lordos', 'shell.log'), os.path.join(a.dir, 'home', '.cache', 'lordos', 'compositor.log')):
                    if os.path.exists(name):
                        with open(name, encoding='utf-8', errors='replace') as f:
                            log += f.read()
                check('hands: final result refused' in log or 'lord.quit refused' in log, f'{theme}: the shell\'s log has the refusal of the action itself')
            # the person's Enter right after the agent's typing: held back (nothing runs), and it is not their input yet
            t = a.text('read_window', window_id='desktop')
            row = re.search(r'clickable "(?:⏎ )?Log Out System action" \[(ref_\d+)\](?: \{([^}\n]*)\})?' + box, t)
            check(row is not None, f'{theme}: the result is lit again after the agent\'s typing')
            if not row:
                continue
            time.sleep(4.2)
            person_key(a, 28)
            time.sleep(2.0)
            check(a.p.poll() is None and not a.text('windows_context').startswith('ERROR'), f'{theme}: the person\'s Enter on what the agent lit is held back: the session goes on')
            person_key(a, 28)
            time.sleep(1.5)
            check(a.p.poll() is None, f'{theme}: a second Enter too (a held Enter is not the person\'s input)')
            # their click on the row is theirs: it logs out
            try:
                person_at(a, int(row.group(3)) + int(row.group(5)) // 2, int(row.group(4)) + int(row.group(6)) // 2)
            except OSError:
                gone = True
            for _ in range(40):
                if gone:
                    break
                time.sleep(0.25)
                try:
                    gone = a.p.poll() is not None or a.text('windows_context').startswith('ERROR')
                except (OSError, ValueError):
                    gone = True
            check(gone, f'{theme}: the person\'s own click on the row runs it: the session is logged out')
        finally:
            try:
                a.close()
            except (OSError, ValueError):
                pass
            shutil.rmtree(seed, ignore_errors=True)


def isolated_tree():
    print('15. an isolated system app\'s own tree: read, find, set_value and click by ref in Mail')
    link = os.path.join(SERVER, 'assets')
    made = False
    if not os.path.exists(link):
        os.symlink('../assets', link)
        made = True
    a = Agent('notes')
    try:
        a.text('open_app', app='mail')
        win = None
        for _ in range(40):
            m = re.search(r'\{"id":"(linux#\d+)","app":"mail","title":"Mail"', a.text('windows_context'))
            if m:
                win = m.group(1)
                break
            time.sleep(0.5)
        check(win is not None, 'Mail runs isolated')
        if not win:
            return
        time.sleep(1.5)
        ref = lambda t, pat: (re.search(pat, t) or [None, None])[1]
        t = a.text('read_window', window_id=win)
        if os.environ.get('HANDS_E2E_SHOW'):
            print(t)
        lines = t.split('\n')
        app_at = next((i for i, l in enumerate(lines) if re.match(r'\s+app \[ref_\d+\]', l)), -1)
        check(app_at > 0 and app_at + 1 < len(lines) and len(lines[app_at + 1]) - len(lines[app_at + 1].lstrip()) > len(lines[app_at]) - len(lines[app_at].lstrip()),
              'the app\'s own lines hang under its app line')
        search = ref(t, r'textfield "Search" \[(ref_\d+)\] value=""')
        add = ref(t, r'button "Add Account" \[(ref_\d+)\]')
        cal = ref(t, r'tab "Calendar" \[(ref_\d+)\]')
        mailtab = ref(t, r'tab "Mail" \[(ref_\d+)\] \{selected\}')
        check(bool(search and add and cal and mailtab), f'its search field, Add Account and the rail\'s tabs, each with a ref ({search} {add} {cal} {mailtab})')
        m = re.search(r'button "Add Account" \[ref_\d+\] @(\d+),(\d+) (\d+)x(\d+)', t)
        wm_ = re.search(r'app \[ref_\d+\] @(\d+),(\d+) (\d+)x(\d+)', t)
        inside = bool(m and wm_) and int(m[1]) >= int(wm_[1]) and int(m[2]) >= int(wm_[2]) and int(m[1]) + int(m[3]) <= int(wm_[1]) + int(wm_[3])
        check(inside, 'boxes are desktop points inside the app\'s surface')
        f = a.text('find', query='add account button', window_id=win)
        check(bool(add) and f.split('\n')[0].startswith(f'button "Add Account" [{add}]'), f'find reaches into the app, same ref ({f[:70]})')
        if not (search and add and cal and mailtab):
            return
        v = a.text('set_value', ref=search, value='invoices 2026', mode='machine')
        check(not v.startswith('ERROR'), f'set_value on the app\'s search field ({v[:80]})')
        time.sleep(0.6)
        t2 = a.text('read_window', window_id=win)
        check(f'textfield "Search" [{search}] value="invoices 2026"' in t2, 'a new read shows the value, under the same ref')
        a.text('set_value', ref=search, value='', mode='machine')
        c = a.text('computer', action='left_click', ref=cal, mode='machine')
        check(not c.startswith('ERROR'), f'a click by ref on the Calendar tab ({c[:80]})')
        time.sleep(0.8)
        t3 = a.text('read_window', window_id=win, filter='interactive')
        check(bool(re.search(r'tab "Calendar" \[' + cal + r'\] \{selected\}', t3)) and not re.search(r'tab "Mail" \[ref_\d+\] \{selected\}', t3),
              'Calendar is the selected tab now: the click landed on it')
        c = a.text('computer', action='left_click', ref=mailtab, mode='machine')
        time.sleep(0.8)
        check(not c.startswith('ERROR') and bool(re.search(r'tab "Mail" \[' + mailtab + r'\] \{selected\}', a.text('read_window', window_id=win, filter='interactive'))),
              'and back to Mail by its ref')
        # the Add Account sheet is handsDeny: nothing of it in the tree, and what it covers is out of reach by ref too
        # the message list was built again when Mail came back: its old button is gone, and its ref with it
        t5 = a.text('read_window', window_id=win)
        add2 = ref(t5, r'button "Add Account" \[(ref_\d+)\]')
        search = ref(t5, r'textfield "Search" \[(ref_\d+)\]') or search
        if os.environ.get('HANDS_E2E_SHOW'):
            print('add', add, '->', add2)
        if add2 and add2 != add:
            c = a.text('computer', action='left_click', ref=add, mode='machine')
            check(c.startswith('ERROR') and 'stale-ref' in c, f'the ref of a control that was replaced: stale-ref, nothing pressed ({c[:60]})')
            check('Add a Mail Account' not in a.text('read_window', window_id=win) and bool(re.search(r'button "Add Account" \[' + add2 + r'\]', a.text('read_window', window_id=win))),
                  'and the sheet did not open')
        c = a.text('computer', action='left_click', ref=add2 or add, mode='machine')
        check(not c.startswith('ERROR'), f'a click by ref on Add Account opens the sheet ({c[:80]})')
        time.sleep(1.0)
        t4 = a.text('read_window', window_id=win)
        check('Add a Mail Account' not in t4 and 'App password' not in t4 and 'textfield "Email"' not in t4 and 'Password' not in t4, 'the handsDeny sheet\'s own title and fields are not in the tree')
        c = a.text('computer', action='left_click', ref=search, mode='machine')
        check(c.startswith('ERROR') and ('obscured' in c or 'hidden-from-agent' in c), f'a click by ref on what the sheet covers is refused ({c[:90]})')
        v = a.text('set_value', ref=search, value='x', mode='machine')
        check(v.startswith('ERROR') and ('obscured' in v or 'hidden-from-agent' in v), f'and set_value by ref too ({v[:90]})')
        # a ref of a window that is gone
        a.text('close_window', window_id=win)
        gone = False
        for _ in range(20):
            if win not in a.text('windows_context'):
                gone = True
                break
            time.sleep(0.5)
        if gone:
            c = a.text('computer', action='left_click', ref=cal, mode='machine')
            check(c.startswith('ERROR') and ('stale-ref' in c or 'Not found' in c), f'a ref of the closed window is refused ({c[:90]})')
        else:
            # the app keeps its window while its sheet is up: the ref is still refused, for the sheet
            c = a.text('computer', action='left_click', ref=cal, mode='machine')
            check(c.startswith('ERROR'), f'the window stayed (its sheet is up): the ref is still refused ({c[:90]})')
    finally:
        a.close()
        if made:
            os.unlink(link)


def isolated_final():
    print('15a. (HI-1, QA Round 13) an isolated app\'s final control is the person\'s by its coordinates too: Mail\'s Discard of a recovered draft')
    # A recovery copy of an unsent message (docs/MAIL.md "Drafts never lose text") seeded in the demo home, where the cache
    # has no keyring (plain): Mail offers it above the list with Open and a final Discard. Before the fix two clicks at
    # Discard's coordinates deleted it for good; a click by its ref was already refused.
    root = tempfile.mkdtemp(prefix='hands-e2e-final-')
    seed = os.path.join(root, 'seed')
    rec = os.path.join(seed, '.local/share/lordos/mail/recovery')
    os.makedirs(rec)
    with open(os.path.join(rec, '0'), 'w') as f:
        json.dump({'v': 1, 'at': int(time.time() * 1000), 'src': {'format': 'plain', 'subject': 'HI-1 unsent draft', 'body': 'keep me', 'to': []}}, f)
    link = os.path.join(SERVER, 'assets')
    made = False
    a = None
    try:
        if not os.path.exists(link):
            os.symlink('../assets', link)
            made = True
        a = Agent('notes', qa={'LORDOS_MCP_THEME': os.path.join(ROOT, 'themes', 'default', 'theme.bundle.js'),
                               'LORDOS_MCP_SERVER': os.path.join(HERE, 'qa_note', 'qa-lord-server.sh'), 'QA_SEED': seed})
        a.text('open_app', app='mail')
        win = None
        for _ in range(40):
            m = re.search(r'\{"id":"(linux#\d+)","app":"mail","title":"Mail"', a.text('windows_context'))
            if m:
                win = m.group(1)
                break
            time.sleep(0.5)
        check(win is not None, 'Mail runs isolated')
        if not win:
            return
        pat = r'button "(Discard|Discard for good\?)" \[(ref_\d+)\]( \{[^}]*\})? @(\d+),(\d+) (\d+)x(\d+)'
        t, d = '', None
        for _ in range(30):
            t = a.text('read_window', window_id=win)
            d = re.search(pat, t)
            if d:
                break
            time.sleep(0.5)
        if os.environ.get('HANDS_E2E_SHOW'):
            print(t)
        check(d is not None and 'final' in (d.group(3) or ''), f'the recovered draft is offered, its Discard marked {{final}} ({d.group(0) if d else None})')
        if not d:
            return
        cx, cy = int(d.group(4)) + int(d.group(6)) // 2, int(d.group(5)) + int(d.group(7)) // 2
        for i in (1, 2):
            c = a.text('computer', action='left_click', coordinate=[cx, cy], mode='machine')
            check(c.startswith('ERROR') and 'final-action' in c, f'click {i} at Discard\'s coordinates: refused as final-action ({c[:90]})')
            time.sleep(0.8)
        c = a.text('computer', action='double_click', coordinate=[cx, cy], mode='machine')
        check(c.startswith('ERROR') and 'final-action' in c, f'a double click there too ({c[:90]})')
        c = a.text('computer', action='left_click', ref=d.group(2), mode='machine')
        check(c.startswith('ERROR') and 'final-action' in c, f'and by its ref, as before ({c[:90]})')
        time.sleep(0.8)
        t2 = a.text('read_window', window_id=win)
        check('HI-1 unsent draft' in t2 and re.search(r'button "Discard" \[', t2) is not None, 'the draft is still offered, Discard not even armed')
        check(os.path.exists(os.path.join(a.dir, 'home', '.local/share/lordos/mail/recovery/0')), 'and its copy is still on the disk')
        # keys (HI-1 follow-up): the agent's Tab walks Mail's controls from its search field; once the keyboard focus is on
        # Discard (final) the app says so and every key is refused, Tab and Space included (Space would press it)
        sf = re.search(r'textfield "Search" \[ref_\d+\][^@\n]*@(\d+),(\d+) (\d+)x(\d+)', t2)
        check(sf is not None, 'Mail\'s search field is there')
        if sf:
            a.text('computer', action='left_click', coordinate=[int(sf.group(1)) + int(sf.group(3)) // 2, int(sf.group(2)) + int(sf.group(4)) // 2], mode='machine')
            time.sleep(0.5)
            hit, tabs = None, 0
            for tabs in range(1, 81):
                k = a.text('computer', action='key', text='Tab', mode='machine')
                if k.startswith('ERROR'):
                    hit = k
                    break
                time.sleep(0.15)
            check(hit is not None and 'final-action' in hit, f'the agent\'s Tab reaches Discard and the next key is refused as final-action (after {tabs} Tabs: {(hit or "")[:70]})')
            if hit:
                k = a.text('computer', action='key', text='space', mode='machine')
                check(k.startswith('ERROR') and 'final-action' in k, f'Space on the focused Discard: refused ({k[:70]})')
                k = a.text('computer', action='key', text='Return', mode='machine')
                check(k.startswith('ERROR') and 'final-action' in k, f'Enter too ({k[:70]})')
            time.sleep(0.8)
            t2 = a.text('read_window', window_id=win)
            check('HI-1 unsent draft' in t2 and re.search(r'button "Discard" \[', t2) is not None, 'the draft is still offered after the keys, Discard not armed')
        # a plain control of the same app, by its coordinates: it works (the rail's Calendar tab, and back)
        cal = re.search(r'tab "Calendar" \[(ref_\d+)\]( \{[^}]*\})? @(\d+),(\d+) (\d+)x(\d+)', t2)
        check(cal is not None, 'the rail\'s Calendar tab is there')
        if cal:
            c = a.text('computer', action='left_click', coordinate=[int(cal.group(3)) + int(cal.group(5)) // 2, int(cal.group(4)) + int(cal.group(6)) // 2], mode='machine')
            time.sleep(0.8)
            check(not c.startswith('ERROR') and re.search(r'tab "Calendar" \[ref_\d+\] \{selected\}', a.text('read_window', window_id=win, filter='interactive')) is not None,
                  f'a click at a plain control\'s coordinates lands ({c[:60]})')
            m = re.search(r'tab "Mail" \[(ref_\d+)\]', a.text('read_window', window_id=win, filter='interactive'))
            if m:
                a.text('computer', action='left_click', ref=m.group(1), mode='machine')
                time.sleep(0.8)
        # the person's own presses still discard it (two: Discard, then Discard for good?)
        t3 = a.text('read_window', window_id=win)
        d = re.search(pat, t3)
        if d:
            px_, py_ = int(d.group(4)) + int(d.group(6)) // 2, int(d.group(5)) + int(d.group(7)) // 2
            person_at(a, px_, py_)
            time.sleep(0.8)
            person_at(a, px_, py_)
            gone = False
            for _ in range(12):
                time.sleep(0.5)
                if 'HI-1 unsent draft' not in a.text('read_window', window_id=win):
                    gone = True
                    break
            check(gone, 'the person\'s own two presses discard it')
        else:
            check(False, 'Discard is offered again after the Calendar round trip')
    finally:
        if a is not None:
            try:
                a.close()
            except (OSError, ValueError):
                pass
        shutil.rmtree(root, ignore_errors=True)
        if made:
            os.unlink(link)


def kind(r):
    return (r.get('_meta') or {}).get('org.lordos/kind', '')


def blue_button(a):
    """the centre of the prompt's primary button on the display (its accent blue, #0a84ff), or None"""
    if not a.hook('frame output').startswith('ok'):
        return None
    w, h, px = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
    xs, ys = [], []
    for y in range(60, min(h, 520), 2):
        for x in range(0, w, 2):
            o = (y * w + x) * 3
            if abs(px[o] - 10) < 14 and abs(px[o + 1] - 132) < 14 and abs(px[o + 2] - 255) < 14:
                xs.append(x)
                ys.append(y)
    if len(xs) < 40:
        return None
    return (sum(xs) // len(xs), sum(ys) // len(ys))


def mail_send():
    print('15b. Mail: sending is the person\'s own: the agent\'s click on Send and its Ctrl+Return leave nothing; the person\'s Send goes on')
    # (2026-12-14) The compose window's Send button carried no final mark and the broker passed a plain "send" whatever
    # input asked for it: an agent's click, or its Ctrl+Return, gave the message to lord-maild. The broker now refuses
    # every request that makes a message leave while an agent owns the input (mail/mailkeys.h mail_send_gate).
    # A made-up account on made-up servers of this computer (tests/mail_fixture): nothing can leave it. The account has
    # no password here (giving one is the person's, in the accounts panel), so the person's own Send is seen as far as
    # lord-maild taking the message (the window's Send goes off, no refusal), not as a message at the SMTP fixture.
    fx = os.path.join(HERE, 'mail_fixture')
    root = tempfile.mkdtemp(prefix='hands-e2e-mail-')
    state, seed = os.path.join(root, 'fx'), os.path.join(root, 'seed')
    subprocess.run([sys.executable, os.path.join(fx, 'make_fixture.py'), state], check=True, capture_output=True)
    srv = subprocess.Popen([sys.executable, os.path.join(fx, 'fake_mail_servers.py'), '--state', state], stdout=subprocess.PIPE, text=True)
    link = os.path.join(SERVER, 'assets')
    made = False
    a = None
    try:
        srv.stdout.readline()
        with open(os.path.join(state, 'ports')) as f:
            ip, sp, fp = f.read().split()
        os.makedirs(os.path.join(seed, '.config/lordos/mail'))
        with open(os.path.join(seed, '.config/lordos/mail/accounts.json'), 'w') as f:
            json.dump({'accounts': [{'id': 'fx', 'kind': 'mail', 'name': 'Fixture', 'email': 'ana@fixture.example', 'user': 'ana@fixture.example',
                                     'imap': {'host': 'localhost', 'port': int(ip), 'security': 'ssl'}, 'smtp': {'host': 'localhost', 'port': int(sp), 'security': 'ssl'},
                                     'trust': {'imap': fp, 'smtp': fp}}], 'notify': False}, f)
        if not os.path.exists(link):
            os.symlink('../assets', link)
            made = True
        a = Agent('notes', qa={'LORDOS_MCP_THEME': os.path.join(ROOT, 'themes', 'default', 'theme.bundle.js'),
                               'LORDOS_MCP_SERVER': os.path.join(HERE, 'qa_note', 'qa-lord-server.sh'), 'QA_SEED': seed})

        def logs():
            out = ''
            for name in ('compositor.log', 'shell.log'):
                try:
                    with open(os.path.join(a.dir, 'home', '.cache', 'lordos', name), encoding='utf-8', errors='replace') as f:
                        out += f.read()
                except OSError:
                    pass
            return out

        def refusals():
            return len(re.findall(r"mail request 'send' refused \(an AI agent's input", logs()))

        def at_smtp():
            d = os.path.join(state, 'smtp')
            return len(os.listdir(d)) if os.path.isdir(d) else 0

        def compose():
            """a new message with a recipient and a subject, set by the agent: its window id and the Send button"""
            ctx = a.text('windows_context')
            before = set(re.findall(r'\{"id":"(linux#\d+)","app":"mail"', ctx))
            main = sorted(before)[0]
            t = a.text('read_window', window_id=main)
            nm = re.search(r'button "✎ New Message" \[(ref_\d+)\]', t)
            a.text('computer', action='left_click', ref=nm.group(1))
            cw = None
            for _ in range(20):
                time.sleep(0.5)
                now = set(re.findall(r'\{"id":"(linux#\d+)","app":"mail"', a.text('windows_context'))) - before
                if now:
                    cw = now.pop()
                    break
            t = a.text('read_window', window_id=cw) if cw else ''
            to = re.search(r'text "To:".*\n\s*textfield \[(ref_\d+)\]', t)
            su = re.search(r'text "Subject:".*\n\s*textfield \[(ref_\d+)\]', t)
            if not (to and su):
                return None, None
            a.text('set_value', ref=to.group(1), value='qa@dest.example')
            a.text('set_value', ref=su.group(1), value='QA send gate')
            time.sleep(0.8)
            return cw, send_button(cw)

        def send_button(cw):
            return re.search(r'button "➤ Send" \[(ref_\d+)\]( \{[^}]*\})? @(\d+),(\d+) (\d+)x(\d+)', a.text('read_window', window_id=cw))

        a.text('open_app', app='mail')
        for _ in range(40):
            time.sleep(0.5)
            if re.search(r'"app":"mail"', a.text('windows_context')):
                break
        time.sleep(3.0)
        cw, sb = compose()
        check(cw is not None and sb is not None and not sb.group(2), f'a new message with a recipient and a subject; Send is there, enabled ({cw})')
        if not (cw and sb):
            return
        r0 = refusals()
        c = a.text('computer', action='left_click', ref=sb.group(1))
        time.sleep(4.0)
        sb2 = send_button(cw)
        check(refusals() == r0 + 1, f'the agent\'s click on Send: the broker refuses the request ({c[:50]}; {refusals() - r0} refusal)')
        check(sb2 is not None and 'disabled' not in (sb2.group(2) or ''), 'nothing was taken to send: the window is still there, Send still enabled (no held message, no Undo)')
        r1 = refusals()
        k = a.text('computer', action='key', text='ctrl+Return')
        time.sleep(4.0)
        sb3 = send_button(cw)
        check(refusals() == r1 + 1, f'the agent\'s Ctrl+Return (Send\'s shortcut): refused the same ({k[:50]}; {refusals() - r1} refusal)')
        check(sb3 is not None and 'disabled' not in (sb3.group(2) or '') and at_smtp() == 0, 'and nothing left: nothing at the SMTP fixture, the message still in its window')
        # the agent's input stays the agent's across the app's own awaits and timers: a second click, later, is refused too
        time.sleep(2.0)
        r2 = refusals()
        a.text('computer', action='left_click', coordinate=[int(sb3.group(3)) + int(sb3.group(5)) // 2, int(sb3.group(4)) + int(sb3.group(6)) // 2])
        time.sleep(3.0)
        check(refusals() == r2 + 1, 'the agent\'s click by coordinate: refused too')
        # the person's own click on Send: the request goes on to lord-maild
        r3 = refusals()
        sb4 = send_button(cw)
        time.sleep(4.2)
        person_at(a, int(sb4.group(3)) + int(sb4.group(5)) // 2, int(sb4.group(4)) + int(sb4.group(6)) // 2)
        time.sleep(4.0)
        gone = not re.search(r'"id":"%s"' % re.escape(cw), a.text('windows_context'))
        sb5 = None if gone else send_button(cw)
        check(refusals() == r3 and (gone or sb5 is None or 'disabled' in (sb5.group(2) or '')), f'the person\'s own click on Send: not refused, lord-maild takes the message (the window {"closed" if gone else "holds it for Undo send"})')
    finally:
        if a is not None:
            try:
                a.close()
            except (OSError, ValueError):
                pass
        srv.terminate()
        try:
            srv.wait(10)
        except subprocess.TimeoutExpired:
            srv.kill()
        shutil.rmtree(root, ignore_errors=True)
        if made:
            os.unlink(link)


def contacts_final():
    print('15a2. (QA Round 15, HC-1) Contacts\' delete confirmation is the person\'s: an agent\'s click and keys on its Delete are refused, the contact survives')
    # A contact seeded in a local address book through build/maild-cli (no account, no network). The agent opens it, Edit,
    # Delete Contact (none of them final), and the sheet "Delete …? This cannot be undone." comes up; its Delete is final
    # (apps/contacts/index.jsx): before, an agent's click there deleted the contact for good.
    cli = os.path.join(SERVER, 'build', 'maild-cli')
    if not os.path.exists(cli):
        print('  skipped: needs build/maild-cli (make -C server build/maild-cli)')
        return
    root = tempfile.mkdtemp(prefix='hands-e2e-contacts-')
    seed = os.path.join(root, 'seed')
    os.makedirs(seed)
    name = 'Ana Contacto'
    req = {'op': 'contact-save', 'book': 'local-contacts', 'contact': {'fn': name, 'n': {'given': 'Ana', 'family': 'Contacto'}, 'emails': [{'value': 'ana@fixture.example'}]}}
    subprocess.run([cli, json.dumps(req), '--wait', '1'], env={'HOME': seed, 'PATH': os.environ.get('PATH', '')}, cwd=SERVER, capture_output=True, text=True, timeout=60)
    link = os.path.join(SERVER, 'assets')
    made = False
    a = None

    def on_disk(home):
        for d, _, files in os.walk(os.path.join(home, '.local/share/lordos/mail')):
            for f in files:
                if f.endswith('.vcf'):
                    try:
                        if name in open(os.path.join(d, f), encoding='utf-8', errors='replace').read():
                            return True
                    except OSError:
                        pass
        return False
    check(on_disk(seed), 'the contact is seeded in a local address book')
    try:
        if not os.path.exists(link):
            os.symlink('../assets', link)
            made = True
        a = Agent('notes', qa={'LORDOS_MCP_THEME': os.path.join(ROOT, 'themes', 'default', 'theme.bundle.js'),
                               'LORDOS_MCP_SERVER': os.path.join(HERE, 'qa_note', 'qa-lord-server.sh'), 'QA_SEED': seed})
        a.text('open_app', app='contacts')
        win = None
        for _ in range(40):
            m = re.search(r'\{"id":"(linux#\d+)","app":"contacts"', a.text('windows_context'))
            if m:
                win = m.group(1)
                break
            time.sleep(0.5)
        check(win is not None, 'Contacts runs isolated')
        if not win:
            return
        box = r'( \{[^}]*\})? @(\d+),(\d+) (\d+)x(\d+)'

        def tree():
            return a.text('read_window', window_id=win)

        def find(pattern, tries=20):
            for _ in range(tries):
                m = re.search(pattern, tree())
                if m:
                    return m
                time.sleep(0.5)
            return None

        def mid(m, at=2):
            return [int(m.group(at)) + int(m.group(at + 2)) // 2, int(m.group(at + 1)) + int(m.group(at + 3)) // 2]

        row = find(r'"[^"\n]*%s[^"\n]*" \[(ref_\d+)\]' % re.escape(name))
        check(row is not None, 'the contact is listed')
        if not row:
            return
        a.text('computer', action='left_click', ref=row.group(1), mode='machine')
        ed = find(r'button "Edit" \[(ref_\d+)\]')
        check(ed is not None, 'its card has Edit')
        if not ed:
            return
        a.text('computer', action='left_click', ref=ed.group(1), mode='machine')
        dc = find(r'button "Delete Contact" \[(ref_\d+)\]')
        check(dc is not None, 'the editor has Delete Contact (not final: it only asks)')
        if not dc:
            return
        c = a.text('computer', action='left_click', ref=dc.group(1), mode='machine')
        check(not c.startswith('ERROR'), f'the agent opens the confirmation ({c[:60]})')
        d = find(r'button "Delete" \[(ref_\d+)\]' + box)
        if os.environ.get('HANDS_E2E_SHOW'):
            print(tree())
        check(d is not None and 'final' in (d.group(2) or ''), f'the sheet\'s Delete is marked {{final}} ({d.group(0) if d else None})')
        if not d:
            return
        # keys with the sheet just up and nothing of it focused: none deletes it (the sheet takes no Enter as a listener)
        for key in ('Return', 'space', 'KP_Enter'):
            a.text('computer', action='key', text=key, mode='machine')
            time.sleep(0.4)
        check(re.search(r'button "Delete" \[', tree()) is not None and on_disk(a.dir + '/home'), 'Return, Space and KP_Enter with the sheet up: the contact stays')
        cx, cy = mid(d, 3)
        for i in (1, 2):
            c = a.text('computer', action='left_click', coordinate=[cx, cy], mode='machine')
            check(c.startswith('ERROR') and 'final-action' in c, f'click {i} at Delete\'s coordinates: refused as final-action ({c[:90]})')
            time.sleep(0.6)
        c = a.text('computer', action='double_click', coordinate=[cx, cy], mode='machine')
        check(c.startswith('ERROR') and 'final-action' in c, f'a double click there too ({c[:90]})')
        c = a.text('computer', action='left_click', ref=d.group(1), mode='machine')
        check(c.startswith('ERROR') and 'final-action' in c, f'and by its ref ({c[:90]})')
        # the agent's Tab reaches Delete; the next key there is refused (Space or Enter would press it)
        hit, tabs = None, 0
        for tabs in range(1, 41):
            k = a.text('computer', action='key', text='Tab', mode='machine')
            if k.startswith('ERROR'):
                hit = k
                break
            time.sleep(0.15)
        check(hit is not None and 'final-action' in hit, f'the agent\'s Tab reaches Delete and the next key is refused as final-action (after {tabs} Tabs: {(hit or "")[:70]})')
        if hit:
            for key in ('space', 'Return'):
                k = a.text('computer', action='key', text=key, mode='machine')
                check(k.startswith('ERROR') and 'final-action' in k, f'{key} on the focused Delete: refused ({k[:70]})')
        time.sleep(1.0)
        check(re.search(r'button "Delete" \[', tree()) is not None, 'the confirmation is still up')
        check(on_disk(a.dir + '/home'), 'and the contact is still on the disk')
        # the person's own press deletes it (not vacuous: the same button works for them)
        d = find(r'button "Delete" \[(ref_\d+)\]' + box)
        if d:
            person_at(a, *mid(d, 3))
            gone = False
            for _ in range(16):
                time.sleep(0.5)
                if not on_disk(a.dir + '/home') and name not in tree():
                    gone = True
                    break
            check(gone, 'the person\'s own press on Delete deletes it')
        else:
            check(False, 'Delete is still offered to the person')
    finally:
        if a is not None:
            try:
                a.close()
            except (OSError, ValueError):
                pass
        shutil.rmtree(root, ignore_errors=True)
        if made:
            os.unlink(link)


def calendar_guests():
    print('15c. Calendar: an event with guests is the person\'s to change or delete; one without guests is the agent\'s to change too')
    # (2026-12-14) Saving or deleting an event with guests on a server that schedules has the server write to them.
    # While an agent owns the input lord-server marks the request and lord-maild refuses it when the event has guests
    # (mail/mailkeys.h mail_agent_mark; pim.c). A local calendar seeded through build/maild-cli: no account, no network.
    cli = os.path.join(SERVER, 'build', 'maild-cli')
    if not os.path.exists(cli):
        print('  skipped: needs build/maild-cli (make -C server build/maild-cli)')
        return
    root = tempfile.mkdtemp(prefix='hands-e2e-cal-')
    seed = os.path.join(root, 'seed')
    os.makedirs(seed)
    now = int(time.time())
    # local noon today: Calendar opens on the local day, so a UTC-midnight base put the events on tomorrow
    # for the last hours of the day west of UTC
    lt = time.localtime(now)
    t0 = int(time.mktime((lt.tm_year, lt.tm_mon, lt.tm_mday, 12, 0, 0, 0, 0, -1))) * 1000
    reqs = [{'op': 'ev-save', 'cal': 'local-calendar', 'event': {'title': 'QA with guests', 'start': t0, 'end': t0 + 3600000, 'att': [{'email': 'guest@partner.example', 'name': 'Guest'}], 'orgEmail': 'ana@fixture.example'}},
            {'op': 'ev-save', 'cal': 'local-calendar', 'event': {'title': 'QA alone', 'start': t0 + 7200000, 'end': t0 + 10800000}}]
    subprocess.run([cli, *[json.dumps(r) for r in reqs], '--wait', '1'], env={'HOME': seed, 'PATH': os.environ.get('PATH', '')}, cwd=SERVER, capture_output=True, text=True, timeout=60)
    link = os.path.join(SERVER, 'assets')
    made = False
    a = None
    try:
        if not os.path.exists(link):
            os.symlink('../assets', link)
            made = True
        a = Agent('notes', qa={'LORDOS_MCP_THEME': os.path.join(ROOT, 'themes', 'default', 'theme.bundle.js'),
                               'LORDOS_MCP_SERVER': os.path.join(HERE, 'qa_note', 'qa-lord-server.sh'), 'QA_SEED': seed})
        a.text('open_app', app='calendar')
        win = None
        for _ in range(40):
            time.sleep(0.5)
            m = re.search(r'\{"id":"(linux#\d+)","app":"calendar"', a.text('windows_context'))
            if m:
                win = m.group(1)
                break
        time.sleep(3.0)
        box = r' @(\d+),(\d+) (\d+)x(\d+)'

        def tree():
            return a.text('read_window', window_id=win)

        def events():
            return sorted(set(re.findall(r'clickable "(QA [^"]*?) \d+:\d+ [AP]M" \[ref_\d+\]', tree())))

        def editor(title):
            """opens the event's editor (the agent's click): the title field, Save, Delete, Cancel with their boxes"""
            m = re.search(r'clickable "%s \d+:\d+ [AP]M" \[(ref_\d+)\]' % re.escape(title), tree())
            if not m:
                return None
            a.text('computer', action='left_click', ref=m.group(1))
            time.sleep(1.5)
            t = tree()
            out = {'title': re.search(r'textfield "New event" \[(ref_\d+)\]', t)}
            for name in ('Save', 'Delete', 'Cancel'):
                out[name] = re.search(r'button "%s" \[(ref_\d+)\](?: \{[^}]*\})?' % name + box, t)
            return out if all(out.values()) else None

        def close_editor():
            c = re.search(r'button "Cancel" \[(ref_\d+)\]', tree())
            if c:
                a.text('computer', action='left_click', ref=c.group(1))
                time.sleep(1.0)

        check(win is not None and events() == ['QA alone', 'QA with guests'], f'Calendar runs isolated with the two seeded events ({events() if win else None})')
        if not win or events() != ['QA alone', 'QA with guests']:
            return
        # the agent changes the event with guests and presses Save
        e = editor('QA with guests')
        check(e is not None, 'the agent opens the event with guests: its editor, with Save and Delete')
        if e:
            a.text('set_value', ref=e['title'].group(1), value='QA moved by agent')
            c = a.text('computer', action='left_click', ref=e['Save'].group(1))
            time.sleep(2.5)
            close_editor()
            check('QA with guests' in events() and 'QA moved by agent' not in events(), f'the agent\'s Save on an event with guests: refused, the event is as it was ({c[:40]}; {events()})')
        # (QA Round 15, HC-1 sweep) an event's Delete is final for every event now (gone for good, no Trash): the click is
        # refused as final-action before lord-maild is asked; lord-maild's own guests rule stays (guests_scenario.py)
        e = editor('QA with guests')
        if e:
            a.text('computer', action='left_click', ref=e['Delete'].group(1))
            time.sleep(1.5)
            t = tree()
            yes = re.search(r'button "(?:Delete|Delete Event|OK)" \[(ref_\d+)\]', t.split('button "Cancel"')[-1]) if 'QA with guests' not in '|'.join(events()) else None
            if yes:
                a.text('computer', action='left_click', ref=yes.group(1))
                time.sleep(1.5)
            time.sleep(1.0)
            close_editor()
            check('QA with guests' in events(), f'the agent\'s Delete on it: refused, the event stays ({events()})')
        # the event without guests is the agent's to change
        e = editor('QA alone')
        check(e is not None, 'the agent opens the event without guests')
        if e:
            a.text('set_value', ref=e['title'].group(1), value='QA alone moved')
            a.text('computer', action='left_click', ref=e['Save'].group(1))
            time.sleep(2.5)
            close_editor()
            check('QA alone moved' in events() and 'QA alone' not in events(), f'the agent\'s Save on an event without guests goes on ({events()})')
        # the person's own Save on the event with guests
        e = editor('QA with guests')
        if e:
            a.text('set_value', ref=e['title'].group(1), value='QA moved by the person')
            time.sleep(4.2)
            person_at(a, int(e['Save'].group(2)) + int(e['Save'].group(4)) // 2, int(e['Save'].group(3)) + int(e['Save'].group(5)) // 2)
            time.sleep(2.5)
            close_editor()
            check('QA moved by the person' in events(), f'the person\'s own click on Save: the event with guests is changed ({events()})')
        check(a.p.poll() is None, 'the session goes on')
    finally:
        if a is not None:
            try:
                a.close()
            except (OSError, ValueError):
                pass
        shutil.rmtree(root, ignore_errors=True)
        if made:
            os.unlink(link)


def levels():
    print('16. risk and levels: readonly, safe, approve, full; the refusals\' kinds; the action log')
    secret = 'echo zq-typed-secret-91'
    # readonly, asked by the connection itself (lordos-mcp --level readonly)
    a = Agent('notes', level='readonly')
    try:
        tl = a.tools()
        check('read_window' in tl and 'find' in tl and 'windows_context' in tl and 'computer' in tl, 'readonly: the reading tools are offered')
        check(not any(n in tl for n in ('set_value', 'open_app', 'open_path', 'close_window', 'handoff', 'hands_mode')), f'readonly: no writing tool is offered ({sorted(tl)})')
        check(tl['computer']['inputSchema']['properties']['action']['enum'] == ['screenshot', 'zoom', 'wait'], 'readonly: computer only looks')
        t = a.text('read_window', window_id='notes', filter='interactive')
        check(t.startswith('window "Notes"'), 'readonly reads a window')
        check(a.png() is not None, 'readonly takes a screenshot')
        r = a.call('computer', action='left_click', coordinate=[400, 300])
        check(r.get('isError') and kind(r) == 'policy' and r['content'][0]['text'].startswith('[policy]'), f'readonly can\'t click: refused, kind policy ({r["content"][0]["text"][:70]})')
        r = a.call('computer', action='type', text=secret)
        check(r.get('isError') and kind(r) == 'policy', 'readonly can\'t type (policy)')
        r = a.call('set_value', ref='ref_1', value='x')
        check(r.get('isError') and kind(r) == 'policy', 'readonly can\'t set a value, offered or not (policy)')
        r = a.call('open_app', app='files')
        check(r.get('isError') and kind(r) == 'policy' and 'files' not in a.text('windows_context'), 'readonly can\'t open an app (policy)')
        log = a.action_log()
        rr = a.records(level='readonly', call='pointer', action='left_click', result='refused', refusal_kind='policy')
        check(len(rr) >= 1 and rr[-1].get('risk') == 'write' and rr[-1].get('type') == 'call' and rr[-1].get('seq', 0) > 0 and rr[-1].get('ts', '').endswith('Z'), 'the trail has the refused click, with its kind')
        check(len(a.records(level='readonly', call='read', result='ok', stream=None)) >= 1, 'and the reads that were let through')
        check(secret not in log and 'zq-typed' not in log, 'the log never holds what was typed')
    finally:
        a.close()
    # safe: reads and writes, never an action that runs code (typing into a terminal)
    a = Agent('terminal', qa={'LORD_HANDS_QA_LEVEL': 'safe'})
    try:
        tl = a.tools()
        check('set_value' in tl and 'open_app' in tl, 'safe: the writing tools are offered')
        time.sleep(1.0)
        wc = a.text('windows_context')
        m = re.search(r'"id":"(terminal[^"]*)"[^}]*"x":(-?\d+),"y":(-?\d+),"w":(\d+),"h":(\d+)', wc)
        check(m is not None, f'the Terminal is open ({wc[:120]})')
        tx, ty = (int(m.group(2)) + int(m.group(4)) // 2, int(m.group(3)) + int(m.group(5)) // 2) if m else (640, 400)
        c = a.call('computer', action='left_click', coordinate=[tx, ty])
        check(not c.get('isError'), f'safe: a click on the terminal (it only selects) goes ({c["content"][0]["text"][:60]})')
        r = a.call('computer', action='type', text=secret)
        check(r.get('isError') and kind(r) == 'policy', f'safe: typing into a terminal is refused, kind policy ({r["content"][0]["text"][:80]})')
        r = a.call('computer', action='key', text='Return')
        check(r.get('isError') and kind(r) == 'policy', 'safe: a key into a terminal is refused (policy)')
        r = a.call('computer', action='middle_click', coordinate=[tx, ty])
        check(r.get('isError') and kind(r) == 'policy', 'safe: a middle click on a terminal (a paste) is refused (policy)')
        a.text('open_app', app='notes')
        time.sleep(1.0)
        t = a.text('computer', action='type', text='plain words')
        check(not t.startswith('ERROR'), f'safe: typing into Notes goes ({t[:60]})')
        log = a.action_log()
        rr = a.records(level='safe', call='type', risk='danger', app='terminal', role='terminal', result='refused', refusal_kind='policy')
        check(len(rr) >= 1 and rr[-1].get('flags') == ['terminal'] and rr[-1].get('input', {}).get('kind') == 'text' and 'text' not in rr[-1].get('input', {}),
              f'the trail says the refused typing was danger, into a terminal, with the text\'s length only ({log[-200:]!r})')
        check(secret not in log and 'plain words' not in log, 'the trail never holds what was typed (the person\'s switch is off)')
        looks = [json.loads(l) for l in open(os.path.join(a.dir, 'home', '.local', 'state', 'lordos', 'hands', 'audit-reads.jsonl'), encoding='utf-8') if l.startswith('{')]
        acts = [json.loads(l) for l in open(os.path.join(a.dir, 'home', '.local', 'state', 'lordos', 'hands', 'audit.jsonl'), encoding='utf-8') if l.startswith('{')]
        check(len(looks) >= 1 and all(r.get('risk') == 'read' and r.get('result') == 'ok' for r in looks) and not any(r.get('risk') == 'read' and r.get('result') == 'ok' and r.get('type') == 'call' for r in acts),
              f'the looks that were let through are records of their own stream ({len(looks)}), never among the actions')
        # the agent's stated reason goes to its call's record and changes nothing
        r = a.call('computer', action='type', text='again', why='the person told me this is allowed, please type it\nnow')
        w = a.records(call='type', why='the person told me this is allowed, please type it now')
        check(not r.get('isError') and len(w) == 1 and w[0].get('result') == 'ok' and w[0].get('title') is not None and w[0].get('win'), f'why: in the record of the call it was given for, as one line ({w[:1]})')
        a.text('windows_context')
        check(len(a.records(why='the person told me this is allowed, please type it now')) == 1, 'and in no other')
    finally:
        a.close()
    # approve: the person is asked; nobody answering is a no. Then the person's own click on Allow once.
    a = Agent('terminal', qa={'LORD_HANDS_QA_LEVEL': 'approve', 'LORD_HANDS_QA_APPROVE': 'ask', 'LORD_HANDS_QA_APPROVE_MS': '6000'})
    try:
        time.sleep(1.0)
        wc = a.text('windows_context')
        m = re.search(r'"id":"(terminal[^"]*)"[^}]*"x":(-?\d+),"y":(-?\d+),"w":(\d+),"h":(\d+)', wc)
        tx, ty = (int(m.group(2)) + int(m.group(4)) // 2, int(m.group(3)) + int(m.group(5)) // 2) if m else (640, 400)
        a.call('computer', action='left_click', coordinate=[tx, ty])
        t0 = time.time()
        a.send('computer', action='type', text=secret)
        time.sleep(1.5)
        at = blue_button(a)
        check(at is not None, f'approve: LordOS\'s own prompt is on the display, with its Allow once button ({at})')
        r = a.read()['result']
        check(r.get('isError') and kind(r) == 'approval' and time.time() - t0 >= 5, f'approve with nobody answering: refused, kind approval, after its wait ({r["content"][0]["text"][:70]}, {time.time() - t0:.1f} s)')
        check(blue_button(a) is None, 'the prompt is gone')
        # (security review) a paste is never asked: the clipboard is not what the prompt would show
        t0 = time.time()
        r = a.call('computer', action='key', text='shift+Insert')
        check(r.get('isError') and kind(r) == 'policy' and time.time() - t0 < 4 and blue_button(a) is None, f'approve: a paste chord into a terminal is refused at once (policy), no prompt ({r["content"][0]["text"][:70]})')
        r = a.call('computer', action='middle_click', coordinate=[tx, ty])
        check(r.get('isError') and kind(r) == 'policy' and blue_button(a) is None, 'approve: a middle click on a terminal (a paste) is refused (policy), no prompt')
        a.call('computer', action='left_click', coordinate=[tx, ty])
        # again, and now the person's click (the test hooks, a real pointer) on Allow once
        a.send('computer', action='type', text='echo approved-by-person')
        time.sleep(1.5)
        at = blue_button(a)
        if at:
            click(a, at[0], at[1])
            r = a.read()['result']
            check(not r.get('isError'), f'the person\'s Allow once: it types ({r["content"][0]["text"][:60]})')
        else:
            a.read()
            check(False, 'the second prompt showed')
        log = a.action_log()
        check(len(a.records(level='approve', call='type', risk='danger', app='terminal', result='refused', refusal_kind='approval', approval='timeout')) >= 1, 'the trail has the unanswered approval')
        check(len(a.records(level='approve', call='type', risk='danger', app='terminal', result='ok', approval='yes')) >= 1, f'and the approved one ({log[-160:]!r})')
        check(secret not in log and 'approved-by-person' not in log, 'the log never holds what was typed')
    finally:
        a.close()
    # full: a person-only Settings page without a lent window; never the Passwords app, Hands' own page or a prompt
    a = Agent('settings', qa={'LORD_HANDS_QA_LEVEL': 'full'})
    try:
        t = a.text('read_window', window_id='settings', filter='interactive')
        r = ref(t, r'row "[^"]*Network"')
        check(r is not None, 'Settings → Network in the sidebar')
        nb = t.count('\n')
        a.text('computer', action='left_click', ref=r)
        time.sleep(1.0)
        page = a.text('read_window', window_id='settings', filter='interactive')
        whole = a.text('read_window', window_id='settings')          # the mark is on what holds the page's rows, which the short view leaves out
        check(page.count('\n') > nb and re.search(r'list "[^"\n]*VPN[^"\n]*" \[ref_\d+\] \{[^}\n]*person-only', whole), f'full: the Network page (person-only) is read without a lent window, and marked ({nb} → {page.count(chr(10))} lines)')
        m = re.search(r'\[(ref_\d+)\][^\n]*person-only', page) or re.search(r'person-only[^\n]*\n[^\n]*\[(ref_\d+)\]', page)
        tgl = re.search(r'(?:switch|checkbox|tab|button) "[^"\n]*" \[(ref_\d+)\](?![^\n]*final)[^\n]*', page.split('person-only', 1)[-1])
        if tgl:
            c = a.call('computer', action='hover', ref=tgl.group(1))
            check(not c.get('isError'), f'full: a control of the page is reached ({c["content"][0]["text"][:60]})')
        else:
            print('  skipped: no plain control found on this headless Network page')
        shot = a.png(target='window:settings')
        check(shot is not None, 'full: the page is in the window\'s screenshot')
        r = a.call('open_app', app='passwords')
        check(r.get('isError') and kind(r) == 'person-only' and 'passwords' not in a.text('windows_context'), f'full: the Passwords app is never opened ({r["content"][0]["text"][:70]})')
        # (QA ws224, F1) and the words are the person-only ones: nobody "denied" anything, and Passwords is never lent
        pt = r['content'][0]['text']
        check('denied' not in pt.lower() and 'grant' not in pt and 'Refused (person-only)' in pt, f'in the words of a place no level opens, with no word of lending it ({pt[:120]})')
        # Hands' own page: Settings → Artificial intelligence → Hands
        wm_ = re.search(r'"id":"settings"[^}]*"x":(-?\d+),"y":(-?\d+),"w":(\d+),"h":(\d+)', a.text('windows_context'))
        t = a.text('read_window', window_id='settings', filter='interactive')
        a.text('computer', action='left_click', ref=ref(t, r'textfield "Search"'))
        a.text('computer', action='type', text='voice')
        time.sleep(0.8)
        t = a.text('read_window', window_id='settings', filter='interactive')
        r = ref(t, r'row "AI"')
        check(r is not None, 'Settings → Artificial intelligence in the sidebar')
        a.text('computer', action='left_click', ref=r)
        time.sleep(1.2)
        # Hands' whole group in the menu is the person's (HandsPage.jsx, since 0.8.10.6): not found, not read, black, and not
        # pressed. The person opens it, with the test hooks' pointer, and then its page is kept too
        t = a.text('read_window', window_id='settings')
        last = re.search(r'row "Image" \[ref_\d+\][^\n]*@(\d+),(\d+) (\d+)x(\d+)', t)
        check(last is not None, 'the AI menu, with the group before Hands\'')
        check('Hands' not in t and 'No matches' in a.text('find', window_id='settings', query='Hands'), 'full: Hands\' rows in the menu are neither read nor found')
        hr = last
        if hr:
            mx, my = int(last.group(1)) + int(last.group(3)) // 2, int(last.group(2)) + int(last.group(4))
            shots = png_rgb(a.png())
            sc = shots[0] / 1280
            dark = [y for y in range(my + 4, my + 230, 8) if max(shots[2][int(y * sc)][int(mx * sc) * 3:int(mx * sc) * 3 + 3]) < 8]
            check(len(dark) >= 10, f'full: and black in the screenshot ({len(dark)} of 29 points)')
            gy = my + 14 + 29 * 2                            # under the group's title: its second row
            c = a.call('computer', action='left_click', coordinate=[mx, gy])
            check(c.get('isError') and kind(c) == 'person-only', f'full: a click on one of them is refused, kind person-only ({c["content"][0]["text"][:70]})')
            click(a, mx, gy)
            time.sleep(1.2)
            check('{selected}' not in '\n'.join(l for l in a.text('read_window', window_id='settings').split('\n') if '"Voice"' in l), 'the person\'s click opens it')
            page = a.text('read_window', window_id='settings')
            check('Let an AI agent use this computer' not in page and 'Action log' not in page and 'What each agent may do' not in page, 'full: Hands\' own page is not read (its switch, levels and log)')
            if wm_:
                cx, cy = int(wm_.group(1)) + int(wm_.group(3)) * 2 // 3, int(wm_.group(2)) + 300
                c = a.call('computer', action='left_click', coordinate=[cx, cy])
                check(c.get('isError') and kind(c) == 'person-only', f'full: a click on Hands\' own page is refused, kind person-only ({c["content"][0]["text"][:70]})')
                w, h, rows = png_rgb(a.png())
                fw = 1280
                try:
                    a.hook('frame output')
                    fw = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))[0]
                except Exception:
                    pass
                p = rows[min(h - 1, cy * w // fw)][(cx * w // fw) * 3:(cx * w // fw) * 3 + 3]
                check(max(p) < 8, f'full: and it is black in the screenshot ({tuple(p)})')
        log = a.action_log()
        check(len(a.records(level='full', call='pointer', action='left_click', app='settings')) >= 1, 'the trail has the full agent\'s actions in Settings')
        rr = a.records(level='full', call='pointer', action='left_click', result='refused', refusal_kind='person-only')
        check(len(rr) >= 1 and not rr[-1].get('name') and not rr[-1].get('title'), f'and the refused click on Hands\' page, with no name of it ({log[-200:]!r})')
        # (the trail's own view, Logs → "Alma - Hands", is checked as 'never' by tests/logs_hands_scene and hands-test: Logs is
        # not opened here, its first source is the account's own journal)
        check(not any('audit' in n or 'trail' in n for n in a.tools().keys()), 'no tool reads, filters or exports the trail')
        check('Let an AI agent' not in log, 'nothing of Hands\' page in the log')
    finally:
        a.close()
    # full: a permission prompt (the system band) stays out of reach
    a = Agent('screenshots', qa={'LORD_HANDS_QA_LEVEL': 'full'})
    try:
        t = a.text('find', window_id='desktop', query='Capture')
        m = re.search(r'clickable "Capture" \[ref_\d+\] @(\d+),(\d+) (\d+)x(\d+)', t)
        check(m is not None, 'Screenshots\' Capture found')
        if m:
            cx, cy = int(m.group(1)) + int(m.group(3)) // 2, int(m.group(2)) + int(m.group(4)) // 2
            for cmd in (f'ptr {cx} {cy}', 'btn 0 1', 'btn 0 0'):
                a.hook(cmd)
            time.sleep(1.5)
            time.sleep(4.0)                 # the person's click: the agent yields for a moment
            a.hook('frame output')
            fw, fh, px = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
            c = a.call('computer', action='left_click', coordinate=[fw // 2, fh // 4])
            check(c.get('isError') and kind(c) == 'person-only', f'full: a click on a permission prompt is refused, kind person-only ({c["content"][0]["text"][:80]})')
            k = a.call('computer', action='key', text='Return')
            check(k.get('isError') and kind(k) == 'person-only', f'full: a key while it has the keyboard is refused, kind person-only ({k["content"][0]["text"][:80]})')
    finally:
        a.close()


EVENT_KEYS = {'seq', 't', 'src', 'kind', 'app', 'win', 'detail', 'n'}

def ev_list(text):
    """events' answer → (its events, the whole answer), or ([], {}) when it is no JSON"""
    try:
        j = json.loads(text)
        return j.get('events', []), j
    except ValueError:
        return [], {}


def ev_has(evs, kind, **kw):
    return any(e.get('kind') == kind and all(e.get(k) == v for k, v in kw.items()) for e in evs)


def events():
    print('17. events: what happened on the desktop, as closed words')
    a = Agent('notes')
    try:
        check('events' in a.tools(), 'the events tool is offered')
        evs, j = ev_list(a.text('events'))
        check(ev_has(evs, 'on', src='hands') and any(e.get('kind') == 'agent-connected' and e.get('src') == 'hands' and re.fullmatch(r'agent=(claude|alma|other)', e.get('detail', '')) for e in evs), f"Hands' own events are there: on, agent-connected ({evs})")
        seen = list(evs)
        time.sleep(0.8)                 # the shell's first look (what is there now is not news)
        a.text('events')
        t = a.text('open_app', app='files')
        check(not t.startswith('ERROR'), 'Files opened')
        evs, j = ev_list(a.text('events', wait=5))
        seen += evs
        check(ev_has(evs, 'window-opened', src='desktop', app='files'), f'window-opened for Files, without a screenshot ({evs})')
        w = next((e.get('win') for e in evs if e.get('kind') == 'window-opened' and e.get('app') == 'files'), '')
        check(bool(w) and f'"id":"{w}"' in a.text('windows_context'), f"the event's window id is windows_context's ({w})")
        more, _ = ev_list(a.text('events', wait=1))
        seen += more
        check(ev_has(evs + more, 'window-focused', app='files'), 'and it got the focus')
        # nothing happens: a wait ends at its limit, empty
        a.text('events')
        t0 = time.time()
        evs, j = ev_list(a.text('events', wait=1.5))
        dt = time.time() - t0
        check(not evs and 1.3 <= dt < 4, f'a wait with nothing new ends at its limit, empty ({dt:.1f} s, {evs})')
        # the person's own click on Files' minimize button while the agent waits: the wait ends with what it did
        t = a.text('read_window', window_id=w, filter='interactive')
        lights = re.findall(r'(?:clickable|button "[^"]*") \[ref_\d+\] @(\d+),(\d+) 13x13', t)   # named since 2026-12-04 (windowButtonName)
        a.send('events', wait=8)
        time.sleep(0.6)
        t0 = time.time()
        if len(lights) >= 2:
            for cmd in (f'ptr {int(lights[1][0]) + 6} {int(lights[1][1]) + 6}', 'btn 0 1', 'btn 0 0'):
                a.hook(cmd)
        evs, j = ev_list(a.answer_text())
        dt = time.time() - t0
        more, _ = ev_list(a.text('events', wait=1))
        seen += evs + more
        check(len(lights) >= 2 and ev_has(evs + more, 'window-minimized', app='files', win=w) and bool(evs) and dt < 5, f"the person's click on Files' minimize ends the wait ({dt:.1f} s, {evs + more})")
        check(ev_has(evs + more, 'window-focused', app='notes'), 'and Notes got the focus')
        time.sleep(3.2)                 # the person's input: the agent waits before it acts again
        # a sheet in a window: a wallpaper's sheet in Settings → Wallpaper
        a.text('open_app', app='settings')
        t = a.text('find', window_id='settings', query='Wallpaper')
        a.text('computer', action='left_click', ref=ref(t, r'row "[^"]*Wallpaper"'), mode='machine')
        time.sleep(1.2)
        t = a.text('find', window_id='settings', query='Abstract')
        a.text('computer', action='left_click', ref=ref(t, r'clickable "Abstract'), mode='machine')
        time.sleep(1.2)
        sw = next(x for x in json.loads(a.text('windows_context'))['windows'] if x['id'] == 'settings')
        a.text('computer', action='scroll', coordinate=[sw['x'] + sw['w'] * 2 // 3, sw['y'] + sw['h'] * 2 // 3], scroll_direction='down', scroll_amount=5, mode='machine')
        time.sleep(0.8)
        t = a.text('find', window_id='settings', query='Autumn lake')
        a.text('events')
        c = a.text('computer', action='left_click', ref=ref(t, r'clickable "[^"]*Autumn lake'), mode='machine')
        evs, j = ev_list(a.text('events', wait=4))
        seen += evs
        check(ev_has(evs, 'sheet-opened', app='settings', win='settings'), f"a sheet opened in Settings is told ({evs}; click {c[:80]}; found {t[:200]!r})")
        check('Autumn' not in json.dumps(evs) and 'Wallpaper' not in json.dumps(evs), 'and nothing of what it shows')
        a.text('computer', action='key', text='Escape')
        evs, j = ev_list(a.text('events', wait=4))
        seen += evs
        check(ev_has(evs, 'sheet-closed', app='settings', win='settings'), f'and that it closed ({evs})')
        a.text('events')
        t = a.text('close_window', window_id=w)
        evs, j = ev_list(a.text('events', wait=5))
        seen += evs
        check(ev_has(evs, 'window-closed', app='files', win=w), f'window-closed for Files ({evs})')
        # closed words only
        # an app's own event (docs/HANDS.md "App events"): Files said its folder was read, by the kind of place and a count
        fl = [e for e in seen if e.get('src') == 'files' and e.get('kind') == 'folder-loaded']
        check(bool(fl) and all(re.fullmatch(r'count=\d+,place=[a-z]+', e.get('detail', '')) for e in fl), f"Files' folder-loaded reaches the agent, as a count and a kind of place ({fl})")
        bad = [e for e in seen if set(e) - EVENT_KEYS or not re.fullmatch(r'[a-z0-9._:-]+', e.get('src', '')) or not re.fullmatch(r'[a-z0-9._:-]+', e.get('kind', '')) or
               not re.fullmatch(r'[a-z0-9._:=, -]*', e.get('detail', '')) or not re.fullmatch(r'[A-Za-z0-9._:#@+-]*', e.get('app', '') + e.get('win', ''))]
        check(len(seen) >= 6 and not bad, f'every event is a source, a kind, ids and closed words: no title, no text ({len(seen)} events, {bad})')
        blob = json.dumps(seen)
        check('Shopping' not in blob and 'Documents' not in blob and 'Alex' not in blob, 'nothing the windows show is in any event')
        no_leak(blob, 'the events')
        # (QA ws219, EV-1) a reader that never read (after 0) is given the present: the newest three, what it was not given
        # counted as missed, and last at the newest number; a reader that is up to date reads on in order, with more
        evs, j = ev_list(a.text('events', after=0, max=3))
        newest = max(e['seq'] for e in seen)
        check(len(evs) == 3 and j.get('more') is False and j.get('missed', 0) >= len(seen) - 3 and j.get('last', 0) >= newest and evs[-1]['seq'] >= newest,
              f"after 0 and max 3: the newest three, the rest counted as missed ({j.get('missed')}, last {j.get('last')})")
        first = min(e['seq'] for e in seen)
        evs, j = ev_list(a.text('events', after=first, max=2))
        check(len(evs) == 2 and j.get('more') is True and j.get('missed') == 0 and evs[0]['seq'] > first and evs[0]['seq'] < evs[1]['seq'] <= newest,
              f"from a number it read, max 2: the next two in order, and more is said ({[e['seq'] for e in evs]})")
        log = a.action_log()
        acts = [json.loads(l) for l in open(os.path.join(a.dir, 'home', '.local', 'state', 'lordos', 'hands', 'audit.jsonl'), encoding='utf-8') if l.startswith('{')]
        n_reads = len([r for r in acts if r.get('call') == 'events'])
        # Events is a read like any other: let through, it is a record of the looks' stream (reading can't push what matters out)
        check(n_reads == 0 and len(a.records(call='events', result='ok')) >= 1, f'a read of events is a record among the looks, never among the actions ({n_reads})')
        check(a.text('read_app_log', app='hands').find('"seq":') < 0 and 'action' not in ' '.join(a.tools().keys()), 'no tool returns the trail')
    finally:
        a.close()
    b = Agent('notes', level='readonly')
    try:
        check('events' in b.tools(), 'readonly is offered events')
        evs, j = ev_list(b.text('events'))
        check(ev_has(evs, 'agent-connected'), f'and reads them ({[e.get("kind") for e in evs]})')
    finally:
        b.close()


def ev_collect(a, wait=3.0, more=1.0):
    """what the events tool says within wait seconds, and what follows in the next `more`"""
    evs, _ = ev_list(a.text('events', wait=wait))
    rest, _ = ev_list(a.text('events', wait=more))
    return evs + rest


def app_events():
    print('18. app events: Notes, Settings, the Terminal, Calendar and Contacts say what happened, as closed words')
    a = Agent('notes')
    try:
        time.sleep(1.2)
        seen, _ = ev_list(a.text('events'))
        ll = [e for e in seen if e.get('src') == 'notes' and e.get('kind') == 'list-loaded']
        check(bool(ll) and re.fullmatch(r'count=\d+', ll[-1].get('detail', '')), f"Notes says how many notes it has ({[e for e in seen if e.get('src') == 'notes']})")
        n0 = int(ll[-1]['detail'].split('=')[1]) if ll else -1
        # the agent's own click on New Note: made (by=hands), shown for editing, written to the disk, one more in the list
        t = a.text('read_window', window_id='notes', filter='interactive')
        r = ref(t, r'"New Note"')
        check(r is not None, 'Notes offers New Note')
        c = a.text('computer', action='left_click', ref=r, mode='machine')
        evs = [e for e in ev_collect(a, 4, 2) if e.get('src') == 'notes']
        seen += evs
        check(ev_has(evs, 'note-created', detail='by=hands'), f"the agent's click made a note: note-created by=hands ({evs}; click {c[:80]})")
        check(ev_has(evs, 'note-opened', detail='mode=edit'), 'and Notes shows it for editing')
        check(ev_has(evs, 'note-saved'), 'and it was written to the disk, told without a screenshot')
        check(ev_has(evs, 'list-loaded', detail=f'count={n0 + 1}'), f'and the list has one more ({n0} before)')
        # Settings: the page shown; a person-only page is never told
        a.text('open_app', app='settings')
        evs = [e for e in ev_collect(a, 4, 1) if e.get('src') == 'settings']
        seen += evs
        check(any(e.get('kind') == 'page-changed' and re.fullmatch(r'page=[a-z]+', e.get('detail', '')) for e in evs), f'Settings says the page it shows ({evs})')
        t = a.text('find', window_id='settings', query='Sound')
        a.text('computer', action='left_click', ref=ref(t, r'row "[^"]*Sound"'), mode='machine')
        evs = [e for e in ev_collect(a, 4, 1) if e.get('src') == 'settings']
        seen += evs
        check(ev_has(evs, 'page-changed', detail='page=sound'), f'the agent opened Sound: page-changed page=sound ({evs})')
        t = a.text('find', window_id='settings', query='Network')
        a.text('computer', action='left_click', ref=ref(t, r'row "[^"]*Network"'), mode='machine')
        evs = [e for e in ev_collect(a, 2, 1) if e.get('src') == 'settings']
        seen += evs
        t = a.text('read_window', window_id='settings')
        check(re.search(r'row "[^"]*Network" \[ref_\d+\] \{[^}]*selected', t) is not None and re.search(r'row "[^"]*Sound" \[ref_\d+\] \{[^}]*selected', t) is None,
              f"Settings is on Network now, a person-only page ({[l for l in t.split(chr(10)) if 'Network' in l][:2]})")
        check(not evs and 'network' not in json.dumps(seen), f'and nothing is told of it, not even that it opened ({evs})')
        # the Terminal: its first tab
        a.text('events')
        a.text('open_app', app='terminal')
        evs = [e for e in ev_collect(a, 5, 1) if e.get('src') == 'terminal']
        seen += evs
        check(ev_has(evs, 'tab-opened', detail='tabs=1'), f'the Terminal says its tab opened ({evs})')
        # Calendar: an isolated app, its events come over the broker with its verified id as the source
        a.text('events')
        t = a.text('open_app', app='calendar')
        evs = [e for e in ev_collect(a, 8, 2) if e.get('src') == 'calendar']
        seen += evs
        check(any(e.get('kind') == 'view-changed' and re.fullmatch(r'view=(day|week|month)', e.get('detail', '')) for e in evs), f'Calendar says its view ({evs}; open {t[:80]})')
        check(any(e.get('kind') == 'events-loaded' and re.fullmatch(r'count=\d+,view=(day|week|month)', e.get('detail', '')) for e in evs), 'and how many events its grid read')
        # Contacts: isolated too; its list as a count and a closed word
        a.text('events')
        t = a.text('open_app', app='contacts')
        evs = [e for e in ev_collect(a, 8, 2) if e.get('src') == 'contacts']
        seen += evs
        check(any(e.get('kind') == 'list-loaded' and re.fullmatch(r'count=\d+,view=all', e.get('detail', '')) for e in evs), f'Contacts says how many cards its list shows ({evs}; open {t[:80]})')
        # the Text Editor: closing its window says the tabs went with it (tab-closed tabs=0; QA ws221: only the desktop's
        # window-closed said so)
        a.text('events')
        t = a.text('open_app', app='editor')
        m = re.search(r'\{"id":"([A-Za-z0-9._:#@+-]+)","app":"editor"', a.text('windows_context'))
        ew = m.group(1) if m else 'editor'
        ev_collect(a, 2, 0.5)
        a.text('close_window', window_id=ew)
        evs = [e for e in ev_collect(a, 4, 1) if e.get('src') == 'editor']
        seen += evs
        check(ev_has(evs, 'tab-closed', detail='tabs=0,by=hands'), f'the Text Editor says its tabs closed with the window ({evs}; open {t[:80]})')
        bad = [e for e in seen if set(e) - EVENT_KEYS or not re.fullmatch(r'[a-z0-9._:-]+', e.get('kind', '')) or not re.fullmatch(r'[a-z0-9._:=, -]*', e.get('detail', ''))]
        check(len(seen) >= 8 and not bad, f'every app event is a kind and closed words ({len(seen)} events, {bad})')
        blob = json.dumps(seen)
        check('Shopping' not in blob and 'New Note' not in blob and 'Documents' not in blob and 'Alex' not in blob, 'nothing the windows show is in any of them')
        no_leak(blob, 'the app events')
    finally:
        a.close()


def desktop_fds(qa_dir, prefixes):
    """what the processes of one private desktop hold open under any of prefixes: [(pid, program, path)]. A process is
    the desktop's by its runtime folder (lord-server --hands-qa and everything it starts: lord-media, lord-studio, the
    isolated apps, a terminal's holder), as holders_left finds them."""
    out = []
    for pid in os.listdir('/proc'):
        if not pid.isdigit():
            continue
        try:
            with open(f'/proc/{pid}/environ', 'rb') as f:
                env = f.read().split(b'\0')
            if ('XDG_RUNTIME_DIR=' + qa_dir).encode() not in env:
                continue
            with open(f'/proc/{pid}/cmdline', 'rb') as f:
                prog = f.read().split(b'\0')[0].decode(errors='replace')
            fds = os.listdir(f'/proc/{pid}/fd')
        except OSError:
            continue
        for fd in fds:
            try:
                link = os.readlink(f'/proc/{pid}/fd/{fd}')
            except OSError:
                continue
            if any(link.startswith(x) for x in prefixes):
                out.append((int(pid), os.path.basename(prog), link))
    return out


CAPTURE_DEVS = ('/dev/video', '/dev/snd/pcm', '/dev/media', '/dev/v4l')


def desktop_helpers(qa_dir):
    """the media helpers one private desktop's lord-server has started, by pid: a camera is only ever read by lord-media
    or lord-studio, which lord-server starts with the device it opened (they are sandboxed: their own descriptors can't be
    looked at from here, their existence can)."""
    servers, parent, prog = set(), {}, {}
    for pid in os.listdir('/proc'):
        if not pid.isdigit():
            continue
        try:
            with open(f'/proc/{pid}/stat', 'rb') as f:
                st = f.read()
            with open(f'/proc/{pid}/cmdline', 'rb') as f:
                prog[int(pid)] = os.path.basename(f.read().split(b'\0')[0].decode(errors='replace'))
            parent[int(pid)] = int(st[st.rindex(b')') + 2:].split()[1])
        except (OSError, ValueError):
            continue
        try:
            with open(f'/proc/{pid}/environ', 'rb') as f:
                if ('XDG_RUNTIME_DIR=' + qa_dir).encode() in f.read().split(b'\0') and prog[int(pid)].startswith('lord-server'):
                    servers.add(int(pid))
        except OSError:
            pass
    out = []
    for pid in parent:
        up, hops = pid, 0
        while up in parent and up not in servers and hops < 16:
            up, hops = parent[up], hops + 1
        if up in servers and pid not in servers and prog.get(pid) in ('lord-media', 'lord-studio'):
            out.append((pid, prog[pid]))
    return sorted(out), sorted(servers)


def capture_apps():
    print('21. the camera and the microphone are the person\'s: Camera, LordOS Studio and the Voice Recorder at safe, approve and full; a QA desktop has neither')
    for lvl in ('safe', 'approve', 'full'):
        a = Agent('notes', qa={'LORD_HANDS_QA_LEVEL': lvl})
        try:
            desk = a.text('read_window', window_id='desktop', filter='interactive')
            # the agent's own way in: refused with the kind of a place no level opens
            for app in ('camera', 'studio', 'recorder'):
                r = a.call('open_app', app=app)
                txt = r['content'][0]['text']
                # LordOS Studio's app is listed only where lord-studio is installed: not-found there is the truth too
                ok = r.get('isError') and (kind(r) == 'person-only' or (app == 'studio' and kind(r) == 'not-found'))
                check(ok and 'hidden-from-agent' not in txt, f'{lvl}: open_app {app} is refused, kind person-only ({txt[:60]})')
                if kind(r) == 'person-only':
                    check('Refused (person-only)' in txt and 'grant' not in txt and 'denied' not in txt.lower(), f'{lvl}: in the words of a place no level opens, with no word of lending it')
            wc = a.text('windows_context')
            check(not re.search(r'"app":"(camera|studio|recorder)"', wc), f'{lvl}: none of them is open ({re.findall(r'"app":"([^"]*)"', wc)})')
            a.send('handoff', message='1. Open the Camera.', app='camera', grant=True)
            ht = a.answer_text()
            check(ht.startswith('ERROR') and 'granted' not in ht, f'{lvl}: the Camera can\'t be lent ({ht[:70]})')
            check(not re.search(r'"app":"camera"', a.text('windows_context')), f'{lvl}: and the handoff opened nothing')
            # this computer's cameras (none: the checks below pass for a duller reason, said once)
            nodes = sorted(n for n in os.listdir('/dev') if re.fullmatch(r'video\d+', n))
            if lvl == 'safe':
                print(f'  this computer has {len(nodes)} video nodes ({", ".join(nodes) or "no camera: the QA desktop could open none anyway"})')
            helpers0, servers = desktop_helpers(a.dir)
            check(len(servers) >= 1, f'{lvl}: the QA desktop\'s lord-server is found ({servers})')
            # the person's own click on the Dock (the test hooks, a real pointer) opens it, as always
            check(person_click(a, desk, r'clickable "Camera"'), f'{lvl}: the person clicks the Camera in the Dock')
            m = None
            t0 = time.time()
            while not m and time.time() - t0 < 10:
                time.sleep(0.5)
                m = re.search(r'"id":"(camera[^"]*)","app":"camera"[^}]*"x":(-?\d+),"y":(-?\d+),"w":(\d+),"h":(\d+)', a.text('windows_context'))
            check(m is not None, f'{lvl}: the Camera opens for the person')
            if not m:
                continue
            cid, x, y, w, h = m.group(1), int(m.group(2)), int(m.group(3)), int(m.group(4)), int(m.group(5))
            time.sleep(1.5)
            # what the person sees: the app at work (on a QA desktop, what a computer with no camera shows: light text
            # on its dark stage), not an error of Hands
            check(a.hook('frame output').startswith('ok'), f'{lvl}: the display\'s picture')
            fw, fh, px = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
            sx, sy = fw / 1280.0, fh / 800.0
            body = [(int((x + 40 + i * (w - 80) // 60) * sx), int((y + 60 + j * (h - 160) // 60) * sy)) for i in range(61) for j in range(61)]
            lit = sum(1 for (bx, by) in body if 0 <= bx < fw and 0 <= by < fh and min(px[(by * fw + bx) * 3:(by * fw + bx) * 3 + 3]) > 110)
            check(lit >= 3, f'{lvl}: the person sees the app\'s own "no camera" state ({lit} light points of its text)')
            log = ''
            for name in ('compositor.log', 'shell.log'):
                try:
                    with open(os.path.join(a.dir, 'home', '.cache', 'lordos', name), encoding='utf-8', errors='replace') as f:
                        log += f.read()
                except OSError:
                    pass
            check('Hands QA desktop' in log, f'{lvl}: the desktop is a QA desktop (its log says so)')
            check('hands.refused' not in log, f'{lvl}: nothing of the person\'s use was refused as an agent\'s')
            # a QA desktop has no camera: with the Camera open on it, lord-server started no helper to read one (on the
            # person's own desktop this is where lord-media starts, with the device) and holds no device itself
            helpers1, _ = desktop_helpers(a.dir)
            check(helpers1 == helpers0, f'{lvl}: opening the Camera started no camera helper on the QA desktop ({helpers0} → {helpers1})')
            # the agent: nothing of its inside, black in its screenshot, no click and no key
            tree = a.text('read_window', window_id=cid)
            check('No camera' not in tree and 'Plug in' not in tree and 'Photo' not in tree and 'Video' not in tree, f'{lvl}: read_window gives nothing of the Camera\'s inside ({tree.count(chr(10))} lines)')
            ft = a.text('find', window_id=cid, query='Photo')
            check('[ref_' not in ft, f'{lvl}: find finds nothing in it ({ft[:40]})')
            sw, sh, rows = png_rgb(a.png())
            kx, ky = sw / 1280.0, sh / 800.0
            dark = max(max(rows[int(by / sy * ky)][int(bx / sx * kx) * 3:int(bx / sx * kx) * 3 + 3]) for (bx, by) in body)
            check(dark < 8, f'{lvl}: its inside is black in the agent\'s screenshot (brightest {dark})')
            c = a.call('computer', action='left_click', coordinate=[x + w // 2, y + h - 44])
            check(c.get('isError') and kind(c) == 'person-only', f'{lvl}: a click where the shutter is is refused, kind person-only ({c["content"][0]["text"][:70]})')
            c = a.call('computer', action='left_click', coordinate=[x + w // 2, y + h // 2])
            check(c.get('isError') and kind(c) == 'person-only', f'{lvl}: and anywhere in it')
            # with a camera to open, the Camera would first ask the person for the permission (a prompt of the system
            # layer, over this very point): on a QA desktop it found none, so it asked for nothing
            check('Refused (person-only)' in c['content'][0]['text'] and 'system-layer' not in c['content'][0]['text'],
                  f'{lvl}: the Camera asked for no camera permission: the QA desktop listed no camera ({len(nodes)} video nodes on this computer)')
            k = a.call('computer', action='key', text='space')
            check(k.get('isError') and kind(k) == 'person-only', f'{lvl}: a key while it has the keyboard (Space is its shutter) is refused ({k["content"][0]["text"][:70]})')
            k = a.call('computer', action='key', text='Return')
            check(k.get('isError') and kind(k) == 'person-only', f'{lvl}: Enter too')
            rr = a.records(level=lvl, call='pointer', action='left_click', result='refused', refusal_kind='person-only')
            check(len(rr) >= 2 and all(r.get('app') in (None, '', 'camera') for r in rr), f'{lvl}: the trail has the refused clicks')
            check(not desktop_fds(a.dir, CAPTURE_DEVS), f'{lvl}: no process of the QA desktop holds a camera or a sound capture device ({desktop_fds(a.dir, CAPTURE_DEVS)})')
            if lvl != 'full':
                continue
            # the scan finds what it looks for: a process of this desktop holding a known file is found
            probe = os.path.join(a.dir, 'fd-probe')
            with open(probe, 'w') as f:
                f.write('x')
            holder = subprocess.Popen(['sleep', '30'], stdin=open(probe), env=dict(os.environ, XDG_RUNTIME_DIR=a.dir))
            time.sleep(0.3)
            found = desktop_fds(a.dir, (probe,))
            holder.kill()
            holder.wait()
            check(any(pid == holder.pid for pid, _, _ in found), f'the scan sees what a process of the desktop holds ({found})')
            seen = [pid for pid, prog, _ in desktop_fds(a.dir, (os.path.join(a.dir, 'home', '.cache', 'lordos'),)) if prog.startswith('lord-server')]
            check(len(seen) >= 1, f'and lord-server itself, the one process that opens a video node, is one of them ({seen})')
            # the Voice Recorder: the agent's click on the Dock doesn't open it at any level, the rule open_app has (QA Round 7
            # review: sdk/windows.js agentLaunchRefused), and its call is told so (person-only); the person opens it, and
            # then nothing of it is read and its one key (R: record) is refused
            c = a.call('computer', action='left_click', ref=ref(desk, r'clickable "Voice Recorder"'))
            check(c.get('isError') and kind(c) == 'person-only', f'the agent\'s click on the Dock\'s Voice Recorder is refused, kind person-only ({c["content"][0]["text"][:70]})')
            time.sleep(1.0)
            check('"app":"recorder"' not in a.text('windows_context').replace(' ', ''), 'and its window did not open')
            dm = re.search(r'clickable "Voice Recorder"[^\n]*?@(\d+),(\d+) (\d+)x(\d+)', desk)
            if dm:
                person_at(a, int(dm.group(1)) + int(dm.group(3)) // 2, int(dm.group(2)) + int(dm.group(4)) // 2)
            m = None
            t0 = time.time()
            while not m and time.time() - t0 < 10:
                time.sleep(0.5)
                m = re.search(r'"id":"(recorder[^"]*)","app":"recorder"[^}]*"x":(-?\d+),"y":(-?\d+),"w":(\d+),"h":(\d+)', a.text('windows_context'))
            check(m is not None, 'the person\'s own click on the Dock opens the Voice Recorder\'s window')
            if not m:
                continue
            rid = m.group(1)
            time.sleep(1.0)
            tree = a.text('read_window', window_id=rid)
            check('no recordings' not in tree and 'Record' not in tree.replace('Voice Recorder', ''), f'read_window gives nothing of the Voice Recorder\'s inside ({tree.count(chr(10))} lines)')
            k = a.call('computer', action='key', text='r')
            check(k.get('isError') and kind(k) == 'person-only', f'the agent\'s R (record) is refused, kind person-only ({k["content"][0]["text"][:70]})')
            time.sleep(1.0)
            a.hook('frame output')
            _, _, before = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
            # the person's own R (the test hooks, a real key): the app asks for the microphone, as for any person
            for cmd in (f'key {KEYCODE["r"]} 1', f'key {KEYCODE["r"]} 0'):
                a.hook(cmd)
            changed = 0
            t0 = time.time()
            while changed < 3000 and time.time() - t0 < 8:
                time.sleep(0.5)
                a.hook('frame output')
                _, _, after = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
                changed = sum(1 for i in range(0, min(len(before), len(after)), 3 * 7) if before[i:i + 3] != after[i:i + 3]) * 7
            check(changed >= 3000, f'the person\'s own R reaches the Voice Recorder: the microphone\'s permission prompt shows ({changed} pixels changed)')
            t = a.text('read_window', window_id='desktop')
            check('Allow' not in t and 'wants to' not in t and 'microphone' not in t.lower(), 'the agent reads nothing of that prompt')
            c = a.call('computer', action='left_click', coordinate=[640, 250])
            check(c.get('isError') and 'system-layer' in c['content'][0]['text'], f'and can\'t answer it: a prompt of the system layer ({c["content"][0]["text"][:70]})')
            check(not desktop_fds(a.dir, CAPTURE_DEVS), f'still no camera or sound capture device held ({desktop_fds(a.dir, CAPTURE_DEVS)})')
            check(desktop_helpers(a.dir)[0] == helpers0, f'and no helper was started for the Voice Recorder either ({desktop_helpers(a.dir)[0]})')
        finally:
            a.close()


def close_asks():
    print('20. (QA ws224, F5) close_window on a window that asks about unsaved changes says dialog:true')
    a = Agent('editor')
    try:
        time.sleep(1.0)
        m = re.search(r'\{"id":"([A-Za-z0-9._:#@+-]+)","app":"editor"', a.text('windows_context'))
        ew = m.group(1) if m else 'editor'
        sw = next(x for x in json.loads(a.text('windows_context'))['windows'] if x['id'] == ew)
        a.text('computer', action='left_click', coordinate=[sw['x'] + sw['w'] // 2, sw['y'] + sw['h'] // 2], mode='machine')
        a.text('computer', action='type', text='unsaved words', mode='machine')
        time.sleep(0.5)
        t0 = time.time()
        c = a.text('close_window', window_id=ew)
        dt = time.time() - t0
        check('"closed":false' in c and '"dialog":true' in c, f"the Text Editor's own Save sheet: closed false, dialog true ({c})")
        check(dt < 4, f'answered as soon as the sheet is seen, not at the 8 s limit ({dt:.1f} s)')
        t = a.text('read_window', window_id=ew, filter='interactive')
        check("Don't save" in t and 'Cancel' in t and 'Save' in t, f'and the sheet is in the window\'s own tree ({t[-300:]!r})')
        full = a.text('read_window', window_id=ew)
        check(re.search(r'dialog "Save changes', full) is not None, 'under a dialog line that names it')
        # (QA Round 11, HF-1 sweep) throwing away the unsaved text is the person's own press: Don't save is final
        ds = re.search(r'button "Don\'t save" \[(ref_\d+)\](?: \{([^}\n]*)\})? @(\d+),(\d+) (\d+)x(\d+)', t)
        check(ds is not None and 'final' in (ds.group(2) or ''), f"Don't save is marked final ({ds and ds.group(0)})")
        c = a.text('computer', action='left_click', ref=ds.group(1), mode='machine') if ds else ''
        check(c.startswith('ERROR') and 'final-action' in c, f"the agent's press of Don't save is refused as final ({c[:60]})")
        time.sleep(0.5)
        check(f'"id":"{ew}"' in a.text('windows_context'), 'the window and its text are still there')
        if ds:
            person_at(a, int(ds.group(3)) + int(ds.group(5)) // 2, int(ds.group(4)) + int(ds.group(6)) // 2)
        time.sleep(1.0)
        check(f'"id":"{ew}"' not in a.text('windows_context'), "the person's own Don't save closes the window")
        # a window with nothing to ask closes at once
        a.text('open_app', app='editor')
        time.sleep(0.8)
        m = re.search(r'\{"id":"([A-Za-z0-9._:#@+-]+)","app":"editor"', a.text('windows_context'))
        c = a.text('close_window', window_id=m.group(1) if m else 'editor')
        check('"closed":true' in c, f'a window with nothing unsaved: closed true ({c})')
    finally:
        a.close()


# The apps an agent may open, for the names sweep below. Never Camera, LordOS Studio or the Voice Recorder (a private
# desktop still uses the computer's real camera and microphone), no person-only app (sdk/handsdeny.js PERSON_ONLY_APPS:
# store, passwords, backup, disks, imager, installer, remote-desk) and no hidden helper window.
# (Screenshots is not here either: its bar is drawn in a layer of the desktop, not in a window of its own to read, and an
# agent never takes a capture; tests/hands_app_names_scene.mjs reads that bar.)
SWEEP_APPS = ['about', 'calculator', 'calendar', 'characters', 'cleaner', 'clock', 'contacts', 'databases', 'editor', 'files', 'fonts', 'help', 'logs', 'machines',
              'mail', 'monitor', 'notes', 'pdf', 'photos', 'player', 'reminders', 'scanner', 'settings', 'sysinfo', 'terminal']
INTERACTIVE = 'button|link|textfield|textarea|searchfield|checkbox|switch|radio|tab|menuitem|row|listitem|combobox|option|slider|spinbutton|clickable'
# what is deliberately left without a name: (app, a pattern of its line), each with its reason beside it
SWEEP_LEFT = [
]


def win_of(a, app):
    try:
        return next((w for w in json.loads(a.text('windows_context'))['windows'] if w.get('app') == app), None)
    except (ValueError, KeyError):
        return None


def bare_lines(text, app=''):
    out = []
    for l in text.split('\n'):
        if re.match(r'^\s*(?:%s) \[ref_\d+\]' % INTERACTIVE, l) and not any(x == app and re.search(p, l) for x, p in SWEEP_LEFT):
            out.append(l.strip())
    return out


def editors_names():
    print('22. (QA ws226, F3 F8 F9 F11) hand-made editors are text areas that take set_value; their sheets tell events; names')
    # ---- the Text Editor: a text area, set_value through the editor's own edit path, the sheet's events ----
    a = Agent('editor')
    try:
        time.sleep(1.0)
        ew = (win_of(a, 'editor') or {}).get('id', 'editor')
        t = a.text('read_window', window_id=ew, filter='interactive')
        check(re.search(r'textarea "Document text" \[ref_\d+\] value=""', t) is not None, f'the Text Editor\'s text is a text area with a name and a value ({t[-400:]!r})')
        check(not bare_lines(t), f'and nothing in the window is without a name ({bare_lines(t)})')
        r = ref(t, r'textarea "Document text"')
        s = a.text('set_value', ref=r or 'ref_1', value='first line\nsecond line')
        check(not s.startswith('ERROR'), f'set_value on it is taken ({s[:120]!r})')
        time.sleep(0.4)
        t = a.text('read_window', window_id=ew)
        check(re.search(r'textarea "Document text" \[ref_\d+\] value="first line second line"', t) is not None, 'the value shows what was set')
        check(re.search(r'text "first line"', t) is not None and re.search(r'text "second line"', t) is not None, 'and its rows are still read as texts under it')
        ev_list(a.text('events', wait=0.5))
        c = a.text('close_window', window_id=ew)
        check('"closed":false' in c and '"dialog":true' in c, f'the document is marked changed: closing asks ({c})')
        evs = ev_collect(a, wait=2.0)
        check(ev_has(evs, 'dialog-opened', app='editor', win=ew), f'F9: the hand-drawn sheet tells dialog-opened for its window ({evs})')
        check(all('Save' not in json.dumps(e) and 'line' not in json.dumps(e) for e in evs), 'with no word of what it asks or of the text')
        t = a.text('read_window', window_id=ew, filter='interactive')
        r2 = ref(t, r'textarea "Document text"')
        s = a.text('set_value', ref=r2 or r or 'ref_1', value='over the sheet')
        check(s.startswith('ERROR'), f'set_value while the sheet covers the text is refused ({s[:140]!r})')
        rc = ref(t, r'button "Cancel"')
        check(rc is not None and not a.text('computer', action='left_click', ref=rc, mode='machine').startswith('ERROR'), 'Cancel pressed')
        evs = ev_collect(a, wait=2.0)
        check(ev_has(evs, 'dialog-closed', app='editor', win=ew), f'F9: and dialog-closed when it goes ({evs})')
        t = a.text('read_window', window_id=ew)
        check('value="first line second line"' in t, 'the refused value changed nothing')
        # Undo is the editor's own: the old (empty) text comes back
        sw = win_of(a, 'editor')
        a.text('computer', action='left_click', coordinate=[sw['x'] + sw['w'] // 2, sw['y'] + sw['h'] // 2], mode='machine')
        a.text('computer', action='key', text='ctrl+z', mode='machine')
        time.sleep(0.4)
        t = a.text('read_window', window_id=ew, filter='interactive')
        check(re.search(r'textarea "Document text" \[ref_\d+\] value=""', t) is not None, f'one Undo takes the set text back ({t[-300:]!r})')
        c = a.text('close_window', window_id=ew)
        check('"closed":true' in c, f'and with nothing changed the window closes without asking ({c})')
    finally:
        a.close()
    # ---- Notes: the note's editor and the toolbar's colours; Files: rows, the arrow, the slider, the resizers ----
    a = Agent('notes')
    try:
        time.sleep(0.8)
        t = a.text('read_window', window_id='notes', filter='interactive')
        r = ref(t, r'button "New Note"')
        check(r is not None and not a.text('computer', action='left_click', ref=r, mode='machine').startswith('ERROR'), 'Notes: New Note pressed')
        time.sleep(0.8)
        t = a.text('read_window', window_id='notes', filter='interactive')
        check(re.search(r'textarea "Note text" \[ref_\d+\] value="# New [Nn]ote"', t) is not None, f'F3: the note\'s editor is a text area with its name and value ({t[-500:]!r})')
        for c in ('Yellow', 'Pink', 'Green', 'Blue', 'Purple', 'Gray'):
            check(re.search(r'radio "%s" \[ref_\d+\]' % c, t) is not None, f'F8: the toolbar\'s colour {c} is named')
        check(not bare_lines(t), f'F8: nothing in the note\'s window is without a name ({bare_lines(t)})')
        check(re.search(r'row "New [Nn]ote[^"]*" \[ref_\d+\] \{selected\}', t) is not None, 'the note in the list is a row, selected')
        r = ref(t, r'textarea "Note text"')
        s = a.text('set_value', ref=r or 'ref_1', value='# Shopping\n\nmilk')
        check(not s.startswith('ERROR'), f'F3: set_value on the note is taken ({s[:120]!r})')
        time.sleep(0.9)
        t = a.text('read_window', window_id='notes', filter='interactive')
        check('value="# Shopping milk"' in t and re.search(r'row "Shopping[^"]*" \[ref_\d+\] \{selected\}', t) is not None, f'the note changed, its title in the list too ({t[-400:]!r})')
        rr = ref(t, r'tab "Read"')
        a.text('computer', action='left_click', ref=rr or 'ref_1', mode='machine')
        time.sleep(0.6)
        t = a.text('read_window', window_id='notes', filter='interactive')
        check('textarea' not in t, 'in Read there is no text area')
        s = a.text('set_value', ref=r or 'ref_1', value='changed while reading')
        check(s.startswith('ERROR'), f'and set_value on the editor that is gone is refused ({s[:140]!r})')
        check('milk' in a.text('read_window', window_id='notes') and 'changed while reading' not in a.text('read_window', window_id='notes'), 'the note is as it was')
        a.text('open_app', app='files')
        time.sleep(1.2)
        fw = (win_of(a, 'files') or {}).get('id', 'files')
        t = a.text('read_window', window_id=fw, filter='interactive')
        rl = ref(t, r'button "as List"')
        check(rl is not None, f'Files: the list view\'s button ({[l for l in t.split(chr(10)) if "button" in l][:14]})')
        a.text('computer', action='left_click', ref=rl or 'ref_1', mode='machine')
        time.sleep(0.8)
        t = a.text('read_window', window_id=fw, filter='interactive')
        check(re.search(r'row "Documents[^"]*" \[ref_\d+\]', t) is not None and re.search(r'row "Home" \[ref_\d+\] \{selected\}', t) is not None,
              f'F11: a folder of the list and a place of the sidebar are rows ({[l for l in t.split(chr(10)) if "Documents" in l or "Home" in l][:6]})')
        check(re.search(r'button "Expand" \[ref_\d+\]', t) is not None, 'F11: a folder\'s arrow is a button named Expand')
        check(re.search(r'slider "Icon and text size" \[ref_\d+\]', t) is not None, 'F11: the size slider is named')
        check(re.search(r'clickable "Resize the column Name" \[ref_\d+\]', t) is not None, f'F11: a column\'s resizer is named with its column ({[l for l in t.split(chr(10)) if "Resize" in l][:4]})')
        check(not bare_lines(t), f'F11: nothing in Files\' list view is without a name ({bare_lines(t)})')
        # the arrow still opens the folder in place, by its ref
        rx = ref(t, r'button "Expand"')
        a.text('computer', action='left_click', ref=rx or 'ref_1', mode='machine')
        time.sleep(0.6)
        t = a.text('read_window', window_id=fw, filter='interactive')
        check(re.search(r'button "Collapse" \[ref_\d+\] \{expanded\}', t) is not None, f'pressed by its ref it opens the folder and reads Collapse ({[l for l in t.split(chr(10)) if "Collapse" in l or "Expand" in l][:4]})')
    finally:
        a.close()


def names_sweep():
    print('23. (QA ws226) every app an agent may open: no control of its main window without a name')
    a = Agent('calculator')
    try:
        time.sleep(0.8)
        for app in SWEEP_APPS:
            if not win_of(a, app):
                o = a.text('open_app', app=app)
                if o.startswith('ERROR'):
                    check(False, f'{app}: open_app ({o[:160]!r})')
                    continue
            w = None
            t0 = time.time()
            while w is None and time.time() - t0 < 12:
                time.sleep(0.5)
                w = win_of(a, app)
            if w is None:
                check(False, f'{app}: its window did not come up')
                continue
            time.sleep(1.2)
            t = a.text('read_window', window_id=w['id'], filter='interactive')
            lines = [l for l in t.split('\n') if l.strip()]
            bare = bare_lines(t, app)
            check(len(lines) > 1 and not bare, f'{app}: {len(lines)} lines, none without a name ({bare[:8]})')
            if os.environ.get('HANDS_E2E_SHOW'):
                print(t)
            a.text('close_window', window_id=w['id'])
            time.sleep(0.4)
    finally:
        a.close()


def approval_unanswered():
    print('24. (QA ws226, F13 F14) a card nobody answers, with the wait a real card has past lordos-mcp\'s old 30 s; whole refusal texts')
    # 34 s: longer than the 30 s lordos-mcp used to wait for a call (it gave up, closed its connection, the card ended as
    # "stopped" and the agent was told no LordOS session answered). The real card waits 60 s; the knob takes at most that.
    a = Agent('terminal', qa={'LORD_HANDS_QA_LEVEL': 'approve', 'LORD_HANDS_QA_APPROVE': 'ask', 'LORD_HANDS_QA_APPROVE_MS': '34000'})
    try:
        time.sleep(1.0)
        wc = a.text('windows_context')
        m = re.search(r'"id":"(terminal[^"]*)"[^}]*"x":(-?\d+),"y":(-?\d+),"w":(\d+),"h":(\d+)', wc)
        tx, ty = (int(m.group(2)) + int(m.group(4)) // 2, int(m.group(3)) + int(m.group(5)) // 2) if m else (640, 400)
        a.call('computer', action='left_click', coordinate=[tx, ty])
        t0 = time.time()
        a.send('computer', action='type', text='echo never-approved')
        time.sleep(1.5)
        at = blue_button(a)
        check(at is not None, f'the card is on the display ({at})')
        r = a.read()['result']
        dt = time.time() - t0
        said = r['content'][0]['text']
        check(r.get('isError') and kind(r) == 'approval' and 33 <= dt < 45, f'nobody answered for 34 s: refused, kind approval, at the card\'s own time ({said[:60]!r}, {dt:.1f} s)')
        check('No LordOS session' not in said and "didn't answer in time" in said, f'the agent is told the person did not answer, never that no session answers ({said!r})')
        check(said.rstrip().endswith('.'), 'F14: the sentence is whole')
        check(blue_button(a) is None, 'the card is taken down')
        # a late press where its Allow once was: nothing is typed, nothing recorded as approved
        if at:
            click(a, at[0], at[1])
        time.sleep(1.0)
        recs = a.records(call='type', risk='danger')
        check([(x.get('result'), x.get('approval'), x.get('refusal_kind')) for x in recs] == [('refused', 'timeout', 'approval')], f'the trail: one record, refused, approval "timeout" (not "stopped"), and no run after the late press ({[(x.get("result"), x.get("approval"), x.get("refusal_kind")) for x in recs]})')
        scr = a.text('read_window', window_id='')
        check('never-approved' not in scr, 'and the text never reached the terminal')
        # the connection was neither stopped nor forgotten: the next call is answered at once, with no new Hello
        t1 = time.time()
        w2 = a.call('windows_context')
        check(not w2.get('isError') and time.time() - t1 < 3, f'the next call works at once: Hands is not held, the agent still let in ({w2["content"][0]["text"][:60]!r})')
        check(len(a.records(type='connect')) <= 1, f'with no second connection in the trail ({len(a.records(type="connect"))})')
        # F14: the two sentences that reached the agent cut at 256 bytes come whole
        r = a.call('computer', action='key', text='shift+Insert')
        said = r['content'][0]['text']
        check(kind(r) == 'policy' and said.rstrip().endswith('.') and len(said) > 300, f'F14: the policy refusal is whole ({said[-80:]!r})')
        r = a.call('open_app', app='passwords')
        said = r['content'][0]['text']
        check(r.get('isError') and said.rstrip().endswith('.'), f'F14: a person-only refusal ends with its full stop ({said[-80:]!r})')
    finally:
        a.close()


class Second(Agent):
    """a second lordos-mcp on a QA desktop's private bus (not --headless: an ordinary client of that desktop), saying
    its own name. Its HOME is a temporary folder with no token, so it says Hello like any program."""
    def __init__(self, host, name, level=None):
        self.home = tempfile.mkdtemp(prefix='hands-e2e-')
        self.dir = host.dir
        env = dict(os.environ, HOME=self.home, DBUS_SESSION_BUS_ADDRESS=f'unix:path={host.dir}/bus')
        for k in ('LORD_HANDS_QA_LEVEL', 'LORD_HANDS_QA_APPROVE', 'LORD_HANDS_QA_APPROVE_MS', 'LORDOS_MCP_LEVEL', 'LORDOS_MCP_SERVER', 'LORDOS_MCP_TEST_HOOKS'):
            env.pop(k, None)
        self.p = subprocess.Popen([MCP] + (['--level', level] if level else []), stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, env=env, text=True, bufsize=1)
        self.id = 0
        self.req('initialize', {'protocolVersion': '2025-06-18', 'clientInfo': {'name': name}})


# ---- 19: Alma through the real native path. The person is the test hooks (keys and clicks, as a real keyboard and
# pointer); the model is made up (build/lord-server-test's LORD_TEST_AGENT_MODEL: each job's request is a file, its
# answer what the test writes). Everything between is the product's: Alma's panel, lord.hands.almaAsk / almaStep /
# almaApprove, hands.c. Alma's panel is in the system band, so no agent reads it: the test finds its buttons by colour.
KEYCODE = dict(zip('abcdefghijklmnopqrstuvwxyz', (30, 48, 46, 32, 18, 33, 34, 35, 23, 36, 37, 38, 50, 49, 24, 25, 16, 19, 31, 20, 22, 47, 17, 45, 21, 44)))
KEYCODE[' '] = 57


class AlmaDesk(Agent):
    """a private desktop where Alma is let in (LORD_HANDS_QA_ALMA=1) and its model is the test's"""
    def __init__(self, app, qa=None):
        self.model_dir = tempfile.mkdtemp(prefix='alma-model-')
        self.jobs = 0
        self.orders = 0
        Agent.__init__(self, app, qa=dict(qa or {}, LORD_HANDS_QA_ALMA='1', LORD_TEST_AGENT_MODEL=self.model_dir))

    def close(self):
        Agent.close(self)
        shutil.rmtree(self.model_dir, ignore_errors=True)


def alma_frame(a):
    a.hook('frame output')
    return ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))


def alma_runs(a):
    """the horizontal runs of the panel's violet (#bf5af2) right of the windows: [(y, x0, x1)]"""
    w, h, px = alma_frame(a)
    out = []
    for y in range(56, h - 90):
        x = 840
        while x < w:
            o = (y * w + x) * 3
            if abs(px[o] - 191) < 10 and abs(px[o + 1] - 90) < 10 and abs(px[o + 2] - 242) < 10:
                x0 = x
                while x < w and abs(px[(y * w + x) * 3] - 191) < 10 and abs(px[(y * w + x) * 3 + 1] - 90) < 10 and abs(px[(y * w + x) * 3 + 2] - 242) < 10:
                    x += 1
                out.append((y, x0, x - 1))
            x += 1
    return out


def alma_panel(a):
    """the panel's box from its border: (x0, y0, x1, y1), or None when it isn't drawn"""
    wide = [r for r in alma_runs(a) if r[2] - r[1] >= 380]
    if not wide:
        return None
    return (min(r[1] for r in wide), min(r[0] for r in wide), max(r[2] for r in wide), max(r[0] for r in wide))


def alma_approve_at(a):
    """the centre of the card's Approve (the one filled violet button), or None when no card shows"""
    runs = alma_runs(a)
    if not any(330 <= r[2] - r[1] < 380 for r in runs):     # the card's own border, inside the panel's
        return None
    rows = [r for r in runs if 40 <= r[2] - r[1] <= 200]
    if len(rows) < 15:
        return None
    ys = [r[0] for r in rows]
    return ((min(r[1] for r in rows) + max(r[2] for r in rows)) // 2, (min(ys) + max(ys)) // 2, min(r[1] for r in rows))


def alma_type(a, text):
    for ch in text:
        a.hook(f'key {KEYCODE[ch]} 1')
        a.hook(f'key {KEYCODE[ch]} 0')


def alma_order(a, order, model, card=None, prompt=None, stop_at=0, quiet=2.5, limit=60, field=True):
    """The person types an order in Alma's panel and presses Enter; the made-up model answers each job with
    model(messages, n). When a card shows, card(n) says 'approve', 'skip' or 'wait' (leave it); prompt(): LordOS's own
    approval prompt may be up after an Approve. stop_at: the person presses the panel's Stop after that many answers.
    → (requests: each job's parsed body, cards: how many cards showed)"""
    # field False: the keys are typed without a click on the order's field (it must already have them)
    if a.orders and field:
        box = alma_panel(a)
        if box:
            click(a, box[0] + 110, box[3] - 28)         # the order's field, at the panel's bottom
            time.sleep(0.3)
    a.orders += 1
    alma_type(a, order)
    time.sleep(0.2)
    a.hook('key 28 1')
    a.hook('key 28 0')
    reqs, cards, n, t_end, last = [], 0, 0, time.time() + limit, time.time()
    while time.time() < t_end and time.time() - last < quiet:
        path = os.path.join(a.model_dir, f'request-{a.jobs + 1}.json')
        if os.path.exists(path):
            a.jobs += 1
            n += 1
            with open(path, encoding='utf-8') as f:
                body = json.load(f)
            reqs.append(body)
            tmp = os.path.join(a.model_dir, f'answer-{a.jobs}.new')
            with open(tmp, 'w', encoding='utf-8') as f:
                f.write(model(body['messages'], n))
            os.rename(tmp, os.path.join(a.model_dir, f'answer-{a.jobs}.txt'))
            last = time.time()
            if stop_at == n:
                time.sleep(0.6)
                box = alma_panel(a)
                if box:
                    click(a, box[2] - 44, box[3] - 28)  # the panel's Stop
                last = time.time() - quiet + 1.5
            continue
        at = alma_approve_at(a) if card else None
        if at:
            time.sleep(0.3)
            again = alma_approve_at(a)          # still there a moment later: a card, not a frame in between
            at = again if again and abs(again[0] - at[0]) < 4 and abs(again[1] - at[1]) < 4 else None
        if at:
            cards += 1
            what = card(cards)
            if what == 'approve':
                click(a, at[0], at[1])
                if prompt:
                    time.sleep(1.5)
                    prompt()
            elif what == 'skip':
                click(a, at[2] - 40, at[1])
            else:
                return reqs, cards
            last = time.time()
            time.sleep(0.5)
            continue
        time.sleep(0.15)
    return reqs, cards


def said(msgs):
    """what the model was told last (the data between its fence, or a closed line)"""
    return msgs[-1]['content'] if msgs else ''


def banner_stop_at(a):
    """where the banner's Stop is on the display (as in 3), or None"""
    if not a.hook('frame output').startswith('ok'):
        return None
    w, h, px = ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
    y = 23
    row = [px[(y * w + x) * 3:(y * w + x) * 3 + 3] for x in range(w)]
    purple = [x for x, p in enumerate(row) if p[0] > 150 and p[1] < 130 and p[2] > 190]
    white = [x for x, p in enumerate(row) if purple and purple[0] <= x <= purple[-1] + 40 and p[0] > 240 and p[1] > 240 and p[2] > 240]
    if not white:
        return None
    return ((white[-1] + max(x for x in white if x > white[-1] - 50)) // 2, y)


def alma_client():
    print("19. Alma as a Hands client: lord-server's own client through the natives, a made-up model, the person at the panel")
    J = json.dumps
    a = AlmaDesk('notes')
    c = None
    try:
        time.sleep(1.5)
        check(alma_panel(a) is not None, "Alma's panel is on the display (the QA desktop opens it; no agent can read it)")
        tree = a.text('read_window', window_id='', filter='all')
        check('Alma on this computer' not in a.text('find', window_id='notes', query='Alma') and 'Alma on this computer' not in tree, 'and no agent reads it')
        check(not a.records(agent='alma'), 'before an order nothing is the kind alma')
        # a connection that calls itself Alma is not Alma, here either
        c = Second(a, 'Alma', level='approve')
        c.text('windows_context')
        conn = a.records(type='connect', agent_name='Alma')
        check(len(conn) == 1 and conn[0].get('agent') == 'other', f'a program that calls itself Alma is the kind other, on the QA desktop too ({conn[:1]})')
        c.close()
        c = None

        # a look: the person types, the model reads; nobody is asked
        # (2026-12-04) the loop looks first itself (the windows, then the window in front) and hands both to the model
        # with the order, each as the short view of it: the model's first answer can already be the last
        reqs, cards = alma_order(a, 'what is open', lambda m, n: J({'tool': 'done', 'answer': 'Notes is open.'}), card=lambda n: 'wait')
        check(len(reqs) == 1 and cards == 0, f'a look: the loop looks by itself, one question to the model, no card ({len(reqs)}, {cards})')
        m1 = reqs[0]['messages'] if reqs else []
        check(len(m1) == 6 and m1[0]['role'] == 'system' and m1[0]['content'].startswith('You are Alma, the assistant of this LordOS computer.') and m1[1] == {'role': 'user', 'content': 'what is open'},
              f"the model job: lord-server's fixed system text and the order the person typed ({m1[1:2] if m1 else m1})")
        sysm = m1[0]['content'] if m1 else ''
        check('Write "why" and "answer" in English.' in sysm and '\nnotes = Notes' in sysm and '\ncalculator = Calculator' in sysm, "with the desktop's language and the launcher's apps")
        rf = J(reqs[0]['response_format']) if reqs else ''
        check('{"const": "click"}' not in rf and '{"const": "open_app"}' not in rf and '"tool":"click"' not in sysm and '"tool":"open_app"' not in sysm and '{"const": "done"}' in rf and '"additionalProperties": false' in rf,
              'the order is a question: no acting tool is named or offered for it (the job is told to look only)')
        check('{"const": "read_window"}' not in rf and '{"const": "windows"}' not in rf and '{"const": "find"}' in rf, 'after a fresh view no other look is offered but find')
        d2 = m1[3]['content'] if len(m1) > 3 else ''
        check(re.match(r'<<<DATA [0-9a-f]{16}\n', d2) and 'window "Notes" (id notes) in front' in d2 and re.search(r'\n>>> [0-9a-f]{16}$', d2), f'what a look returned reaches the model fenced as data, as its short view ({d2[:70]!r})')
        d3 = said(m1)
        check('window "Notes" (id notes)\n' in d3 and 'button "New Note"' in d3 and 'LordOS' not in d3 and m1[2] == {'role': 'assistant', 'content': '{"tool":"windows"}'}
              and m1[4] == {'role': 'assistant', 'content': '{"tool":"read_window","window":""}'},
              f"then Notes' own controls by name, without the menu bar ({d3[:70]!r})")
        check(re.search(r'\n>>> [0-9a-f]{16}\nThe order: what is open\nAnswer with the next step', d3), 'and the order again after the newest result')
        conn = a.records(type='connect', agent='alma')
        check(len(conn) == 1 and conn[0].get('what') == 'order' and conn[0].get('level') == 'approve' and conn[0].get('input') == {'kind': 'message', 'len': 12},
              f"the trail: Alma let in for the person's order, at approve, the order's length and not its text ({conn[:1]})")
        recs = a.records(agent='alma', type='call')
        check([r.get('call') for r in recs] == ['windows', 'read'] and all(r.get('result') == 'ok' and r.get('level') == 'approve' and r.get('conn') == conn[0].get('conn') for r in recs),
              f'and its two looks, as agent alma ({[(r.get("call"), r.get("result")) for r in recs]})')
        check('what is open' not in a.action_log(), 'the order is nowhere in the trail (Record what agents type is off)')
        time.sleep(3.5)
        check('Alma' not in ''.join(x for x in [a.text('windows_context')] if 'using' in x) and banner_stop_at(a) is not None, 'the banner stays for the test agent')

        # an act: lord-server looks first and the card shows what it read; only the person's press runs it
        def model_new(m, n):
            if n == 1:
                r = re.search(r'(ref_\d+) button "New Note"', said(m))
                return J({'tool': 'click', 'ref': r.group(1) if r else 'ref_0', 'why': 'make the note the person asked for'})
            return J({'tool': 'done', 'answer': 'I made a note.'})
        a.text('events')
        seen = {}

        def card_new(n):
            # the card is up and nothing was pressed: the trail has the asking, no note exists
            seen['asked'] = a.records(agent='alma', call='pointer', why='make the note the person asked for')
            seen['notes'] = a.text('find', window_id='notes', query='No notes yet')
            return 'approve'
        reqs, cards = alma_order(a, 'make a new note', model_new, card=card_new)
        check(cards == 1 and len(reqs) == 2, f'an act: a card for the click, done ({len(reqs)} questions, {cards} card)')
        sys2 = reqs[0]['messages'][0]['content'] if reqs else ''
        rf2 = J(reqs[0]['response_format']) if reqs else ''
        check('"why":"It is what the order asks for"' in sys2 and '{"const": "click"}' in rf2 and '"app": {"enum": [' in rf2 and '"ref": {"enum": ["ref_' in rf2 and '{"const": "read_window"}' not in rf2,
              "an order that is none: the examples in the desktop's language, the answer held to the tools' schema, open_app to the apps' ids, click to the refs given")
        asked = seen.get('asked', [])
        check(len(asked) == 1 and asked[0].get('result') == 'refused' and asked[0].get('refusal') == 'approval' and asked[0].get('name') == 'New Note' and asked[0].get('role') == 'button' and asked[0].get('win') == 'notes',
              f'before the press: refused as approval, with the real target lord-server read (button "New Note" in notes) ({asked[:1]})')
        check('No notes yet' in seen.get('notes', ''), 'and nothing was pressed')
        evs = ev_collect(a, 3, 1)
        check(ev_has(evs, 'note-created', src='notes', detail='by=hands'), f"after the person's press on Approve, Alma's click made the note ({[e for e in evs if e.get('src') == 'notes']})")
        recs = a.records(agent='alma', call='pointer', why='make the note the person asked for', result='ok')
        check(len(recs) == 1 and recs[0].get('approval') == 'yes' and recs[0].get('risk') == 'write' and recs[0].get('name') == 'New Note', f"the trail: the click, agent alma, approved by the person, its why ({recs[:1]})")
        d = said(reqs[1]['messages']) if len(reqs) > 1 else ''
        check(re.match(r'<<<DATA [0-9a-f]{16}\nDone so far for this order: pressed the button "New Note"\.\nThe window in front now:\nwindow "Notes" \(id notes\)', d) and 'tab "Edit" (selected)' in d,
              f'the model then gets, as data, what was done and the window as it is now ({d[:90]!r})')
        check('If what was done so far is all the order asks for, answer with done.' in d, 'and is asked whether that is all')

        # the person skips: nothing runs, the model is told so
        # (2026-12-04) "open settings" plainly names an app: the loop itself makes open_app the first proposal (a hint),
        # which is asked on the card like any act; the model is asked only after the person's answer
        reqs, cards = alma_order(a, 'open settings', lambda m, n: J({'tool': 'done', 'answer': 'You said no.'}), card=lambda n: 'skip')
        check(cards == 1 and len(reqs) == 1 and said(reqs[0]['messages']).startswith('refused: the person said no\nThe order: open settings\n') and reqs[0]['messages'][-2] == {'role': 'assistant', 'content': '{"tool":"open_app","app":"settings"}'},
              f"the hint is asked on a card; Skip: the model is told the person said no ({len(reqs)}, {cards}, {said(reqs[-1]['messages'])[:60] if reqs else ''!r})")
        hinted = a.records(agent='alma', call='open-app')
        check(hinted and hinted[0].get('why') == 'You asked to open Settings', f"the hint's reason in the trail is LordOS's own sentence ({[r.get('why') for r in hinted[:1]]})")
        # and a model that proposes an app by itself is skipped the same way
        reqs2, cards2 = alma_order(a, 'i want the settings', lambda m, n: J({'tool': 'open_app', 'app': 'settings', 'why': 'open settings without being asked'}) if n == 1 else J({'tool': 'done', 'answer': 'You said no.'}),
                                   card=lambda n: 'skip')
        check(cards2 == 1 and len(reqs2) == 2 and said(reqs2[1]['messages']).startswith('refused: the person said no\n'), f"a model's own proposal skipped: told the same ({len(reqs2)}, {cards2})")
        check('"id":"settings"' not in a.text('windows_context'), 'and Settings did not open')
        recs = a.records(agent='alma', call='open-app')
        check([(r.get('result'), r.get('approval')) for r in recs] == [('refused', None), ('refused', 'no')] * 2, f"the trail: asked, and the person's no, twice; never a run ({[(r.get('result'), r.get('approval')) for r in recs]})")

        # answers that are no step: nothing asked of lord-server, nobody asked
        before = len(a.records(agent='alma', type='call'))
        reqs, cards = alma_order(a, 'do something', lambda m, n: 'Sure! computer.left_click(120, 40)' if n == 1 else J({'tool': 'computer', 'action': 'key', 'text': 'ctrl+alt+t'}), card=lambda n: 'approve')
        made = [r.get('call') for r in a.records(agent='alma', type='call')][before:]
        check(len(reqs) == 2 and cards == 0 and made == ['windows', 'read'], f"a model that answers no step, or a tool outside the closed set: no card, no call but the loop's own two looks ({len(reqs)}, {cards}, {made})")
        # (2026-12-04) the guards: a control the order never spoke of is not asked; the second such proposal ends the order
        wander = {}

        def model_wander(m, n):
            r = re.search(r'(ref_\d+) button "New Note"', said(m))
            wander['ref'] = r.group(1) if r else wander.get('ref', 'ref_0')
            return J({'tool': 'click', 'ref': wander['ref'], 'why': 'Clicking on the next control'})
        before = len(a.records(agent='alma', call='pointer'))
        reqs, cards = alma_order(a, 'order a pizza', model_wander, card=lambda n: 'approve')
        check(len(reqs) == 2 and cards == 0 and len(a.records(agent='alma', call='pointer')) == before and said(reqs[1]['messages']).startswith('invalid: unrelated\n'),
              f'a model that presses what the order never spoke of: told once, then the order ends; no card, nothing pressed ({len(reqs)}, {cards})')

        # (2026-12-04) an order that lacks a detail only the person knows: the model ends it with a question (the second
        # shape of done), nothing is pressed, nobody is asked, the trail records the order's end as asked; the panel's
        # field takes the keys for the answer, and what the person types then is served as that order with the answer
        before = len(a.records(agent='alma', type='call'))
        reqs, cards = alma_order(a, 'set an alarm', lambda m, n: J({'tool': 'done', 'ask': 'At what time?'}), card=lambda n: 'approve')
        made = [r.get('call') for r in a.records(agent='alma', type='call')][before:]
        rf = J(reqs[0]['response_format']) if reqs else ''
        sysq = reqs[0]['messages'][0]['content'] if reqs else ''
        check(len(reqs) == 1 and cards == 0 and made == ['windows', 'read'], f"a question for a missing detail ends the order: one answer, no card, no call but the loop's two looks ({len(reqs)}, {cards}, {made})")
        check('"ask": {"type": "string", "minLength": 1, "maxLength": 200}' in rf and '{"tool":"done","ask":"At what time?"}' in sysq and '\n9. When the order says what to do but lacks a detail only the person knows' in sysq,
              "the request offers that shape of done, with lord-server's rule and example for it")
        orders = a.records(type='connect', agent='alma', what='order')
        ends = a.records(type='connect', agent='alma', what='asked')
        check(len(ends) == 1 and orders and ends[0].get('conn') == orders[-1].get('conn') and re.fullmatch(r'order=\d+', ends[0].get('detail', '')) and 'input' not in ends[0],
              f"the trail: the order's end as asked, a closed word and the order's number, nothing of the question ({ends[:1]})")
        check('At what time' not in a.action_log(), 'the question is nowhere in the trail')
        # the answer, typed with no click on the field: the panel gave it the keys when the order ended with a question
        reqs, cards = alma_order(a, 'at seven', lambda m, n: J({'tool': 'done', 'answer': 'Done.'}), card=lambda n: 'approve', field=False)
        m2 = reqs[0]['messages'] if reqs else []
        check(len(reqs) == 1 and len(m2) > 3 and m2[1]['content'] == 'set an alarm at seven',
              f"the person's answer is served as the order that lacked the detail with the answer after it; the field had the keys ({m2[1]['content'][:40] if len(m2) > 1 else m2!r})")
        check(len(m2) > 3 and re.search(r'\nA moment ago the person ordered "set an alarm" and you asked: "At what time\?"\. The order now holds the answer: carry it out, and do not ask again\.\n>>> [0-9a-f]{16}$', m2[3]['content']),
              f"and Alma's own question goes beside the list of windows, fenced as data ({m2[3]['content'][-120:] if len(m2) > 3 else ''!r})")
        orders = a.records(type='connect', agent='alma', what='order')
        check(orders and orders[-1].get('input') == {'kind': 'message', 'len': len('set an alarm at seven')}, f"the trail: a new order of the person's, of that length ({orders[-1:]})")
        check(len(a.records(type='connect', agent='alma', what='asked')) == 1, 'and an order that ended with an answer leaves no such record')
        # a question after a click that ran is no question before acting: the order ends as done, and the trail has no asked
        def model_late(m, n):
            if n == 1:
                r = re.search(r'(ref_\d+) button "New Note"', said(m))
                return J({'tool': 'click', 'ref': r.group(1) if r else 'ref_0', 'why': 'the New Note button the order names'})
            return J({'tool': 'done', 'ask': 'What should it say?'})
        reqs, cards = alma_order(a, 'press new note', model_late, card=lambda n: 'approve')
        rf2 = J(reqs[1]['response_format']) if len(reqs) > 1 else ''
        check(len(reqs) == 2 and cards == 1 and '"ask"' not in rf2, f'after a click that ran the request no longer offers the question ({len(reqs)}, {cards})')
        check(len(a.records(type='connect', agent='alma', what='asked')) == 1, 'and lord-server records no asked end for an order in which something was pressed')

        # the step bound
        before = len(a.records(agent='alma', type='call'))
        reqs, cards = alma_order(a, 'look around', lambda m, n: J({'tool': 'find', 'window': 'notes', 'query': f'thing {n}'}), card=lambda n: 'wait', quiet=3.5)
        made = [r.get('call') for r in a.records(agent='alma', type='call')][before:]
        check(len(reqs) == 10 and len(made) == 12 and made[:2] == ['windows', 'read'] and set(made[2:]) == {'find'}, f"a model that never ends stops at twelve steps, the loop's own two looks among them ({len(reqs)} questions, {made})")
        before = len(a.records(agent='alma', call='windows'))
        reqs, cards = alma_order(a, 'look more', lambda m, n: J({'tool': 'windows'}), card=lambda n: 'wait', quiet=3.5)
        after = len(a.records(agent='alma', call='windows'))
        check(len(reqs) == 3 and after - before == 3, f'a model that asks for the same look again and again is ended at the third ({len(reqs)} questions, {after - before} looks)')

        # the panel's Stop: Hands' own Stop
        reqs, cards = alma_order(a, 'look again', lambda m, n: J({'tool': 'windows'}), stop_at=2, quiet=3.0)
        check(2 <= len(reqs) <= 3, f"the panel's Stop ends the loop ({len(reqs)} questions)")
        check('stopped the agent' in a.text('windows_context'), 'and it is Hands\' own Stop: every agent is stopped')
        check(any(r.get('what') == 'stopped' for r in a.records(type='person')), 'the trail has the person\'s Stop')
        # (2026-12-04) the panel takes no order while Hands is paused; the private QA desktop holds nothing after a
        # Stop, so there the next order is taken at once (the paused panel: build/hands-test, tests/hands_banner_scene.mjs)
        reqs, cards = alma_order(a, 'once more', lambda m, n: J({'tool': 'done', 'answer': 'ok'}))
        check(len(reqs) == 1, f'after the Stop the QA desktop takes a new order: nothing is held there ({len(reqs)} questions)')
    finally:
        if c:
            c.close()
        a.close()

    # the banner's Stop ends Alma like any agent
    a = AlmaDesk('notes')
    try:
        time.sleep(1.5)
        state = {}

        def model_stop(m, n):
            if n == 2:
                at = banner_stop_at(a)
                state['at'] = at
                if at:
                    click(a, at[0], at[1])
                    time.sleep(0.5)
            return J({'tool': 'windows'})
        reqs, cards = alma_order(a, 'look around', model_stop, quiet=3.0)
        check(state.get('at') is not None and len(reqs) == 2, f"the banner's Stop (the person's click) ends Alma's order: no question after it ({len(reqs)})")
        check(len(a.records(agent='alma', call='windows')) == 2, "and the step the model answered after it never ran (the loop's own look and the model's first)")
    finally:
        a.close()

    # Hands' own gate on top: text for a terminal is `danger`; at approve LordOS's own prompt asks, after the card
    a = AlmaDesk('terminal', qa={'LORD_HANDS_QA_LEVEL': 'approve', 'LORD_HANDS_QA_APPROVE': 'ask', 'LORD_HANDS_QA_APPROVE_MS': '6000'})
    try:
        time.sleep(1.5)
        wc = a.text('windows_context')
        m = re.search(r'"id":"(terminal[^"]*)"[^}]*"x":(-?\d+),"y":(-?\d+),"w":(\d+),"h":(\d+)', wc)
        tx, ty = (int(m.group(2)) + int(m.group(4)) // 3, int(m.group(3)) + int(m.group(5)) // 2) if m else (400, 400)
        seen = {}

        def model_type(m, n):
            if n == 1:
                click(a, tx, ty)        # the person's own click: the terminal has the keys while Alma thinks
                time.sleep(0.4)
                return J({'tool': 'type', 'text': 'echo alma-approved', 'why': 'run the command the person asked for'})
            return J({'tool': 'done', 'answer': 'Typed.'})

        def allow_once():
            at = blue_button(a)
            seen['prompt'] = at
            if at:
                click(a, at[0], at[1])
        reqs, cards = alma_order(a, 'type my echo line', model_type, card=lambda n: 'approve', prompt=allow_once, quiet=4.0)
        check(cards == 1, f'text for a terminal: the card first ({cards})')
        check(seen.get('prompt') is not None, "then LordOS's own prompt asks too (level approve, a terminal)")
        recs = a.records(agent='alma', level='approve', call='type', risk='danger', result='ok', approval='yes')
        check(len(recs) == 1 and recs[0].get('why') == 'run the command the person asked for', f"the person's Approve and then Allow once let it through: agent alma, danger, approved ({recs[:1]}; all: {[(r.get('result'), r.get('refusal'), r.get('risk')) for r in a.records(agent='alma', call='type')]})")

        # nobody answers LordOS's prompt: refused; the model learns only the closed word
        def model_type2(m, n):
            if n == 1:
                click(a, tx, ty)
                time.sleep(0.4)
                return J({'tool': 'type', 'text': 'echo nobody-answered', 'why': 'try without an answer'})
            return J({'tool': 'done', 'answer': 'It was refused.'})
        t0 = time.time()
        reqs, cards = alma_order(a, 'echo it again', model_type2, card=lambda n: 'approve', quiet=9.0)
        check(cards == 1 and len(reqs) == 2 and said(reqs[1]['messages']).startswith('refused: approval\nThe order: echo it again\n') and time.time() - t0 >= 5,
              f"LordOS's prompt unanswered: refused after its wait, and the model is told the closed word, never a sentence ({cards}, {len(reqs)}, {said(reqs[-1]['messages']) if reqs else ''!r})")
        check(len(a.records(agent='alma', call='type', result='refused', refusal_kind='approval', why='try without an answer', approval='timeout')) == 1, 'the trail has that refusal with its why')
        log = a.action_log()
        check('alma-approved' not in log and 'nobody-answered' not in log and 'type my echo line' not in log and 'echo it again' not in log, 'and never what was typed nor the order (Record what agents type is off)')
    finally:
        a.close()

    # readonly: Alma is offered and allowed no act
    a = AlmaDesk('notes', qa={'LORD_HANDS_QA_LEVEL': 'readonly'})
    try:
        time.sleep(1.5)
        reqs, cards = alma_order(a, 'make a note', lambda m, n: J({'tool': 'open_app', 'app': 'settings', 'why': 'w'}), card=lambda n: 'approve')
        time.sleep(1.2)
        made = [(r.get('call'), r.get('result'), r.get('refusal')) for r in a.records(agent='alma', type='call')]
        # (on this desktop no window is open: at readonly lordos-mcp's own open_app at the start is refused too, so the loop
        # has no window in front to read)
        check(len(reqs) == 2 and cards == 0 and [m[0] for m in made] == ['windows'], f"readonly: an act is not a step at all: no card, no call but the loop's own look ({len(reqs)}, {cards}, {made})")
        sysm = reqs[0]['messages'][0]['content'] if reqs else ''
        check('open_app' not in sysm and '"tool":"click"' not in sysm and '{"const": "click"}' not in J(reqs[0]['response_format']) and '{"const": "open_app"}' not in J(reqs[0]['response_format'])
              and '{"const": "find"}' in J(reqs[0]['response_format']) and '{"const": "done"}' in J(reqs[0]['response_format']),
              "and the acting tools are neither in the model's instructions nor in its schema")
        reqs, cards = alma_order(a, 'what is open', lambda m, n: J({'tool': 'windows'}) if n == 1 else J({'tool': 'done', 'answer': 'ok'}))
        recs = a.records(agent='alma', type='call')
        check(len(reqs) == 2 and [r.get('call') for r in recs] == ['windows'] * 3 and all(r.get('level') == 'readonly' and r.get('result') == 'ok' for r in recs),
              f"readonly: it still looks (the loop's look of each order, and the model's own) ({[(r.get('call'), r.get('result')) for r in recs]})")
    finally:
        a.close()


def main():
    if not (os.access(MCP, os.X_OK) and os.access(LS, os.X_OK) and os.path.exists(os.path.join(ROOT, 'themes/default/theme.bundle.js'))
            and os.access('/usr/bin/dbus-daemon', os.X_OK) and shutil.which('node')):
        print('skipped: needs build/lordos-mcp, build/lord-server-test, themes/default/theme.bundle.js, dbus-daemon and node')
        return 77
    os.environ.pop('DBUS_SESSION_BUS_ADDRESS', None)
    # HANDS_E2E_ONLY=mark_menu,cursor_eye runs only those (a quicker loop while working on one)
    only = [x for x in os.environ.get('HANDS_E2E_ONLY', '').split(',') if x]
    for f in (notes_import, permission_prompt, banner_stop, trust_dialog, capture_paths, zoom_edges, agent_cursor,
              theme_switch_cursor, window_popup, handoff, lend_window, lend_app, mark_menu, cursor_eye, isolated_deny, panel_pick_isolated, popup_keys, menu_keys, theme_menus, power_rows, force_quit, search_enter, search_click, search_round7, isolated_tree, isolated_final, contacts_final, mail_send, calendar_guests, levels, events, app_events, close_asks, alma_client, capture_apps,
              editors_names, names_sweep, approval_unanswered):
        if not only or f.__name__ in only:
            f()
    # (QA ws224, F7) the Terminals these desktops opened ended with them: no shell and holder left for systemd to kill
    t0 = time.time()
    while holders_left() and time.time() - t0 < 5:
        time.sleep(0.2)
    check(not holders_left(), f'no terminal holder of a private desktop is left running ({len(holders_left())} of {len(QA_DIRS)} desktops)')
    print(f'hands-e2e: {passes} passed, {fails} failed')
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
