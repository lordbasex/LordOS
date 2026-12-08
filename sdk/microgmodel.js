// microgmodel.js — microG for the person's Android, the rules only (LordOS-bridge docs/proto/microg-eval.md; approved
// by the maintainer on 2026-12-08 as an opt-in, off by default: exceptions M1–M7; AGENTS.md "Android: microG").
// Pure, no lord.*: sdk/microg.js runs it, server/tests/android_microg_model_test.mjs tests it.
//
// microG (microg.org, Apache-2.0, not made by Google or LordOS) stands in for Google Play services: push notifications,
// maps and the location API for apps that need them. It is two ordinary Android apps installed from microG's own
// repository (pinned key below), and our image's framework presents them to apps as Google Play services only while the
// person's saved choice is on (admin.c android-microg → android-start --microg → ro.lordos.microg=1, M1/M7).
//
//   MICROG_PACKAGES            the two packages, installable only from the microG source (M2)
//   MICROG_CERT_SHA256         microG's own signing certificate (the repository's and the APKs'; LineageOS's rule 3)
//   MICROG_HOSTS               where microG talks to Google for push (M6; read from GmsCore v0.3.18.252432's source)
//   microgHost(name)           the MICROG_HOSTS entry a resolved name belongs to, or null
//   microgPlan(st, on, opts)   the steps of turning it on or off: { steps: [...] } or { refused: '<error key>' }
//   keepsAndroidRunning(prefs, microgOn)   M5: microG is a reason to keep Android running in the background
export const MICROG_SOURCE = 'microg';
export const MICROG_SERVICES = 'com.google.android.gms';
export const MICROG_COMPANION = 'com.android.vending';
export const MICROG_PACKAGES = Object.freeze([MICROG_SERVICES, MICROG_COMPANION]);
export const MICROG_CERT_SHA256 = '9bd06727e62796c0130eb6dab39b73157451582cbd138e86c468acc395d14165';
// The Google certificate microG presents (and index-v2's `signer` lists for these two packages): never a trust anchor.
export const GOOGLE_FAKE_CERT_SHA256 = 'f0fd6c5b410f25cb25c3b53346c8972fae30f8ee7411df910480ad6b2d60db83';

// microG's own sources (GmsCore v0.3.18.252432): McsService.SERVICE_HOST and its ports, CheckinClient.SERVICE_URL,
// RegisterRequest.SERVICE_URL, AuthRequest.SERVICE_URL. Check-in and push are off in microG until the person turns
// push on in microG's settings; the account hosts are used only if a Google account is signed in.
export const MICROG_HOSTS = Object.freeze([
  Object.freeze({ host: 'mtalk.google.com', ports: Object.freeze([5228, 443]), use: 'push' }),
  Object.freeze({ host: 'android.clients.google.com', ports: Object.freeze([443]), use: 'checkin' }),
  Object.freeze({ host: 'android.googleapis.com', ports: Object.freeze([443]), use: 'account' }),
  Object.freeze({ host: 'accounts.google.com', ports: Object.freeze([443]), use: 'account' }),
]);

export function microgHost(name) {
  const n = String(name || '').toLowerCase().replace(/\.$/, '');
  if (!n || n.length > 253) return null;
  return MICROG_HOSTS.find((h) => n === h.host) || null;
}

export const isMicrogPackage = (p) => MICROG_PACKAGES.includes(p);

// The steps, in order, for the person's switch, each order putting a failure on the safe side. st: androidSys's state
// ({ installed, images, running, microg, gapps }); opts.installed: the packages Android has now; opts.store: the
// Android store can install from and remove for the microG source.
//   on   refused without Android or the store, and while Google Play is there (M3: both claim the same two package
//        names); install what is missing first, then save the choice, then restart (a failed install leaves the choice
//        off)
//   off  never refused: save the choice off first, restart, then remove what is there when the store can (a failed
//        removal leaves microG installed but no longer trusted as Play services)
//   restart: only if Android runs when that step comes (sdk/microg.js asks then: installing may have started it, with
//        the choice still off)
export function microgPlan(st, on, opts = {}) {
  const s = st || {};
  const have = new Set(Array.isArray(opts.installed) ? opts.installed : []);
  const steps = [];
  if (on) {
    if (!s.installed || !s.images) return { refused: 'android.notInstalled' };
    if (!opts.store) return { refused: 'android.microgUnavailable' };
    if (s.gapps) return { refused: 'android.microgGapps' };
    for (const p of MICROG_PACKAGES) if (!have.has(p)) steps.push({ step: 'install', pkg: p });
    steps.push({ step: 'save', on: true });
    steps.push({ step: 'restart' });
  } else {
    steps.push({ step: 'save', on: false });
    steps.push({ step: 'restart' });
    if (opts.store) for (const p of [...MICROG_PACKAGES].reverse()) if (have.has(p)) steps.push({ step: 'remove', pkg: p });
  }
  return { steps };
}

// M5: Android stays running in the background for an app the person allowed, or for microG's push while microG is on
// and the person kept "Keep Android running for notifications" on
export function keepsAndroidRunning(prefs, microgOn) {
  const p = prefs || {};
  return (Array.isArray(p.background) && p.background.length > 0) || (!!microgOn && p.microgPush === true);
}
