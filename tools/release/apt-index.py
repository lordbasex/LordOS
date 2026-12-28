#!/usr/bin/env python3
"""apt-index.py: what one architecture's Packages index of LordOS's APT repository may list (tools/release/apt-repo.sh).

    python3 -I tools/release/apt-index.py filter ARCH PACKAGES [OTHER...]   rewrites PACKAGES without what it leaves out
    python3 -I tools/release/apt-index.py check  ARCH PACKAGES [OTHER...]   exit 1 when a listed package can't be installed

An "Architecture: all" package is in every architecture's index, also when the version of LordOS it needs was published
for another architecture only. #674: lordos-themes 0.8.10.2 to 0.8.10.4 were listed for arm64, each needing exactly a
lordos that arm64 didn't have: the Store offered an update that could never be installed, and a computer with 0.8.10 or
0.8.9.6.3 could not update LordOS at all. "filter" leaves such a package out of that index (its .deb stays in the pool,
and it comes back by itself when what it needs is published), and what needed it in turn, and says each one. "check"
reads a finished index and names every package whose dependencies the repository can't satisfy.

Debian is another repository, not seen here: a dependency counts as ours, and has to be in this index, when it names a
lordos package, or asks for one exact version of a package that LordOS's repository has (in this index or in the OTHER
architectures' given with it), or a version LordOS built ("lordos" in it). Everything else is taken as Debian's.
"""
import functools
import os
import re
import sys


def _order(c):
    if c == "~":
        return -1
    if c.isdigit() or c == "":
        return 0
    return ord(c) if c.isalpha() else ord(c) + 256


def _part(a, b):
    i = j = 0
    while i < len(a) or j < len(b):
        while (i < len(a) and not a[i].isdigit()) or (j < len(b) and not b[j].isdigit()):
            x = _order(a[i] if i < len(a) else "")
            y = _order(b[j] if j < len(b) else "")
            if x != y:
                return -1 if x < y else 1
            i += i < len(a) and not a[i].isdigit()
            j += j < len(b) and not b[j].isdigit()
        m = re.compile(r"\d*").match(a, i)
        n = re.compile(r"\d*").match(b, j)
        x, y = int(m[0] or 0), int(n[0] or 0)
        if x != y:
            return -1 if x < y else 1
        i, j = m.end(), n.end()
    return 0


def vercmp(a, b):
    """dpkg's comparison of two versions: -1, 0 or 1"""
    def split(v):
        epoch, _, rest = v.rpartition(":") if ":" in v else ("0", "", v)
        up, _, rev = rest.rpartition("-") if "-" in rest else (rest, "", "")
        return int(epoch or 0), up, rev
    x, y = split(a), split(b)
    if x[0] != y[0]:
        return -1 if x[0] < y[0] else 1
    return _part(x[1], y[1]) or _part(x[2], y[2])


OPS = {"=": lambda c: c == 0, "<<": lambda c: c < 0, "<=": lambda c: c <= 0, "<": lambda c: c <= 0,
       ">>": lambda c: c > 0, ">=": lambda c: c >= 0, ">": lambda c: c >= 0, "": lambda c: True}
REL = re.compile(r"^\s*([a-z0-9][a-z0-9+.-]*)(?::([a-z0-9-]+))?\s*(?:\(\s*(<<|<=|=|>=|>>|<|>)\s*([^)\s]+)\s*\))?\s*(?:\[[^]]*\])?\s*$")


def relations(value):
    """[[(name, op, version), alternative...], group...] of a Depends field"""
    out = []
    for group in value.split(","):
        if not group.strip():
            continue
        alts = []
        for alt in group.split("|"):
            m = REL.match(alt)
            if not m:
                raise SystemExit(f"apt-index.py: can't read the dependency {alt.strip()!r}")
            alts.append((m[1], m[3] or "", m[4] or ""))
        out.append((group.strip(), alts))
    return out


class Package:
    def __init__(self, text):
        self.text = text
        f = {}
        key = None
        for line in text.split("\n"):
            if line[:1] in " \t":
                if key:
                    f[key] += "\n" + line
            elif ":" in line:
                key, _, v = line.partition(":")
                key = key.lower()
                f[key] = v.strip()
        self.name, self.version, self.arch = f.get("package", ""), f.get("version", ""), f.get("architecture", "")
        self.depends = relations(", ".join(" ".join(f[k].split()) for k in ("pre-depends", "depends") if f.get(k)))
        self.provides = [a[0] for _, a in relations(" ".join(f.get("provides", "").split()))]

    def __str__(self):
        return f"{self.name} {self.version}"


def read(path):
    with open(path, encoding="utf-8") as f:
        return [Package(s.strip("\n")) for s in re.split(r"\n\s*\n", f.read()) if s.strip()]


def missing(p, have, ours):
    """the first dependency of p that is LordOS's to give and that the index (have) can't"""
    for text, alts in p.depends:
        mine = True
        for name, op, ver in alts:
            if any(OPS[op](vercmp(v, ver)) if op else True for v in have.get(name, ())):
                break
            if not (name.startswith("lordos") or (op == "=" and (name in ours or "lordos" in ver))):
                mine = False                # Debian may have it
        else:
            if mine:
                return text
    return None


def table(packages):
    have = {}
    for p in packages:
        have.setdefault(p.name, []).append(p.version)
        for name, op, ver in p.provides:
            have.setdefault(name, []).append(ver if op == "=" else "0~unversioned")
    return have


def main():
    if len(sys.argv) < 4 or sys.argv[1] not in ("filter", "check"):
        sys.exit(__doc__)
    mode, arch, path = sys.argv[1:4]
    packages = read(path)
    if not packages:
        sys.exit(f"apt-index.py: {path} lists nothing")
    ours = {p.name for p in packages}
    for other in sys.argv[4:]:
        ours |= {p.name for p in read(other)}
    out = []
    while mode == "filter":                 # until nothing else is left out: one may have been what another needed
        have = table(packages)
        gone = [(p, m) for p in packages if p.arch == "all" for m in [missing(p, have, ours)] if m]
        if not gone:
            break
        out += gone
        drop = {id(p) for p, _ in gone}
        packages = [p for p in packages if id(p) not in drop]
    for p, why in sorted(out, key=lambda g: (g[0].name, functools.cmp_to_key(vercmp)(g[0].version))):
        print(f"  left out of the {arch} index: {p} (it needs {why}, which isn't published for {arch})")
    if out:
        tmp = path + ".new"
        with open(tmp, "w", encoding="utf-8") as f:
            f.write("".join(p.text + "\n\n" for p in packages))
        os.replace(tmp, path)
    if mode == "check":
        have = table(packages)
        bad = [(p, m) for p in packages for m in [missing(p, have, ours)] if m]
        for p, why in bad:
            print(f"  {arch}: {p} can't be installed: it needs {why}, which this index doesn't have", file=sys.stderr)
        if bad:
            sys.exit(1)
        print(f"  {arch}: every one of the {len(packages)} packages listed can be installed")


main()
