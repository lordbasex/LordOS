# make-index.py <repo dir> — the test repository's index-v2.json, with the files' real sizes and SHA-256.
# Covers: two languages, HTML description, beta channel, ARM-only, x86-64-only, too-new, Aurora, and hostile fields.
import hashlib, json, os, sys

repo = sys.argv[1]

def f(path):
    p = os.path.join(repo, path.lstrip('/'))
    b = open(p, 'rb').read()
    return {"name": path, "sha256": hashlib.sha256(b).hexdigest(), "size": len(b)}

def fake(path, size=1234):   # a file the index names but the repository doesn't serve
    return {"name": path, "sha256": "ab" * 32, "size": size}

def ver(code, name, apk, native=None, minsdk=21, target=34, beta=False, anti=None, perms=()):
    v = {"added": 1790000000000 + code, "file": f(apk),
         "manifest": {"versionName": name, "versionCode": code, "usesSdk": {"minSdkVersion": minsdk, "targetSdkVersion": target},
                      "signer": {"sha256": ["cd" * 32]}, "usesPermission": [{"name": p} for p in perms]}}
    if native is not None:
        v["manifest"]["nativecode"] = native
    if beta:
        v["releaseChannels"] = ["Beta"]
    if anti:
        v["antiFeatures"] = {a: {} for a in anti}
    return hashlib.sha256(apk.encode()).hexdigest(), v

def pkg(meta, *versions):
    return {"metadata": meta, "versions": dict(versions)}

index = {
    "repo": {
        "name": {"en-US": "LordOS Bridge test repo", "es": "Repositorio de prueba"},
        "icon": {"en-US": f("/icons/repo.png")},
        "address": "https://evil.example/should-not-be-used",
        "timestamp": 1796000000000,
        "categories": {
            "Games": {"name": {"en-US": "Games", "es": "Juegos"}},
            "Internet": {"name": {"en-US": "Internet", "es-ES": "Internet (es-ES)"}},
            "System": {"name": {"en-US": "System"}},
            "Bad,Category": {"name": {"en-US": "comma"}},
        },
    },
    "packages": {
        "org.example.hello": pkg({
            "added": 1700000000000, "lastUpdated": 1795000000000, "license": "GPL-3.0-or-later",
            "categories": ["Internet", "System", "Bad,Category"],
            "name": {"en-US": "Hello", "es": "Hola"},
            "summary": {"en-US": "Says hello", "es": "Saluda", "es-AR": "Saluda, che"},
            "description": {"en-US": "<p>Hello <b>world</b> &amp; friends.</p><ul><li>One</li><li>Two</li></ul>",
                            "es": "<p>Hola <b>mundo</b> &amp; amigos.</p><ul><li>Uno</li><li>Dos</li></ul>"},
            "icon": {"en-US": f("/org.example.hello/en-US/icon.png")},
            "screenshots": {"phone": {"en-US": [f("/org.example.hello/en-US/phoneScreenshots/1.png")],
                                      "es": [f("/org.example.hello/es/phoneScreenshots/1.png"), f("/org.example.hello/es/phoneScreenshots/2.png")]}},
            "authorName": "Example\tAuthor", "sourceCode": "https://example.org/hello", "webSite": "javascript:alert(1)",
        }, ver(2, "1.0", "/org.example.hello_2.apk", perms=["android.permission.INTERNET"]),
           ver(3, "1.1-beta", "/org.example.hello_3.apk", beta=True)),
        "org.example.armgame": pkg({
            "added": 1700000000000, "lastUpdated": 1794000000000, "license": "MIT", "categories": ["Games"],
            "name": {"en-US": "Arm Game"}, "summary": {"en-US": "Only ARM code"},
        }, ver(7, "7.0", "/org.example.armgame_7.apk", native=["arm64-v8a", "armeabi-v7a"], anti=["Ads", "NonFreeNet"])),
        "org.example.x86app": pkg({
            "added": 1700000000000, "lastUpdated": 1793000000000, "license": "Apache-2.0", "categories": ["System"],
            "name": {"en-US": "X86 App"}, "summary": {"en-US": "x86-64 only; its APK is tampered on the server"},
        }, ver(1, "1", "/org.example.x86app_1.apk", native=["x86_64"])),
        "org.example.toonew": pkg({
            "added": 1700000000000, "lastUpdated": 1792000000000, "license": "MIT", "categories": ["System"],
            "name": {"en-US": "Too New"}, "summary": {"en-US": "Needs Android 15"},
        }, ver(1, "1", "/org.example.toonew_1.apk", minsdk=35)),
        "com.aurora.store": pkg({
            "added": 1700000000000, "lastUpdated": 1791000000000, "license": "GPL-3.0-only", "categories": ["System"],
            "name": {"en-US": "Aurora Store"}, "summary": {"en-US": "An unofficial Google Play client"},
        }, ver(60, "4.6", "/com.aurora.store_60.apk")),
        "org.example.spoof": pkg({
            "added": 1700000000000, "lastUpdated": 1790000000000, "license": "MIT", "categories": ["System"],
            "name": {"en-US": "Safe‮gnp.exe App"}, "summary": {"en-US": "line\nbreak\u0007bell"},
            "icon": {"en-US": fake("/../../etc/passwd")},
            "screenshots": {"phone": {"en-US": [fake("/a/../b.png"), fake("/ok/shot#1.png"), fake("/ok/shot.png")]}},
        }, ("x", {"added": 1, "file": fake("/org.example.spoof_1.apk"), "manifest": {"versionCode": 1, "versionName": "1",
               "nativecode": ["arm64-v8a", "weird-abi"]}})),
        # a signed index may name a huge APK: listed as too-big, never fetched
        "org.example.huge": pkg({
            "added": 1700000000000, "lastUpdated": 1789000000000, "license": "MIT", "categories": ["Games"],
            "name": {"en-US": "Huge"}, "summary": {"en-US": "Its APK is 3 GiB"},
        }, ("h", {"added": 1, "file": fake("/org.example.huge_1.apk", 3 << 30), "manifest": {"versionCode": 1, "versionName": "1"}})),
        "bad..name": pkg({"name": {"en-US": "bad"}}, ver(1, "1", "/org.example.toonew_1.apk")),
        "org.example.noversions": pkg({"name": {"en-US": "none"}}),
    },
}
json.dump(index, sys.stdout, ensure_ascii=False, separators=(",", ":"))
