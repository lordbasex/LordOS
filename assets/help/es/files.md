---
title: Archivos
app: files
section: apps
order: 20
keywords: archivos, carpetas, papelera, explorador, finder, comprimir, etiquetas, caja fuerte, cifrado
---
# Archivos

El explorador de archivos.

## Lo básico

- **Barra lateral:** Recientes, Aplicaciones, tus carpetas (Escritorio, Documentos, Descargas,
  Música, Imágenes, Videos), los discos conectados, las etiquetas y la Papelera.
- **Vistas:** íconos (❖1), lista (❖2), columnas (❖3) y galería (❖4). También se puede agrupar por
  tipo, fecha o tamaño.
- **Pestañas** (❖T) y **ventanas nuevas** (❖N).
- **Vista rápida:** Espacio muestra la imagen, el texto, el PDF o el video sin abrirlo; las
  flechas pasan al siguiente.
- **Propiedades** (❖I): tamaño, ubicación, fechas, permisos y «Abrir con».

## Trabajar con archivos

- **Copiar, cortar y pegar** (❖C, ❖X, Ctrl+V) y **arrastrar** a otra carpeta, a la barra lateral
  o a una pestaña. Las copias grandes van en segundo plano, con progreso abajo.
- **Arrastrar** mueve en el mismo disco y copia a otro (un pendrive, una carpeta de red, la nube): el + junto al puntero
  quiere decir que copia. Con ⌥ copia siempre y con Mayús mueve.
- **Renombrar:** Enter. **Carpeta nueva:** ❖⇧N. **Duplicar:** ❖D.
- **Papelera:** ❖⌫ o Supr. Desde la Papelera se restaura o se borra definitivamente.
- **Comprimidos:** doble clic en un `.zip`, `.tar.gz`, `.7z`… lo abre como una carpeta; con el
  clic derecho están «Extraer aquí» y «Comprimir».
- **Etiquetas de colores:** clic derecho → una etiqueta. Después aparecen en la barra lateral.
- **Actualizar** (❖R, F5 o la ↻ al lado de Carpeta nueva): vuelve a listar la carpeta en el momento, para ver lo que
  otra computadora acaba de poner en una carpeta de red o de la nube. En un servidor abierto con sftp, ftp o WebDAV
  puede tardar unos 15 segundos.
- **Carpetas de la nube:** la marca verde es lo que se conserva en esta computadora; la gris, una copia que LordOS puede
  quitar cuando necesita lugar. Al dejar de conservar algo, LordOS ofrece **Liberar espacio** con las copias que siguen
  en el equipo; lo que todavía no subió se queda.
- **Ocultos:** ❖⇧. los muestra.

## Cajas fuertes

Una **caja fuerte** es un archivo cifrado que se abre como un disco en Archivos. Clic derecho en una carpeta → **Nueva caja
fuerte…**, o entrá en **Cajas fuertes**, en Contraseñas.

- Se abre con una contraseña, una llave de seguridad o su **clave de recuperación**. LordOS no guarda ninguna copia de esa
  clave: anotala. Sin ninguna de las tres, nadie puede abrir la caja.
- **Se cierra** con ⏏, al cerrar la sesión y cuando el equipo se suspende. También podés hacer que se cierre al bloquear la
  pantalla o después de un tiempo sin uso.
- Mientras está abierta, los programas que usás la pueden leer como a cualquier otro disco.
- Cerrala antes de una copia de seguridad: una caja abierta no se copia.
- **Ajustes de la caja fuerte…**, en el menú de una caja o con la **i** de abajo de su ventana, es donde cambiás con qué se abre (la
  contraseña, la llave de seguridad o cualquiera de las dos), cuándo se cierra, su nombre y su lugar. Siempre se te pide abrirla
  antes, y lo de antes se quita al final, cuando lo nuevo ya la abrió.
- **¿Perdiste la clave de recuperación?** En Ajustes de la caja fuerte → Llaves y contraseña → **Crear una nueva…**. La vieja deja de
  funcionar. Si alguien puede tenerla, falta algo más: todavía abre copias anteriores del archivo, así que pasá todo a una caja nueva.
- Con qué se abre una caja se cambia solo en esta computadora, no desde un escritorio remoto.
- Una llave a la que le pusiste un PIN después sigue abriendo la caja con solo tocarla. Para cambiarlo: Ajustes de la caja fuerte →
  la llave → **Pedir también su PIN…**. Ese PIN es el de la llave, no la contraseña de la caja. Si un programa borra una llave, pasa a ser otra: ya no abre nada de lo de antes.

## Atajos

| Atajo | Qué hace |
|---|---|
| ❖[ · ❖] · ❖↑ | Atrás · adelante · carpeta de arriba |
| ❖↓ o doble clic | Abrir |
| ❖A | Seleccionar todo |
| ⇧clic · ❖clic | Seleccionar un rango · agregar a la selección |

Las apps solo pueden escribir en tu carpeta personal y en los discos que conectes.
