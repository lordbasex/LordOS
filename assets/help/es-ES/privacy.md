---
title: Privacidad y permisos
section: system
order: 64
keywords: privacidad, permisos, cámara, micrófono, pantalla, aislamiento, seguridad, contraseñas, kdbx
---
# Privacidad y permisos

- **Permisos:** la primera vez que una app quiere usar la **cámara**, el **micrófono**, la
  **pantalla** o tus archivos, el sistema te pregunta. En [Ajustes → Privacidad](settings:privacy)
  ves y cambias cada permiso (Permitir, Preguntar, Denegar); el cambio vale en el momento.
- **Indicadores:** mientras algo usa la cámara, el micrófono o la pantalla, se ve un punto en la
  barra de menú.
- **Apps aisladas:** las apps que instalas desde la Tienda (`.lpk`) corren en su propio proceso,
  encerradas: no ven tus archivos salvo los que les des, y no pueden ejecutar programas.
- **Firmas:** cada app instalada se verifica con su firma antes de abrirse.
- **Archivos de afuera:** los PDF, comprimidos, imágenes y vídeos se abren en procesos aparte y
  encerrados.
- **Ventanas protegidas:** las que muestran contraseñas salen en negro en capturas, grabaciones y
  el escritorio remoto.

El [Monitor](help:monitor) muestra con quién se conecta cada app y qué apps usaron la cámara o el
micrófono.

## Tus contraseñas en un archivo tuyo

Contraseñas guarda tu bóveda en la carpeta de LordOS. Si quieres que la abran otros gestores de contraseñas, elige **Ajustes →
Archivo → Convertir…** en Contraseñas: crea un archivo `.kdbx` estándar en la carpeta que elijas y compara cada elemento. La bóveda
de antes queda hasta que la borres. Si otro programa u otro ordenador cambia el archivo, Contraseñas une los cambios, y te
pregunta cuando los dos lados cambiaron el mismo elemento.
Un doble clic en un `.kdbx` lo abre en Contraseñas, o te pregunta si quieres añadirlo a la lista; eso no cambia nada del archivo.
En **Ajustes → Apps por defecto** puedes elegir otro programa para ellos.
