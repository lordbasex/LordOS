// imageactions.js — Files' right-click menu on pictures (docs/AI.md "Image", docs/FILES.md): "✨ Lumo" (Enhance image ×4
// with Real-ESRGAN in the confined lord-upscale helper, sdk/upscale.js) and "Quick actions" (set as the desktop
// wallpaper, rotate left or right). Which items show for a selection is sdk/upscalemodel.js imageMenu (pure, tested by
// server/tests/upscale_model_test.mjs); this file runs them.
//
//   Enhance   one picture at a time (lord-upscale runs one job per session and takes seconds to minutes): a sticky
//             notification with its progress and Cancel; when it is done the notification opens the new
//             "<name> (×4).png" next to the original (never overwritten), and says whether the graphics card or the
//             processor made it; a failure says why (errors.media.upscale*).
//   Wallpaper Settings → Wallpaper's "your own pictures" path exactly: the wallpaper-image action keeps a copy in the
//             home folder (person-only under Hands, lord-server's rule), then it is chosen for every display.
//   Rotate    in place for PNG and JPEG, as the markup editor saves (apps/screenshots/editor.jsx): lord-media writes the
//             rotated picture to a hidden file next to it (it never writes over a file), the original goes to the Trash
//             (so a rotation can be undone from there) and the rotated one takes its name. Other formats (WebP, BMP,
//             TIFF, HEIC, AVIF), which lord-media doesn't write, get a rotated PNG copy "<name> (rotated).png". If the
//             original can't go to the Trash the rotated picture stays as such a copy: the original is never lost.
import {
  notify, updateNotification, enhanceImage, upscaleModels, imageMenu, media, imageEdit, fs, wm, t, errorText, settings,
  addWallpaperImage, wallpaperPatch, slideshowStop, openFileWithApps,
} from '@lordos/sdk';

const APP = 'files';
const MAX_WALLPAPER_IMAGES = 12;          // Settings → Wallpaper keeps this many of your own pictures (WallpaperGallery.jsx)
const exists = (p) => { try { fs.stat(p); return true; } catch (e) { return false; } };

// The menu rows for the selection `list` (Files' entries), or []. ctx: { writable, say(text), changed() }
export function imageMenuItems(list, ctx) {
  const menu = imageMenu(list, { models: upscaleModels(), writable: !!ctx.writable });
  const rows = [];
  if (menu.lumo) {
    const sub = menu.lumo.getTools
      ? [{ label: t('files.lumo.getTools'), onClick: () => wm.open('settings', { args: { section: 'ai', page: 'img' } }) }]
      : menu.lumo.enhance.map((m) => ({ label: t(m === 'x4plus-anime' ? 'files.lumo.enhanceAnime' : 'files.lumo.enhance'), onClick: () => enhance(list[0].path, m, ctx) }));
    rows.push({ label: `✨ ${t('files.lumo.menu')}`, submenu: sub });
  }
  if (menu.quick) {
    const sub = [];
    if (menu.quick.wallpaper) sub.push({ label: t('files.quick.wallpaper'), onClick: () => setWallpaper(list[0].path, ctx) });
    if (menu.quick.rotate) {
      const paths = list.map((e) => e.path);
      if (sub.length) sub.push('-');
      sub.push({ label: t('photos.rotateLeft'), onClick: () => rotate(paths, -1, ctx) }, { label: t('photos.rotateRight'), onClick: () => rotate(paths, 1, ctx) });
    }
    rows.push({ label: t('files.quick.menu'), submenu: sub });
  }
  return rows;
}

// ---- Enhance image (×4) ----

function enhance(path, model, ctx) {
  const name = fs.basename(path);
  let id = 0, last = -1;
  const job = enhanceImage(APP, path, model, {
    onProgress: (p) => {
      const pct = Math.floor((p || 0) * 100);
      if (id && pct !== last) { last = pct; updateNotification(id, { progress: p || 0 }); }
    },
  });
  id = notify({ app: APP, title: t('files.lumo.working', { name }), body: t('files.lumo.workingBody'), sticky: true, sound: false, progress: 0,
    actions: [{ id: 'cancel', label: t('files.cancel'), run: () => job.cancel() }] });
  if (!id) ctx.say(t('files.lumo.working', { name }));        // notifications off for Files: its status line says it
  job.promise.then((r) => {
    if (r.ok) {
      const out = fs.basename(r.path);
      const open = () => openFileWithApps(r.path, out);
      const body = [out, r.width && r.height ? `${r.width} × ${r.height}` : '', t(r.backend === 'vulkan' ? 'files.lumo.onGpu' : 'files.lumo.onCpu')].filter(Boolean).join(' · ');
      ctx.changed();
      if (id) updateNotification(id, { title: t('files.lumo.done', { name }), body, progress: null, sticky: false,
        actions: [{ id: 'open', label: t('files.lumo.open'), primary: true, run: open }], defaultAction: { id: 'open', run: open } }, { reshow: true });
      else ctx.say(`${t('files.lumo.done', { name })} · ${body}`);
      return;
    }
    if (r.code === 'cancelled') {
      if (id) updateNotification(id, { title: t('files.lumo.cancelled', { name }), body: '', progress: null, sticky: false, actions: [] });
      else ctx.say(t('files.lumo.cancelled', { name }));
      return;
    }
    const why = errorText(r.code || 'media.upscaleFailed');
    if (id) updateNotification(id, { title: t('files.lumo.failed', { name }), body: why, progress: null, sticky: false, actions: [] }, { reshow: true });
    else ctx.say(`${t('files.lumo.failed', { name })}: ${why}`);
  });
}

// ---- Set as desktop wallpaper ----

function setWallpaper(path, ctx) {
  const name = fs.basename(path);
  addWallpaperImage(path).then((id) => {
    const ids = settings.get().wallpaperImages || [];
    settings.set({ wallpaperImages: [id, ...ids.filter((x) => x !== id)].slice(0, MAX_WALLPAPER_IMAGES) });
    const now = settings.get();
    settings.set({ ...wallpaperPatch(now, id, null), ...slideshowStop(now) });      // every display, as Settings' "Desktop"
    ctx.say(t('files.quick.wallpaperDone', { name }));
  }).catch((e) => ctx.say(`${t('files.quick.wallpaperFailed', { name })}: ${errorText(e)}`));
}

// ---- Rotate left / right ----

async function rotate(paths, quarter, ctx) {
  let done = 0, copies = 0, failed = null;
  for (const path of paths) {
    const name = fs.basename(path);
    const plan = imageEdit.savePlan(path, t('files.quick.rotatedSuffix'));
    const target = plan.replace ? plan.temp : imageEdit.freeCopy(plan, exists);
    if (!target) { failed = { name, error: 'media.fileExists' }; continue; }
    const r = await media.edit(APP, path, target, { rotate: quarter * 90, format: plan.format });
    if (!r.ok) { failed = { name, error: r.error }; continue; }
    const made = r.path || target;
    if (!plan.replace) { copies++; continue; }
    try { fs.trash(path); } catch (e) {
      // the original can't go to the Trash: the rotated picture stays, as a copy next to it
      const copy = imageEdit.freeCopy(plan, exists);
      try { fs.rename(made, copy); copies++; } catch (x) { failed = { name, error: x?.message }; }
      continue;
    }
    try { fs.rename(made, path); done++; } catch (e) {
      // the original is in the Trash; the rotated picture gets a visible name rather than stay hidden
      const copy = imageEdit.freeCopy(plan, exists);
      try { fs.rename(made, copy); copies++; } catch (x) { /* it stays as the hidden file */ }
      failed = { name, error: e?.message };
    }
  }
  ctx.changed();
  if (failed) ctx.say(`${t('files.quick.rotateFailed', { name: failed.name })}${failed.error ? `: ${errorText(failed.error)}` : ''}`);
  else if (copies && !done) ctx.say(t('files.quick.rotatedCopy', { count: copies }));
  else ctx.say(t('files.quick.rotated', { count: done + copies }));
}
