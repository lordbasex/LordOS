#!/bin/sh
# setup.sh HOME — the scene's home (tests/app_scene_headless.sh settings_flatpak_folders_scene): two fake Flatpak apps in
# the user's installation (what lord-server's launcher reads: app/<id>/current → x86_64/stable/active/metadata and the
# exported .desktop file; nothing here is ever run), a document in a folder that is read-only in their view
# (~/a-validar/qa-flatpak) and in another (~/Informes), and a list with a folder already allowed, one that is gone and an
# "Only this file" answer.
H=${1:?usage: setup.sh HOME}
C64=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef
F="$H/.local/share/flatpak"
for id in org.libreoffice.LibreOffice org.gnome.TextEditor; do
    mkdir -p "$F/app/$id/x86_64/stable/$C64" "$F/exports/share/applications" || exit 1
    printf '[Application]\nname=%s\n\n[Context]\nfilesystems=host;\n' "$id" >"$F/app/$id/x86_64/stable/$C64/metadata"
    ln -s "$C64" "$F/app/$id/x86_64/stable/active"
    ln -s x86_64/stable "$F/app/$id/current"
done
printf '[Desktop Entry]\nType=Application\nName=LibreOffice\nExec=libreoffice %%U\nMimeType=application/vnd.oasis.opendocument.text;\n' \
    >"$F/exports/share/applications/org.libreoffice.LibreOffice.desktop"
printf '[Desktop Entry]\nType=Application\nName=Text Editor\nExec=gnome-text-editor %%U\nMimeType=text/plain;\n' \
    >"$F/exports/share/applications/org.gnome.TextEditor.desktop"
mkdir -p "$H/a-validar/qa-flatpak" "$H/Informes" "$H/Proyectos/web" "$H/Documents" || exit 1
printf 'odt\n' >"$H/a-validar/qa-flatpak/informe.odt"
printf 'odt\n' >"$H/Informes/trimestre.odt"
printf '{"version":1,"apps":{"org.libreoffice.LibreOffice":{"allow":["%s/Proyectos/web","%s/Viejo"],"only":["%s/Descargas-viejas"]}}}\n' \
    "$H" "$H" "$H" >"$H/.config/lordos/flatpak-folders.json"
chmod 600 "$H/.config/lordos/flatpak-folders.json"
