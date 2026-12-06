# Credits: Cube aquarium models

## Animated Cute Fish Pack, by Quaternius

- Author: Quaternius (https://quaternius.com, https://www.patreon.com/quaternius)
- Pack page: https://quaternius.com/packs/cutefish.html ("Animated Cute Fish Pack", February 2020)
- Download: the pack page's "Just give me the Download" link, a public Google Drive folder
  (https://drive.google.com/drive/folders/1QK5NCgIxUZ1cYGzVwaNfcfEiQhvczqUB). No account, login or payment.
- License: **CC0 1.0 Universal (Public Domain Dedication)**, https://creativecommons.org/publicdomain/zero/1.0/
  - The pack page states "License: CC0" with a link to the CC0 1.0 deed.
  - The `License.txt` inside the download says:

    ```
    ------------------------------------------------------
    LowPoly Models by @Quaternius
    Consider supporting me on Patreon, even $1 helps me a lot!

    https://www.patreon.com/quaternius
    -------------------------------------------------------

    License:
    CC0 1.0 Universal (CC0 1.0)
    Public Domain Dedication
    https://creativecommons.org/publicdomain/zero/1.0/
    ```

  - Copies kept as evidence, fetched 2026-12-06 (`license/`, hashes in `license/SHA256SUMS`): the pack page
    (`quaternius-cutefish-page.html`) and the download's `License.txt`.
  - Note: Quaternius's site-wide page https://quaternius.com/license.html now shows the "Quaternius Asset License
    (QAL) v1.0" (last updated 2026-08-28; copy in `license/license.html`). It governs assets "released by
    Quaternius under this License" and says changes are not retroactive. This pack was released under CC0
    (its page and its own `License.txt` say so), and a CC0 dedication cannot be withdrawn.
- Attribution is not required by CC0; LordOS credits the author anyway.

## What LordOS changed

All 52 models of the pack (35 animated fish, 17 props: boat, 4 docks, 5 fishing rods, 6 lures, worm) were
converted from the pack's `.blend` files to binary glTF (`.glb`) with Blender 4.3.2 in a throwaway VM:
empty meshes removed, each model's meshes joined into one, materials reduced to flat base colours
(identical colours merged), UVs dropped (the pack uses no textures), skin weights limited to 4 per vertex and
normalised, all six armature actions (Swimming_Normal, Swimming_Fast, Swimming_Impulse, Attack, Death,
Out_Of_Water) kept as glTF animations. No geometry was decimated (every model is under 2,200 triangles).
The converted files can be offered under the same terms (CC0 1.0); that is the maintainer's call.

Quaternius does not endorse LordOS.
