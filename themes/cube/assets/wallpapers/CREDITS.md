# Reef wallpapers — credits

`reef-dusk` (dark) and `reef-lagoon` (light), each at 3840×2160 (`@3840x2160.jpg`) and 1920×1080, with 320×180
thumbnails.

- Original art by LordOS (IPERFEX), 2026. Rendered by `tools/cube-wallpaper.mjs` in the LordOS repository: a
  procedural reef scene written for LordOS (water, light shafts, sand with caustics, rocks, kelp, coral, sea grass,
  five kinds of reef fish drawn from our own shapes, bubbles). No photograph, model, texture or third-party artwork
  goes into it, and no other program's code or art was used. Same licence as this theme (MIT).
- Inspired, in mood only, by aquarium desktop effects in general (videos and screenshots); nothing was copied.
- To make them again: `node tools/cube-wallpaper.mjs OUT_DIR dusk lagoon` (Node.js; `cjpeg` for the JPEG files),
  then copy `reef-<v>-3840x2160.jpg` → `reef-<v>@3840x2160.jpg` and `reef-<v>-1920x1080.jpg` → `reef-<v>.jpg`;
  thumbnails with `ffmpeg -vf scale=320:180:flags=lanczos`.
- The living aquarium (GPU path) draws the same idea live; the fish there come from Quaternius's
  "Animated Cute Fish Pack" (CC0), credited in the theme's PROVENANCE.md. These stills don't use those models.
