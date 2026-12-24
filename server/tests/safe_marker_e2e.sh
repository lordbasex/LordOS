#!/bin/sh
# safe_marker_e2e.sh — nothing of a file inside a safe is written outside it (docs/ENCRYPTED-DISKS.md section 7). In a THROWAWAY
# virtual machine with LordOS installed and a session of USER on its screen, built by tools/vm/e2e/build-e2e.mjs --themes default,classic:
# files with a unique name and a unique text are made in an open safe and used by each app of LordOS that opens files, the
# style is changed with text that isn't saved, the safe is closed, and the whole home, /var/log/lordos, /run/user and /tmp
# are searched for both marks.
#
#   sudo sh tests/safe_marker_e2e.sh --yes-this-is-a-throwaway-vm USER LC.PY SAFE.safe FOLDER
#     LC.PY: tools/vm/e2e/lc.py    SAFE.safe: an open safe of USER's    FOLDER: where it is mounted
#   With "-" for SAFE.safe FOLDER is any disk, in a session that has opened no safe: the control. The marks have to be found.
set -u
[ "$(id -u)" = 0 ] && [ "${1:-}" = --yes-this-is-a-throwaway-vm ] && [ $# = 5 ] || { sed -n 2,14p "$0"; exit 2; }
U=$2 LC=$3 SAFE=$4 M=$5
NAME=zqxmarkername TEXT=wvtmarkertext
H=$(getent passwd "$U" | cut -d: -f6)
ok=0 bad=0
pass() { ok=$((ok + 1)); echo "ok    $1"; }
fail() { bad=$((bad + 1)); echo "FAIL  $1"; [ -z "${2:-}" ] || echo "$2" | sed 's/^/      /' | head -30; }
js() { python3 -I "$LC" "$U" "$1" 90; }
step() { o=$(js "$2"); case $o in '{"ok": true'*) pass "$1" ;; *) fail "$1" "$o" ;; esac; }
[ "$(stat -c %m "$M")" = "$M" ] || { echo "$M is not a mount"; exit 2; }

echo "== files with the marks"
su "$U" -c "mkdir -p '$M/${NAME}dir' && echo '$TEXT one' > '$M/$NAME.txt' && echo '# $TEXT' > '$M/$NAME.md'"
python3 -I - "$M" "$NAME" "$TEXT" <<'P'
import struct, sys, zlib
m, n, t = sys.argv[1:]
def chunk(k, d): return struct.pack('>I', len(d)) + k + d + struct.pack('>I', zlib.crc32(k + d))
raw = b''.join(b'\0' + bytes((x * 2 & 255, y * 2 & 255, 90) * 1) * 1 if False else b'\0' + b''.join(bytes((x & 255, y & 255, 90)) for x in range(320)) for y in range(240))
open(f'{m}/{n}.png', 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', 320, 240, 8, 2, 0, 0, 0)) + chunk(b'tEXt', b'Comment\0' + t.encode()) + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))
pcm = b''.join(struct.pack('<h', int(6000 * ((i // 50) % 2 * 2 - 1))) for i in range(44100))
info = b'INAM' + struct.pack('<I', len(t) + 1 + (len(t) + 1) % 2) + t.encode() + b'\0' + b'\0' * ((len(t) + 1) % 2)
lst = b'LIST' + struct.pack('<I', 4 + len(info)) + b'INFO' + info
body = b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 1, 1, 44100, 88200, 2, 16) + lst + b'data' + struct.pack('<I', len(pcm)) + pcm
open(f'{m}/{n}.wav', 'wb').write(b'RIFF' + struct.pack('<I', len(body)) + body)
s = f'BT /F1 24 Tf 72 700 Td ({t}) Tj ET'.encode()
objs = [b'<</Type/Catalog/Pages 2 0 R>>', b'<</Type/Pages/Kids[3 0 R]/Count 1>>', b'<</Type/Page/Parent 2 0 R/MediaBox[0 0 612 792]/Contents 4 0 R/Resources<</Font<</F1 5 0 R>>>>>>',
        b'<</Length %d>>stream\n' % len(s) + s + b'\nendstream', b'<</Type/Font/Subtype/Type1/BaseFont/Helvetica>>']
out, at = b'%PDF-1.4\n', []
for i, o in enumerate(objs): at.append(len(out)); out += b'%d 0 obj' % (i + 1) + o + b'endobj\n'
x = len(out)
out += b'xref\n0 6\n0000000000 65535 f \n' + b''.join(b'%010d 00000 n \n' % a for a in at) + b'trailer<</Size 6/Root 1 0 R>>\nstartxref\n%d\n%%%%EOF' % x
open(f'{m}/{n}.pdf', 'wb').write(out)
import zipfile
with zipfile.ZipFile(f'{m}/{n}.zip', 'w') as z: z.writestr(f'{n}-inside.txt', t + ' inside an archive'); z.writestr(f'{n}-sub/deep.txt', t + ' deeper')
P
chown -R "$U": "$M/$NAME".* "$M/${NAME}dir"
# a tagged file outside that goes into the safe by a move job, as a drag or a paste does it
su "$U" -c "echo outside > '$H/$NAME-moved.txt'"
# and another way in: a link in the home
[ -e "$H/docslink" ] || su "$U" -c "ln -s '$M' '$H/docslink'"

echo "== used by the apps"
P="const M = '$M', N = '$NAME', T = '$TEXT', H = '$H';"
step "Files: the folder, one inside, its view" "$P const w = wm.open('files', { new: true, args: { path: M } }); await sleep(2500); wm.open('files', { new: true, args: { path: M + '/' + N + 'dir' } }); await sleep(2500); files.setPrefs({ folderViews: { ...files.filesPrefs().folderViews, [M + '/' + N + 'dir']: { view: 'list', sort: { by: 'name' } } } }); files.noteFolder(M + '/' + N + 'dir'); return 1;"
step "Files: a tag, a comment, a favourite" "$P files.toggleTag([M + '/' + N + '.txt'], 'red'); files.setComment(M + '/' + N + '.txt', T); files.addFavoriteFolder({ path: M + '/' + N + 'dir', name: N + 'dir', address: '' }); return 1;"
step "Files: a tagged file moved into it" "$P files.toggleTag([H + '/' + N + '-moved.txt'], 'blue'); sdk.transferFiles([H + '/' + N + '-moved.txt'], M, true); await sleep(2500); return 1;"
step "Files: a file put in the Trash" "$P lord.fs.write(M + '/' + N + '-gone.txt', T); lord.fs.trash(M + '/' + N + '-gone.txt'); return 1;"
step "a thumbnail asked for" "$P lord.media.thumb(M + '/' + N + '.png', 256); await sleep(2500); return 1;"
for a in "editor txt" "editor md" "photos png" "pdf pdf" "player wav"; do
    set -- $a
    step "$1: $NAME.$2" "$P wm.open('$1', { new: true, args: { path: M + '/' + N + '.$2' } }); await sleep(3500); return 1;"
done
step "Files: what is inside an archive, looked at and opened, also by the link" "$P const see = (p, i) => files.extractEntry({ arc: { file: p, inner: i } }); const a = await see(M + '/' + N + '.zip', N + '-inside.txt'), b = await see(H + '/docslink/' + N + '.zip', N + '-sub/deep.txt'); if (!String(lord.fs.read(a)).includes(T) || !String(lord.fs.read(b)).includes(T)) throw new Error('not read'); wm.open('files', { new: true, args: { path: M } }); wm.open('editor', { new: true, args: { path: a } }); await sleep(3000); return [a, b];"
# an archive that came from a machine (docs/VIRTUALIZATION.md 6.21): what is taken out of it has its mark, or nothing of it is opened. Names of its own:
# what is outside the safe is outside on purpose
python3 - "$M" "$H" <<'P'
import io, os, sys, zipfile
b = io.BytesIO()
with zipfile.ZipFile(b, 'w') as z: z.writestr('sub/setup.run', '#!/bin/sh\n')
for d in sys.argv[1:]:
    f = f'{d}/fromwin.zip'
    with zipfile.ZipFile(f, 'w') as z: z.writestr('run.sh', '#!/bin/sh\n'); z.writestr('in.zip', b.getvalue())
    os.setxattr(f, 'user.lordos.quarantine', b'1'); os.setxattr(f, 'user.lordos.from', b'Win')
P
FAT="/media/$U/FATMARK"; mkdir -p "$FAT"; truncate -s 20M /root/fatmark.img; mkfs.vfat /root/fatmark.img >/dev/null; mount -o "loop,uid=$(id -u "$U")" /root/fatmark.img "$FAT"
chown "$U": "$M/fromwin.zip" "$H/fromwin.zip"
OUT="const q = (p) => { const s = lord.fs.stat(p); return s.quarantine === true && s.fromMachine === 'Win'; }; const see = (f, i) => files.extractEntry({ arc: { file: f, inner: i } });"
for d in "$M" "$H"; do
    step "from a machine, in $d: what is opened, and from an archive inside it" "$P $OUT const a = await see('$d/fromwin.zip', 'run.sh'), z = await see('$d/fromwin.zip', 'in.zip'), b = await see(z, 'sub/setup.run'); if (!q(a) || !q(z) || !q(b)) throw new Error(JSON.stringify([a, q(a), z, q(z), b, q(b)])); return [a, z, b];"
    step "from a machine, in $d: Extract Here" "$P $OUT const r = await files.extractHere({ path: '$d/fromwin.zip', name: 'fromwin.zip' }, () => {}, (k) => k); if (!q(r.dir + '/run.sh') || !q(r.dir + '/in.zip')) throw new Error(JSON.stringify(r)); return r;"
done
step "from a machine, to a disk that keeps no marks: refused, and nothing left there" "$P let e = null; try { await sdk.archive.extract('$H/fromwin.zip', '$FAT/x'); } catch (x) { e = x; } let there = true; try { lord.fs.stat('$FAT/x'); } catch (x) { there = false; } if (!e || e.code !== 'doc.markFailed' || there) throw new Error(JSON.stringify([e && e.code, e && e.message, there])); return e.message;"
umount "$FAT"; rmdir "$FAT"; rm -f /root/fatmark.img
step "by the link: Files, a tag, a favourite, the Text Editor" "$P const L = H + '/docslink'; wm.open('files', { new: true, args: { path: L + '/' + N + 'dir' } }); files.toggleTag([L + '/' + N + '.md'], 'green'); files.addFavoriteFolder({ path: L + '/' + N + 'dir', name: N, address: '' }); files.noteFolder(L + '/' + N + 'dir'); wm.open('editor', { new: true, args: { path: L + '/' + N + '.txt' } }); sdk.settings.set({ e2eList: [{ name: N, path: L + '/' + N + '.txt' }] }); await sleep(4000); return 1;"
step "copied: its text and its path" "$P sdk.clipboard.set(T + ' copied'); await sleep(300); sdk.clipboard.setFiles([M + '/' + N + '.txt']); await sleep(1500); const pic = await sdk.media.screenshot('screenshots'), cp = await sdk.media.copyImage(pic); globalThis.markPic = pic; if (!cp.ok) throw new Error('no picture ' + JSON.stringify([pic, cp])); await sleep(2500); return sdk.clipboardHistory.get().length;"
imgs() { find "$H/.local/share/lordos/clipboard" -name 'img-*' 2>/dev/null | wc -l; }
saved=$(js "return sdk.clipboardHistory.get().filter((x) => x.image).length" | sed -n 's/.*"value": \([0-9]*\).*/\1/p')
[ "$SAFE" = - ] || { [ "$(imgs)" = 0 ] && [ "${saved:-0}" -gt 0 ] && pass "the picture is in the history and isn't saved" || fail "the picture: $(imgs) saved, ${saved:-0} in the history"; }
step "Spotlight: a search, and one picked" "$P try { lord.fs.search(M, N, { limit: 5, depth: 3 }); } catch (e) {} return 1;"
step "an error in the log" "$P console.error('could not read ' + M + '/' + N + '.txt: ' + T); return 1;"
step "the saved windows" "$P await sleep(4000); return wm.windows().length;"

echo "== a change of style with text that isn't saved"
step "carried" "$P lord.themes.keepCarry(JSON.stringify({ format: 1, windows: { editor: { v: 1, tabs: [{ path: M + '/' + N + '.txt', text: T + ' unsaved', dirty: true }] } } })); return lord.themes.carried().length;"
was=$(js "return sdk.themes.current()" | sed -n 's/.*"value": "\([^"]*\)".*/\1/p')
js "sdk.themes.use('classic', { discard: true }); return 1" >/dev/null; sleep 12
grep -rlaE "$NAME|$TEXT" "$H" 2>/dev/null | grep -v -e "^$H/\.e2e/" > /tmp/marks.mid; [ "$SAFE" = - ] || { [ -s /tmp/marks.mid ] && fail "right after the change of style" "$(cat /tmp/marks.mid)" || pass "nothing on the disk right after it"; }
js "sdk.themes.use('${was:-default}', { discard: true }); return 1" >/dev/null 2>&1; sleep 12

echo "== closed"
if [ "$SAFE" = - ]; then js "for (const w of wm.windows()) wm.close(w.id); return 1" >/dev/null; sleep 5; umount "$M"; o='"value": "closed"'
else o=$(js "for (const w of wm.windows()) wm.close(w.id); await sleep(1500); const r = await safes.close('$SAFE').then(() => 'closed', (e) => e.code + ' ' + JSON.stringify(e.by)); await sleep(3000); return r;"); fi
case $o in *'"value": "closed"'*) pass "the safe closed" ;; *) fail "the safe closed" "$o" ;; esac
# what a window still showed is copied after it closed, the same text and another; the link leads nowhere now; and a save
step "copied after it closed, and a path by the link" "$P sdk.clipboard.set(T + ' copied'); await sleep(300); sdk.clipboard.set(T + ' later'); globalThis.markPic && await sdk.media.copyImage(globalThis.markPic); files.noteFolder(H + '/docslink/' + N + 'dir'); files.noteFolder(M + '/' + N + 'dir'); sdk.settings.set({ e2eTouch: Date.now(), e2eGone: H + '/docslink/' + N }); await sleep(3000); return 1;"
su "$U" -c "unlink '$H/docslink'"
step "and once the link is deleted" "$P sdk.settings.set({ e2eDeleted: [H + '/docslink/' + N + '.txt'] }); await sleep(2000); return 1;"

echo "== looked for"
sync
if [ "$SAFE" = - ]; then
    o=$(grep -rlaE "$NAME|$TEXT" "$H" /var/log/lordos 2>/dev/null | grep -v "/\.e2e/" | sort)
    for f in settings.json tags.json comments.json clipboard/history.json shell.log cache/lordos/archives; do case $o in *"$f"*) pass "the control finds them in $f" ;; *) fail "the control finds nothing in $f" "$o" ;; esac; done
    echo "safe-marker-e2e (control): $ok ok, $bad failed"; [ $bad = 0 ]; exit
fi
for where in "$H" /var/log/lordos /tmp "/run/user/$(id -u "$U")" /var/tmp; do
    # (the bench's own command files, in ~/.e2e, and this script's say the marks: not looked at)
    o=$({ grep -rlaE "$NAME|$TEXT" "$where" 2>/dev/null; find "$where" -name "*$NAME*" 2>/dev/null; } | grep -v -e "/\.e2e/" -e "^/tmp/mark" -e safe_marker | sort -u)
    if [ -z "$o" ]; then pass "$where: nothing"; else fail "$where" "$o"; fi
done
o=$(grep -aE "$NAME|$TEXT" "$H/.config/lordos/settings.json" | head -5); [ -z "$o" ] || echo "$o" | cut -c1-300
echo "safe-marker-e2e: $ok ok, $bad failed"
[ $bad = 0 ]
