## En pocas palabras

Archivos es el explorador de archivos propio de LordOS. Tiene pestañas, cuatro vistas (iconos, lista, columnas y galería), Vista rápida con la barra espaciadora, la Papelera, etiquetas, búsqueda, archivos comprimidos que se abren como carpetas, las computadoras y carpetas compartidas de tu red, carpetas remotas por SFTP, FTP y WebDAV, y tus cuentas en la nube. Todo cambio en el disco pasa por `lord.fs`, que solo escribe en tu carpeta personal y en tus propios discos.

[[shot:0]]

## Dos paneles lado a lado (desde la 0.8.10.3)

Apretá **F3**, o elegí **Visualización → Vista dividida**, y la ventana muestra dos paneles lado a lado. Cada panel tiene su propia carpeta, su propio Atrás y Adelante, su propia vista y su propia selección. Una franja sobre cada panel dice qué carpeta muestra, y el panel en el que estás trabajando queda subrayado con el color de acento.

- **Tab** pasa al otro panel y vuelve. **Mayús+Tab** te lleva a los botones y campos de la ventana, y después Tab los recorre como siempre. Un clic en cualquier parte del otro panel hace lo mismo, y el elemento en el que hiciste clic queda seleccionado, listo para arrastrar.
- **Arrastrá** archivos de un panel al otro, o a una carpeta dentro de él. Como en todo Archivos, arrastrar mueve y arrastrar con ⌥ copia. Desde la 0.8.10.5, a otro disco (un pendrive, una carpeta de red, la nube) arrastrar copia, y con Mayús mueve.
- **F5** copia la selección a la carpeta del otro panel y **F6** la mueve. Los dos están también en el menú Edición y en el menú del clic derecho de un archivo, junto a **Abrir en el otro panel** para una carpeta. Si un nombre ya existe, Archivos pregunta, como siempre.
- Cada ventana recuerda su propia división.
- En una ventana angosta, como un mosaico de Workspaces, los paneles van uno arriba del otro.
- En los idiomas de derecha a izquierda los paneles cambian de lado, y su texto queda a la derecha.
- La barra de menús de cada tema muestra las opciones nuevas. Un tema que redibuja Archivos con un skin de app puede activar y cambiar los paneles con las mismas acciones.

Las copias y los movimientos entre paneles usan el mismo motor de copia que un arrastre, así que traen sus mismas comprobaciones: una carpeta que Archivos solo explora dice por qué no se puede cambiar, y el otro panel tiene que mostrar una carpeta real. Recientes, la Papelera, la página Red y el interior de un archivo comprimido no son carpetas a las que se pueda copiar.

[[shot:1]]

## Una caja fuerte para lo privado (desde la 0.8.10.5)

Una caja fuerte es un solo archivo cifrado que se abre como un disco en Archivos. Hacé clic derecho en una carpeta y elegí **Nueva caja fuerte…**, o usá **Cajas fuertes** en Contraseñas.

- **Se abre con** una contraseña, una llave de seguridad FIDO2 o las dos. También te da una clave de recuperación: LordOS no guarda ninguna copia, así que sin ninguna de las tres nadie puede abrirla.
- **Ajustes de la caja fuerte** (*en desarrollo, después de la 0.8.10.5*): una sola ventana para con qué se abre, cuándo se cierra, su nombre y su lugar, y sus copias. Podés pasar de la contraseña a una llave de seguridad, o a cualquiera de las dos, paso a paso: lo de antes se quita al final, cuando lo nuevo ya abrió la caja. Si perdés la clave de recuperación, ahí podés crear otra. Cuando sacás la llave que la abrió, LordOS te pregunta si la cierra, o hace lo que elegiste. Con qué se abre una caja se cambia solo en la propia computadora, nunca por un agente de IA ni desde un escritorio remoto.
- **Se cierra** con ⏏, siempre que cerrás la sesión y cuando la computadora se suspende. Si lo elegís para esa caja, también al bloquear la pantalla o después de 5, 15 o 60 minutos sin uso. Si un programa tiene un archivo abierto, la caja queda abierta y te dice cuál es. Al cerrar la sesión se cierra igual.
- **No depende de LordOS.** Es una imagen LUKS2 estándar (AES-256, con ext4 adentro), y cualquier Linux con `cryptsetup` la abre con tu contraseña.
- **«Hasta» es lo máximo que puede guardar.** En los discos de la computadora y en pendrives ext4, Btrfs o XFS, el archivo ocupa solo lo que ponés. En FAT32 y exFAT, como vienen casi todos los pendrives, ocupa el tamaño completo desde el principio. *En desarrollo, después de la 0.8.10.5:* el archivo mide solo lo que tiene adentro, unos cientos de MB si es nuevo, y crece a medida que lo llenás, en cualquier disco, también en FAT32 y exFAT, como vienen casi todos los pendrives. Copiarlo a otro disco o a una nube lleva lo que tiene adentro, no su máximo. Si borrás mucho, **Achicar…** hace al lado una copia más corta y compara cada archivo. En un pendrive lento, una copia grande se detiene unos segundos cada tanto mientras el archivo crece, y LordOS te lo dice.
- **Lo de adentro queda adentro:** afuera no se guardan miniaturas, Recientes ni historial del portapapeles, y los registros de LordOS no nombran sus archivos.
- **Las copias de seguridad saltean una caja mientras está abierta** y te lo dicen, así que cerrala cada tanto.

Lo que no hace:

- **Mientras está abierta, no protege nada de los programas que corrés.** Pueden leerla como cualquier disco, y un administrador también. Abrila solo mientras la necesitás.
- **Quitar una contraseña no es cambiar la cerradura.** Una copia anterior del archivo se sigue abriendo con la contraseña que quitaste. Si se perdió una contraseña o una llave, hacé una caja nueva y pasá todo ahí.
- **Esconde lo que tiene adentro, pero no prueba que nadie haya modificado el archivo cerrado.**
- No se puede abrir desde una carpeta de red o de la nube, ni desde adentro de otra caja.

Se probó en máquinas virtuales, con 40 cortes de luz incluidos, y con una llave de seguridad hecha por software. Después se probó a mano una llave de seguridad real, sin PIN, y funciona. **Todavía no se probó con PIN en una llave real, con una segunda llave, con una suspensión real ni en arm64.**

## Copias que dicen la verdad (desde la 0.8.10.5)

- **Arrastrar a otro disco copia.** En el mismo disco mueve, como siempre. El **+** junto al puntero dice cuál de las dos va a ser; ⌥ siempre copia y Mayús siempre mueve.
- **El progreso es real.** En un disco que enchufás, la barra sigue lo que ya está escrito, y cancelar tarda segundos en vez de minutos.
- **Una copia que no puede funcionar se rechaza antes de empezar:** un archivo de 4 GB o más en un disco FAT32, o si no hay lugar, con los tamaños.
- **Un error queda en pantalla** hasta que lo cerrás.
- **Mover a otro disco borra el original solo cuando la copia ya está de verdad en ese disco.** A las carpetas de red y a la nube no se las espera.

**En 0.8.10.4-beta y las anteriores, copiá al pendrive en vez de mover.** Esas versiones borran el original cuando parte de la copia todavía puede estar en la memoria, así que un pendrive sacado antes de tiempo puede perder los dos. Copiá, expulsá el pendrive y recién después borrá el original.

## Las teclas, Actualizar y la nube (desde la 0.8.10.5)

- **Las teclas siguen lo que ves.** Las flechas, Mayús, Inicio, Fin y Mayús + clic recorren las filas de la pantalla, también adentro de una carpeta desplegada, y el elemento al que llegan queda a la vista. En 0.8.10.4-beta y las anteriores, Mayús+↓ adentro de una carpeta desplegada podía seleccionar una carpeta que no elegiste. (#600)
- **Actualizar**, ↻ al lado de Carpeta nueva o **F5**, vuelve a listar la carpeta en el momento: sirve para lo que otra computadora acaba de poner en una carpeta de red o de la nube. Con la vista dividida, F5 sigue copiando al otro panel. Los servidores abiertos por sftp, ftp o WebDAV lo muestran en unos 15 segundos. Un caso tarda más: un archivo creado en el propio servidor de una carpeta compartida, hasta un minuto. (#602)
- **En una cuenta de la nube, el verde quiere decir «se conserva en esta computadora».** Una copia que se puede liberar en cualquier momento tiene una marca gris. Cuando dejás de conservar algo, Archivos te dice cuánto queda acá y ofrece **Liberar espacio**. (#598)
- **Guardar en un disco lento no frena el escritorio,** y las apps dicen «guardado» recién cuando el archivo está en el disco. Lo mismo vale para exportar una imagen, una grabación, un PDF o un correo.

## Cómo se mantiene seguro

Archivos nunca ejecuta un comando. Copiar, mover, renombrar y la Papelera son llamadas a `lord.fs` que comprueba `lord-server`, que rechaza las carpetas que el sistema lee para iniciar o instalar algo. La vista dividida no agrega ningún permiso nuevo: el segundo panel usa las mismas llamadas que el primero.
