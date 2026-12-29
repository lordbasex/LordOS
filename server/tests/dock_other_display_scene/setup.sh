#!/bin/sh
# setup.sh HOME — a made-up note for the Text Editor.
mkdir -p "$1/Documents"
cat >"$1/Documents/Huerta de la terraza.txt" <<'TXT'
Huerta de la terraza

Lunes      regar los tomates y la albahaca
Martes     trasplantar la lechuga a la maceta grande
Miércoles  revisar el romero, que tenía hojas secas
Jueves     comprar tierra y dos macetas medianas
Viernes    sembrar perejil

Tomates: cinco plantas, tres con flor.
Albahaca: cortar las puntas para que se abra.
Lechuga: a la sombra después del mediodía.
TXT
