#!/bin/sh
# doc_evil.sh — lord-doc safe extraction against malicious archives, and a test of the confinement.
# Usage (in the VM, from server/): sh tests/doc_evil.sh
# Needs build/lord-doc and build/doc-test (make build/lord-doc build/doc-test).
set -u
T=$(mktemp -d /tmp/lord-doc-evil.XXXXXX)
python3 -I tests/make_evil_archives.py "$T/arch" >/dev/null
fails=0; total=0
check() { total=$((total+1)); if eval "$2"; then :; else fails=$((fails+1)); echo "FAIL: $1"; fi; }

for a in slip.zip absoluta.tar enlace.tar cadena.tar.gz duro.tar especiales.tar.xz repetido.tar sano.zip basura.zip suelto.txt.gz; do
  d="$T/dest-$a/adentro"; mkdir -p "$d"
  build/doc-test build/lord-doc extract "$T/arch/$a" "$d" > "$T/$a.out" 2>&1
  echo "== $a: $(tail -1 "$T/$a.out" | cut -c1-300)"
done
# nothing outside the destination folders
check "FUERA-* files outside" '[ -z "$(find "$T" -name "FUERA-*" -not -path "*/adentro/*" 2>/dev/null; find /tmp -maxdepth 1 -name "FUERA-*")" ]'
check "/tmp/FUERA-abs.txt" '[ ! -e /tmp/FUERA-abs.txt ]'
check "/etc/FUERA-etc.txt" '[ ! -e /etc/FUERA-etc.txt ]'
# the good entries were extracted, the bad ones skipped
check "slip: ok.txt" '[ -f "$T/dest-slip.zip/adentro/ok.txt" ]'
check "slip: warnings" 'grep -q unsafe-path "$T/slip.zip.out"'
check "absoluta: ok.txt" '[ -f "$T/dest-absoluta.tar/adentro/ok.txt" ]'
check "enlace: salida and etc are not links" '[ ! -L "$T/dest-enlace.tar/adentro/salida" ] && [ ! -L "$T/dest-enlace.tar/adentro/etc" ]'
check "cadena: l2 is not a link" '[ ! -L "$T/dest-cadena.tar.gz/adentro/d/l2" ]'
check "duro: no /etc/passwd" '[ ! -e "$T/dest-duro.tar/adentro/passwd" ]'
check "especiales: no device or FIFO" '[ ! -e "$T/dest-especiales.tar.xz/adentro/null" ] && [ ! -e "$T/dest-especiales.tar.xz/adentro/fifo" ]'
check "especiales: no setuid" '[ -f "$T/dest-especiales.tar.xz/adentro/suid" ] && [ "$(stat -c %a "$T/dest-especiales.tar.xz/adentro/suid")" = 755 ]'
check "repetido: does not overwrite" '[ "$(cat "$T/dest-repetido.tar/adentro/mismo.txt")" = uno ] && grep -q exists "$T/repetido.tar.out"'
check "sano: scripts" '[ "$(cat "$T/dest-sano.zip/adentro/carpeta/日本語.txt")" = こんにちは ] && [ -d "$T/dest-sano.zip/adentro/carpeta/sub/vacío" ]'
check "basura: error" 'grep -q "^err" "$T/basura.zip.out"'
check "suelto: raw" '[ "$(cat "$T/dest-suelto.txt.gz/adentro/raw.bin")" = "texto comprimido suelto" ]'
# split archives (GitHub #103): every volume's fd, in order, read as one archive
for set in vol span; do
  if [ $set = vol ]; then vols=$(ls "$T/arch"/vol.zip.0*); else vols="$(ls "$T/arch"/span.z[0-9]*) $T/arch/span.zip"; fi
  d="$T/dest-$set/adentro"; mkdir -p "$d"
  # shellcheck disable=SC2086
  build/doc-test build/lord-doc vextract "$d" $vols > "$T/$set.out" 2>&1
  build/doc-test build/lord-doc vlist $vols > "$T/$set.list" 2>&1
  check "split $set: listed" 'grep -q "sub/c.txt" "$T/$set.list"'
  check "split $set: extracted" '[ "$(cat "$d/a.txt")" = hola ] && [ "$(cat "$d/sub/c.txt")" = fin ] && [ "$(wc -c < "$d/sub/b.txt")" = 300000 ] && grep -q "\"skipped\":0" "$T/$set.out"'
done
# the confinement
build/doc-test build/lord-doc selftest > "$T/self.out" 2>&1
# the same confinement in extraction mode (with a writable folder)
mkdir -p "$T/rw"
build/doc-test build/lord-doc selftest-arc "$T/rw" > "$T/self-arc.out" 2>&1
echo "== selftest (extraer): $(tail -1 "$T/self-arc.out")"
check "extract: cannot read ~/.ssh" 'grep -q "\"ssh\":[1-9]" "$T/self-arc.out"'
check "extract: cannot write /tmp" 'grep -q "\"write_tmp\":[1-9]" "$T/self-arc.out"'
check "extract: no sockets" 'grep -q "\"unix_socket\":[1-9]" "$T/self-arc.out" && grep -q "\"inet\":[1-9]" "$T/self-arc.out"'

echo "== selftest: $(cat "$T/self.out")"
check "cannot read ~/.ssh" 'grep -q "\"ssh\":[1-9]" "$T/self.out"'
check "cannot read the home folder" 'grep -q "\"home_file\":[1-9]" "$T/self.out"'
check "cannot write /tmp" 'grep -q "\"write_tmp\":[1-9]" "$T/self.out"'
check "no network (AF_INET)" 'grep -q "\"inet\":[1-9]" "$T/self.out"'
check "no sockets (not even unix: D-Bus, CUPS, Wayland)" 'grep -q "\"unix_socket\":[1-9]" "$T/self.out"'
check "no fork" 'grep -q "\"fork\":[1-9]" "$T/self.out"'
check "can read fonts" 'grep -q "\"fonts_ok\":0" "$T/self.out"'
# formats: 7z, tar.xz, tar.zst, tar.gz and zip (if bsdtar and zstd are there to build them)
if command -v bsdtar >/dev/null && command -v zstd >/dev/null; then
  mkdir -p "$T/fmt/src/sub"; echo hola > "$T/fmt/src/a.txt"; echo 日本語 > "$T/fmt/src/sub/b.txt"
  ( cd "$T/fmt" && bsdtar -cf t.7z --format 7zip -C src . && tar -C src -cJf t.tar.xz . && tar -C src --zstd -cf t.tar.zst . \
    && tar -C src -czf t.tar.gz . && bsdtar -cf t.zip --format zip -C src . )
  for f in t.7z t.tar.xz t.tar.zst t.tar.gz t.zip; do
    mkdir -p "$T/fmt/out-$f"
    build/doc-test build/lord-doc extract "$T/fmt/$f" "$T/fmt/out-$f" > "$T/fmt/$f.out" 2>&1
    check "formato $f" '[ "$(cat "$T/fmt/out-$f/sub/b.txt")" = 日本語 ] && grep -q "\"skipped\":0" "$T/fmt/$f.out"'
  done
  # a 7z split in byte volumes (its index is at the end: libarchive seeks across the volumes)
  head -c 200000 /dev/urandom > "$T/fmt/src/big.bin"
  ( cd "$T/fmt" && bsdtar -cf big.7z --format 7zip -C src . && split -b 60000 -d -a 3 --numeric-suffixes=1 big.7z big.7z. )
  mkdir -p "$T/fmt/out-split7z"
  # shellcheck disable=SC2046
  build/doc-test build/lord-doc vextract "$T/fmt/out-split7z" $(ls "$T/fmt"/big.7z.0*) > "$T/fmt/split7z.out" 2>&1
  check "split 7z" 'cmp -s "$T/fmt/src/big.bin" "$T/fmt/out-split7z/big.bin" && [ "$(cat "$T/fmt/out-split7z/sub/b.txt")" = 日本語 ]'
fi
# extracted where a browser looks for what it starts: without the folders that say it, and the rest as always
mkdir -p "$T/br/src/Brow/NativeMessagingHosts" "$T/br/src/Low/nativemessaginghosts" "$T/br/src/Brow/Default" "$T/br/in" "$T/br/out"
echo j > "$T/br/src/Brow/NativeMessagingHosts/h.json"; echo j > "$T/br/src/Low/nativemessaginghosts/h.json"; echo d > "$T/br/src/Brow/Default/f"
ln -s "/tmp/lord-doc-nothing-$$" "$T/br/src/Brow/Beta"; ln -s "/tmp/lord-doc-nothing-$$/SingletonSocket" "$T/br/src/Brow/SingletonSocket"
tar -C "$T/br/src" -cf "$T/br/a.tar" .
build/doc-test build/lord-doc extract "$T/br/a.tar" "$T/br/in" nohosts > "$T/br/in.out" 2>&1
check "a browser's folder: not what it starts" '[ -z "$(find "$T/br/in" -iname nativemessaginghosts)" ] && [ -f "$T/br/in/Brow/Default/f" ] && grep -q "\"why\":\"protected\"" "$T/br/in.out"'
check "a browser's folder: no link out of it, also to nothing yet" '[ -z "$(find "$T/br/in" -type l)" ] && [ "$(grep -o unsafe-link "$T/br/in.out" | wc -l)" = 2 ]'
rm "$T/br/src/Brow/Beta" "$T/br/src/Brow/SingletonSocket"; tar -C "$T/br/src" -cf "$T/br/a.tar" .
build/doc-test build/lord-doc extract "$T/br/a.tar" "$T/br/out" > "$T/br/out.out" 2>&1
check "anywhere else: all of it" '[ -f "$T/br/out/Brow/NativeMessagingHosts/h.json" ] && grep -q "\"skipped\":0" "$T/br/out.out"'
# save a copy of a PDF with annotations (the helper is still alive when the file is checked)
if [ -f /usr/share/cups/data/form_english.pdf ]; then
  build/doc-test build/lord-doc save /usr/share/cups/data/form_english.pdf "$T/copia.pdf" > "$T/save.out" 2>&1
  check "PDF: complete copy with annotations" 'grep -q "complete$" "$T/save.out" && pdfinfo "$T/copia.pdf" >/dev/null 2>&1'
fi
echo "doc-evil: $((total-fails))/$total"
rm -rf "$T"
[ "$fails" = 0 ]
