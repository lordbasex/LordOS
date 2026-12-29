## En pocas palabras

LordOS es una distribución GNU/Linux basada en Debian 13. Lo que la hace distinta es el escritorio: en lugar de traer GNOME o KDE, LordOS tiene un entorno de escritorio propio, construido desde sus componentes fundamentales sobre Debian y Wayland.

Pensalo como una casa. Debian y el kernel Linux son los cimientos, las cañerías y la instalación eléctrica: se reutilizan, están muy probados y los mantiene una comunidad enorme. LordOS construye las habitaciones donde vivís de verdad: la pantalla que ves, las ventanas que movés, las apps que abrís y los guardias en las puertas.

[[shot:0]]

[[diagram:layers]]

## Qué es propio y qué se reutiliza

Acá conviene ser preciso, porque es fácil exagerar con "propio".

**Escrito para LordOS (en este repositorio):**

- **El servidor gráfico y compositor Wayland** (`lord-server`, en C). Configura los modos de pantalla directamente con la interfaz DRM/KMS del kernel, sin libdrm; lee teclados, mouse, touchpads y pantallas táctiles desde evdev, sin libinput; compone cada ventana; y habla el protocolo Wayland con las apps de Linux.
- **El motor de interfaz.** El escritorio y las apps nativas están escritos en JavaScript con React. Corren sobre QuickJS (un motor de JavaScript chico, incluido como código fuente) dentro de `lord-server`, con un árbol de nodos nativo, un motor de layout flexbox, un rasterizador 2D y un motor de texto escritos en C. Detrás de la interfaz no hay ningún motor de navegador web.
- **Las apps nativas:** Archivos, Ajustes, Terminal, Tienda, Mail, Calendario, Contactos, Recordatorios, Contraseñas, Monitor, Fotos, Reproductor, Visor de PDF, Discos, Copias de seguridad y el resto, todas apps React sobre el mismo motor.
- **Los servicios de seguridad:** el lanzador de la caja de arena de las apps, el broker de permisos, el almacén de permisos por app, el servicio de firewall (`lord-netperm`), la firma de paquetes y la bóveda de contraseñas (`lord-vault`).
- **Servicios del sistema** como el gestor de sesiones y la pantalla de ingreso (`lord-sessiond`), el servicio de red (`lord-netd`) y el de ventiladores (`lord-fand`).

**Reutilizado de Debian y del mundo del software libre:**

- el kernel Linux y los paquetes de Debian (`dpkg` sigue desempaquetando y configurando cada paquete);
- Mesa, para la composición opcional en GPU;
- PipeWire, para el sonido;
- el propio protocolo Wayland, a través de `libwayland-server` y `libwayland-client`;
- `libxkbcommon` para las distribuciones de teclado;
- bibliotecas que se usan solo dentro de procesos ayudantes aislados: FFmpeg (multimedia), Poppler y libarchive (documentos), OpenSSL (TLS para el correo y el escritorio remoto), el núcleo de FreeRDP (RDP en Remote Desk), Monocypher (la criptografía de la bóveda; `lord-server` también la enlaza, solo para las copias de seguridad cifradas), libpipewire (compartir pantalla, `lord-screencast`), Tesseract (reconocimiento de texto), audio.cpp (leer en voz alta), nanosvg (íconos SVG);
- WPE WebKit, solo en `lord-web`, el LordOS Web Runtime opcional, con la caja de arena propia de WebKit alrededor de sus procesos web y de red.

La regla que sigue el proyecto está escrita en `docs/ARCHITECTURE.md`: dentro de LordOS no se usan X11, wlroots, libdrm, libinput, WebKit, GTK ni Qt; la única excepción es el runtime opcional de apps web, `lord-web`. Las apps GTK y Qt igual funcionan, como clientes Wayland.

## Cómo llega un cuadro a la pantalla

Esto es lo que pasa cuando pasás el mouse por el Dock, paso a paso:

1. El kernel entrega un evento de entrada por evdev. `lord-server` lo lee y busca qué nodo de la interfaz está bajo el puntero.
2. Llama al manejador de eventos de JavaScript. React actualiza su estado y le avisa al motor qué nodos cambiaron: un estilo, un hijo, un texto.
3. El motor recalcula el layout y calcula la región dañada: solo la parte de la pantalla que de verdad cambió.
4. Repinta solo esa región, la copia al buffer trasero, dibuja el cursor y cambia de página en el siguiente refresco vertical.

Si hay una GPU con aceleración 3D, la composición pasa por Mesa (GBM, EGL y GLES2). Si no la hay, o si el único renderizador es uno por software, el trabajo lo hace el camino por CPU. El camino por CPU siempre tiene que seguir funcionando: es una regla firme del código (`LORD_GPU=0` lo fuerza), y la entrada "modo seguro" de grub lo usa.

[[diagram:frame]]

## Dónde se enchufan las apps de Linux

En un escritorio LordOS hay cuatro tipos de ventanas, y se conectan en capas distintas:

- **Las apps incluidas y el tema** (barra de menú, Dock, Archivos, Ajustes…) corren dentro del contexto de JavaScript del propio `lord-server`, sobre el motor de interfaz. Las excepciones son Contraseñas y, desde 0.8.2, Mail, Calendario, Contactos y Recordatorios, que corren como procesos aislados igual que las apps `.lpk`.
- **Las apps `.lpk` instaladas** corren cada una como un proceso aparte (`lord-server --app <id>`, el mismo binario en "modo app"). Ese proceso tiene su propia copia del motor de interfaz, se encierra en una caja de arena y dibuja en un buffer de memoria compartida, que le pasa al compositor como un cliente Wayland común.
- **Las apps de Linux** (GTK, Qt, Chromium, Firefox…) se conectan al socket Wayland del compositor. Se dibujan solas; el tema les pone su marco de ventana alrededor.
- **Las apps web** (0.8.8.8, el paquete opcional `lordos-web`) corren cada una en su propio proceso `lord-web` por app y perfil, sobre WPE WebKit, como cliente Wayland del compositor (mirá [LordOS Web Runtime](/es/features/web-apps/)).

O sea que el compositor es el punto de encuentro. El motor de interfaz lo usan la interfaz y las apps propias de LordOS, no las apps de Linux.

[[shot:3]]

## Liviano por diseño

LordOS apunta a máquinas modestas. Algunas mediciones reales de los registros de prueba del proyecto:

- La ISO de la prueba final, en reposo un minuto después de ingresar, en una VM de 4 GB y 4 núcleos: **465 MB de RAM usados** por todo el sistema en la sesión live y **487 MB** en el sistema instalado, con la CPU **99 % ociosa**. El arranque tardó 16,3 s (`docs/ISO.md`, "Final ISO test").
- En una Raspberry Pi 5 (16 GB) en la pantalla de ingreso, sin monitor: `lord-server` con **36 MB de RSS** y 0,6 % de CPU (`docs/RASPBERRY.md`).
- Cuando la máquina no tiene una placa con 3D, `lord-server` ni siquiera carga Mesa y se queda en unos 32 MB de RSS (`docs/GPU.md`).
- **La 0.8.9.1, medido en una PC real:** una sesión con tres monitores de 1080p, Workspaces, 7 widgets y una Terminal con Claude Code pasó de **269 a 183 MB** de memoria de `lord-server` en reposo (−32 %). El método y los datos, para que cualquiera lo repita: `docs/perf/MEMORY-HEAPTRACK.md`.
- **La 0.8.9 en la misma PC, y la Raspberry Pi 5:** con la presentación de fondos de pantalla de Workspaces encendida, `lord-server` usó **19 % de un núcleo** durante dos horas; apagada, **2 %**. En una Raspberry Pi 5 sin monitor, una hora en reposo: `lord-server` en unos **113 MB** y **6,1 %** de un núcleo, contra 116 MB y 3,4 % en la 0.8.8.9; con Workspaces, **99 MB** y **0,06 %** (0.8.9.1). Cada medición y sus datos: `docs/PERFORMANCE-0.8.9.md`.
- Desde 0.8.5 la pantalla de ingreso ya no queda en memoria detrás de tu sesión: se cierra 10 segundos después de que una sesión toma la pantalla y vuelve a arrancar en pocos milisegundos cuando bloqueás o cambiás de usuario. En una VM de VMware todo el sistema pasó de **603 a 548 MB** en uso, y bloquear la pantalla pasó de 903 ms a **141 ms**.
- En placas de video virtuales que completan cada cambio de cuadro al instante (`vmwgfx`, de VMware), 0.8.5 ajusta los cuadros a la frecuencia de la pantalla en vez de dibujar 500–580 por segundo: **59,8 cuadros por segundo** a 60 Hz, percentil 99 de 18,4 ms. El tiempo de cada arranque se muestra en Acerca de LordOS → Tiempo de inicio y se guarda para comparar versiones (`docs/RESULTS.md`).
- **De la contraseña al escritorio (#500; desde la 0.8.10.3):** la 0.8.10.1 tardaba **8,1–8,6 s** en una VM de prueba de 4 núcleos que dibuja con el procesador, contra 2,2–2,4 s en la 0.8.8.7: QuickJS buscaba las decenas de miles de variables del escritorio recorriendo una lista cada vez. Con dos índices en QuickJS tarda **1,9–2,1 s** en la misma VM, y un cambio de tema **2,6 s** en vez de 8,7 s. Ajustes → Sesión muestra cuánto tardó el escritorio de tu propia sesión y qué se abre al iniciar sesión.
- **En la 0.8.6, medido en compilaciones previas:** en una Raspberry Pi 5 con un monitor de 1920×1080, la prueba de escritorio de LordBench mueve una ventana con un cuadrado que gira adentro a **59,8–60 cuadros por segundo** (53–58 antes del trabajo sobre el cuadro de una ventana que se arrastra, que deja cada píxel igual), y a unos 31 (30,5–31,1) mientras todos los núcleos están ocupados con una carga de baja prioridad (24–25 antes; `docs/BENCHMARK.md`). Dibujar la ventana que se arrastra en el chip gráfico y pintar el cuadro siguiente mientras el anterior espera la pantalla también se midieron ahí y estaban apagados por defecto en la 0.8.6: lo primero era exacto pero no dio una ganancia medible, lo segundo dio 33–36 cuadros por segundo con carga pero el puntero llegó a la pantalla 17–29 ms más tarde. En la 0.8.7 lo primero cubre todo el arrastre y está encendido por defecto (ver los límites más abajo).

[[chart:memory-0891]]

Estos números salen de máquinas virtuales, de una sola placa y de la PC del mantenedor. Los reportes de 48 máquinas reales, algunos con mediciones de LordBench, están en los [reportes de hardware](https://github.com/lordbasex/LordOS/blob/main/docs/HARDWARE-REPORT.md). Son un punto de partida, no una promesa para cualquier máquina.

[[shot:2]]

## Escritorios

En la 0.8.7: varios escritorios en Flow y Classic, con una vista general de las ventanas en vivo, una tira de escritorios y arrastre de una ventana de uno a otro. Cada ventana vuelve a su escritorio después de reiniciar, y una ventana de un escritorio oculto nunca tiene el teclado, ni siquiera si pide pantalla completa desde ahí. Probado en una sesión aislada en una máquina virtual, con apps X11 en una sesión completa en otra, y la vista general en el monitor de una Raspberry Pi 5; falta comprobar un idioma de derecha a izquierda en pantalla y gestos reales de trackpad.

En la 0.8.9: un tercer estilo de escritorio, **Workspaces**. Cada actividad es un escritorio con su nombre, ícono, color, apps fijadas y una disposición por monitor, con hasta tres grupos dentro; una columna de contexto al costado abre Actividades, Apps, Archivos y el Atlas de control, el Centro de control con secciones para el mosaico, las actividades, las pantallas y la seguridad; las ventanas se acomodan en mosaico por pantalla, y Guardar disposición recuerda qué app va en qué lugar de qué monitor. Sus superficies toman uno de tres estilos de efectos, Opaco, Translúcido o Cristal, y un modo de alto contraste vuelve sólida cada superficie. Tiene su propio puntero en el color de acento, rosa de forma predeterminada, la panorámica de Cyberpunk City HD como fondo y, si querés, una presentación con una imagen distinta en cada monitor. Flow y Classic no cambian. Comprobado en sesiones de prueba sin monitor y en la propia computadora del mantenedor con versiones de prueba; todavía no en idiomas de derecha a izquierda.

## Archivos, servidores y otros discos

Todo en la 0.8.7.

- **Conectarse a un servidor.** Red lista cada computadora como una carpeta, y sus recursos se despliegan ahí mismo; iniciás sesión con usuario y contraseña o como invitado, lo que pasó contra una carpeta compartida real y un servidor de prueba. Desde la 0.8.10.3: como invitado, a una computadora que rechaza las sesiones anónimas (Windows con el uso compartido con contraseña apagado) se entra con su cuenta Guest, y las carpetas de un recurso lento ya no se muestran de solo lectura. Ir → Conectarse al servidor acepta direcciones smb, nfs, sftp, ftp, ftps y WebDAV, y todas se abren como carpetas en Archivos, con las claves SSH y los certificados comprobados antes.
- **Compartí carpetas con otras computadoras (desde la 0.8.10.5).** Ajustes → Compartir → Compartir carpetas ofrece carpetas de tu carpeta personal a la red local, con un nombre de usuario y una contraseña propia para compartir. La conexión va cifrada, solo se ven las carpetas que elegís, y se pone en pausa solo en cualquier red donde no lo activaste. Probado hasta ahora con computadoras Linux, todavía no con Windows, macOS, teléfonos ni televisores.
- **Varias tareas de copia, en varios discos (en desarrollo, no está en 0.8.10.5-beta).** Copias de seguridad va a tener una tarea para cada cosa que quieras copiar (toda tu carpeta personal, tu trabajo, tus fotos), y cada una se guarda en uno o más discos, entera o en parte, con un horario para cada disco. Las copias que ya tenés pasan a ser la primera tarea, y no se copia nada de nuevo. Si quitás una tarea o cambiás de computadora, encuentra las copias que hay en el disco y puede seguir con ellas. Los discos se copian de a uno. Todavía no se probó durante días en discos reales.
- **Copias cifradas que se abren con una llave de seguridad (en desarrollo, no está en la 0.8.10.5-beta).** Las va a abrir una contraseña, una llave de seguridad, las dos juntas o una clave de recuperación en papel. Las copias se siguen haciendo solas, sin la llave ni la contraseña; solo se piden para ver qué hay adentro y para restaurar. Las que ya tenés quedan como están, con su contraseña. En una computadora nueva, *Restaurar desde un disco…* trae todo de vuelta, y no escribe nada en ese disco. Si perdés una llave, la quitás por su nombre, y las demás siguen sirviendo sin tenerlas ahí. Todavía no se probó con una llave de seguridad de verdad.
- **Pantallas remotas.** Remote Desk, una sola app para RDP y VNC, viene con el sistema y dibuja con el motor de LordOS: sin ventana de cliente, sin sesión X11, sin toolkit. Los dos protocolos se probaron contra una máquina de prueba descartable; RDP a una sesión de escritorio real y las carpetas compartidas de RDP todavía no están verificados.
- **Discos de otros sistemas.** Disk Formats, un solo ítem de la Tienda, abre NTFS, exFAT y FAT en lectura y escritura, HFS+ con journal en solo lectura y, en amd64 como parte opcional, APFS en solo lectura. Son formatos comerciales; los controladores son software libre y sin costo. Desde la 0.8.8.9: con dos sistemas en un mismo disco, un administrador puede montar la partición del otro sistema desde Archivos o Discos, y un volumen NTFS que quedó hibernado se abre en solo lectura.
- **Tu forma de trabajar.** Elegí, reordená y ajustá las columnas de la lista, agrandá o achicá los iconos y la lista (el control deslizante de la barra de estado, Ctrl y + o −, o Ctrl y la rueda) y cada carpeta recuerda su propio tamaño, usá la Configuración propia de Archivos y abrí Terminal en la carpeta donde estás.
- **Tu barra lateral, desde la 0.8.10 (GitHub #303).** Inicio está entre los Favoritos; con clic derecho sobre un Favorito lo quitás (la Configuración de Archivos lo devuelve) y los arrastrás para ponerlos en tu orden. Ubicaciones va antes de tus cuentas en la nube, con la Papelera al final, y el menú del clic derecho de la Papelera la vacía, restaura todo o dice cuánto ocupa. Inicio, Escritorio, Documentos, Descargas, Música, Imágenes, Videos y las carpetas propias de LordOS muestran un pequeño dibujo de lo que guardan, en todas las vistas.

## Teclas, teclado en pantalla y volver a donde estabas

Todo en la 0.8.7, menos los dos puntos marcados 0.8.8.

- **Atajos por tema.** Un solo despachador corre antes que cualquier oyente de teclas, así que una tecla que toma no le llega a nadie más, y los dos temas tienen un selector de apps con íconos grandes. Sobre una app de Linux el escritorio se guarda solo una lista fija de teclas, elegida por nombre. Ajustes → Teclado lista los atajos del tema en uso.
- **Bloqueo del puntero.** Un bloqueo vale solo con el puntero sobre la ventana y el teclado en su app, y ❖Esc siempre lo libera, así que una ventana de fondo no puede esconder el puntero cuando pasa por encima.
- **Fondos en movimiento.** Bucles cortos para el escritorio y el inicio de sesión, por sección, descargados al elegirlos, con créditos de cada clip. Podés agregar tu propio video de hasta 10 segundos. Necesitan una GPU compatible y se pausan cuando nadie los ve.
- **Tu propia imagen de fondo (0.8.8).** Ajustes → Fondo de pantalla acepta un PNG o JPEG tuyo para el escritorio y la pantalla de inicio de sesión, en todos los temas. Lo convierte un proceso que corre como vos, y la pantalla de inicio de sesión recibe su propia copia en una carpeta del sistema, así que nunca lee tu carpeta personal.
- **Un selector de apps nuevo (0.8.8).** Del 1 al 9 vas directo a una app, las ventanas de la app elegida se ven en vivo en una fila, y Z o la tecla de abajo de Esc las recorre; Ajustes → Teclado elige las teclas, qué apps aparecen, el tamaño y el aspecto.
- **Teclado en pantalla.** Se abre a mano con el botón junto al reloj, para una computadora sin teclado físico, en campos de LordOS, apps de Linux, apps aisladas y en las pantallas de inicio de sesión y de bloqueo. Toma una lista cerrada de teclas, así que no puede ser un atajo, nada guarda lo que se escribe, y su panel sale negro en capturas y grabaciones. No hay registrada ninguna prueba en una pantalla táctil real.
- **Las ventanas se abren donde estaban.** Tamaño, posición, maximizada y pantalla, por app, en los dos temas, para apps de LordOS y de Linux; si una pantalla ya no está o el lugar queda fuera de la pantalla, la ventana se abre en un lugar visible. Sin probar entre dos pantallas.
- **Apagar (#500; desde la 0.8.10.3).** De la confirmación al apagado, con seis apps abiertas en una VM de prueba de 4 núcleos: **0,96 s**, contra 1,28 s en la 0.8.10.2 y 0,95 s en la 0.8.8. Con 1,2 GB en el swap comprimido: **1,03 s** en lugar de 1,85 s.
- **Restaurar la sesión.** Las apps abiertas al cerrar sesión, reiniciar o apagar vuelven con sus ventanas y su escritorio, y después de un corte de luz o un fallo LordOS pregunta primero. Se guardan solo identificadores de apps, nunca rutas de documentos. Probado en una máquina virtual, con reinicios, un apagado real y un apagado forzado.

## Nuevo en la 0.8.9

Publicado en la 0.8.9 Beta, el 18 de noviembre de 2026; el último lanzamiento es la 0.8.10.5 Beta (28 de diciembre de 2026).

- **Elegí tu escritorio.** La primera vez que una cuenta nueva inicia sesión en un sistema instalado, LordOS muestra Flow, Classic y Workspaces uno al lado del otro, en un orden al azar y sin ninguno elegido por vos, te deja probar en vivo el que elegís y te muestra dónde cambiarlo después.
- **Widgets de escritorio en todos los temas.** "Agregar widget" en el menú del fondo: un reloj (con segundero si querés), el clima de la ciudad que elegís de una lista que nunca sale de la computadora, un calendario, las baterías de tus dispositivos, una onda de sonido que sigue la música, una cámara o un canal de TV, los límites de Claude Code y más. Leen sus datos solo mientras los podés ver.
- **Baterías.** Ajustes → Batería para cualquier notebook, con el historial guardado en la computadora y una carga optimizada que un administrador puede activar; las pestañas Batería y Dispositivos de Monitor; y la carga exacta de muchos mouses y teclados Logitech. Todavía sin probar en hardware de notebook.
- **Cámaras, transmisiones y TV.** Las Transmisiones del Reproductor y el widget de Video reproducen direcciones RTSP, HLS, SRT y otras, y listas M3U, en un ayudante aislado con su propia fila en el firewall.
- **Consolas de texto.** Ctrl+Alt+F1…F12 pasan a una consola de texto y antes bloquean el escritorio; una entrada de arranque en "modo texto" y `startlordos` inician el escritorio a mano, como `startx`.
- **Un fondo por pantalla, en todos los temas,** y Cyberpunk City HD, diecisiete imágenes hechas para LordOS.
- **Ajustar ventanas a los bordes también en Flow,** con un interruptor para todos los temas, y escalas de pantalla del 75 % y el 80 % para tener más espacio en pantallas chicas.
- **Arreglos a partir de tus reportes en GitHub,** entre ellos arrastrar y soltar en apps de Linux, menús de GTK 4 que se congelaban, la pantalla completa con varios monitores, una notebook que se despertaba apenas se dormía con la tapa abierta y reiniciar LordOS con sesiones abiertas en systemd más nuevo.

Workspaces, los ajustes de batería, las escalas del 75 % y el 80 % y el arreglo de la tapa todavía no se comprobaron en monitores ni notebooks reales.

## Nuevo en la 0.8.8.8

Publicada el 12 de noviembre de 2026.

- **La Terminal trabaja sobre el `ssh` de la pestaña.** Reenvíos de puertos desde un perfil (una insignia en la pestaña, Abrir en el navegador, Copiar, Cerrar), archivos arrastrados desde Archivos sobre un panel con `ssh` que suben a la carpeta del shell remoto, ❖ + clic en un nombre de la salida de `ls` para descargarlo, y Abrir, Abrir con y Editar para un archivo del servidor en el modo Archivos, donde cada guardado vuelve al servidor. Todo por la misma conexión, sin un segundo inicio de sesión y sin ejecutar ningún programa.
- **Los campos de texto seleccionan como en cualquier escritorio,** en todas las apps de LordOS: Ctrl/⌘+A, Mayúsculas con las flechas, un arrastre con el mouse, un doble clic en una palabra, escribir sobre la selección, copiar y cortar (nunca desde un campo de contraseña).
- **Arrastrar archivos.** Lo que arrastrás desde Archivos sigue al puntero encima de todas las ventanas y muestra un + sobre una que acepta archivos; el Editor de texto abre un archivo soltado en una pestaña y una carpeta soltada como su proyecto.
- **Colores.** Una carpeta etiquetada se dibuja con el color de su etiqueta en Archivos, y un grupo de favoritos de Bases de datos tiene un color propio.
- **Listas de nombres en orden.** La grilla de Apps y todas las demás listas de nombres se ordenan igual, así que una app cuyo nombre empieza con minúscula ya no queda después de la última fila.
- **El teclado llega a todo.** Tab y Shift+Tab pasan de un control a otro en todas las apps de LordOS, con un anillo de foco que aparece solo cuando usás el teclado; Espacio y Enter presionan, las flechas mueven deslizadores y selectores, y los menús de los dos temas funcionan con las flechas, letras tipeadas y Escape. F10, o el ⌥ izquierdo solo, abre la barra de menús.
- **Los campos de contraseña** tienen un ojo para ver lo que escribiste, que se vuelve a ocultar cuando salís del campo, y te avisan cuando Bloq Mayús está activado.
- **El clic del medio pega** lo que seleccionaste, en los campos de texto propios de LordOS y en la Terminal igual que en las apps de Linux; Ajustes → Mouse y trackpad lo desactiva.
- **Las apps de Linux se integran.** Arrastrar y soltar y archivos copiados entre Archivos y las apps de Linux, los métodos de entrada de LordOS dentro de ellas, sus íconos de bandeja y sus reproductores en el Centro de control (mirá *También tus apps de Linux*). También compartir una pantalla o una ventana, los íconos SVG, las apps que toman los atajos, los atajos globales, arrastrar con apps X11 y apps X11 nítidas en HiDPI.
- **Listas, tablas y opciones con el teclado.** Las listas y tablas del SDK seleccionan con las flechas, Mayús y Ctrl y encuentran una fila mientras escribís; los desplegables, las pestañas, los botones de opción, las casillas, los popovers, los tooltips y las barras de progreso también funcionan con el teclado, y la rueda mueve los deslizadores.
- **El cursor sigue al texto como se dibuja.** En hebreo o árabe mezclados con números la selección se dibuja por tramos, las flechas se mueven en pantalla, y nunca se parte un emoji, una bandera ni una letra con sus acentos.
- **Apps web.** Instalá apps web desde la Tienda, cada una en una ventana y un proceso propios, con varias cuentas y permisos que se preguntan una vez (Ajustes → Apps web). Necesitan el paquete opcional `lordos-web`; una app cerrada puede seguir corriendo detrás de su ícono de bandeja. Siguen el modo claro u oscuro del escritorio, en vivo, salvo las páginas cuyos colores salen solo de media queries de CSS. Probado en nuestra máquina de pruebas. El catálogo de la Tienda tiene 37 apps web; por ahora una está marcada como probada en LordOS.
- **Los registros en un solo lugar.** Todos los registros de LordOS están en `/var/log/lordos`, un archivo por app, rotados, y se guarda el registro de la sesión anterior; la app Registros muestra la hora y el nivel de cada línea.
- **De tus reportes en GitHub.** Plegar una cuenta entera de Mail, Archivo → Abrir recientes en el Editor de texto, quitar desde Tienda → Instaladas cualquier app de Linux que trajo un paquete de Debian y desactivar las apps incluidas que no usás, apagar una cuenta de Nube sin perder su inicio de sesión, un Dock más chico, y una veintena de arreglos, desde las apps X11 ejecutadas como root hasta volver a unirse a una red Wi-Fi guardada.
- **Bloqueo desde logind.** `loginctl lock-sessions` y otras herramientas de administración bloquean la pantalla; solo tu contraseña la desbloquea.

Los widgets con teclado, el cursor, los atajos globales y el bloqueo de logind están construidos y probados, pero todavía no se verificaron en nuestra máquina de pruebas.

## Nuevo en la 0.8.8.7

Publicada el 9 de noviembre de 2026.

- **La Terminal muestra los archivos de un servidor.** En una pestaña conectada con `ssh`, el modo Archivos pone este equipo a la izquierda y el servidor a la derecha, por la misma conexión, sin un segundo inicio de sesión. El protocolo SFTP lo habla `lord-sftp`, un ayudante aislado que recibe descriptores abiertos y nunca una ruta, y LordOS no ejecuta ningún programa para esto. Los Ajustes de la Terminal y una nueva ventana de Perfiles se abren en ventanas propias, y el pie de Claude Code ahora funciona dentro de `screen`, `tmux` y `ssh`.
- **Duplicar conexión (desde la 0.8.10).** Clic derecho en una pestaña `ssh`, o ❖⇧T: una pestaña nueva (o un panel dividido) en el mismo servidor, con el título de la pestaña numerado, su color y su perfil. Va por la propia conexión de la pestaña, así que se abre al instante sin volver a pedir contraseña, código ni clave del host; sin conexión compartida dice "nuevo inicio de sesión". En una pestaña local, Duplicar pestaña abre un shell en la misma carpeta.
- **Bases de datos.** Una app nueva para MySQL y MariaDB, con cada conexión en su propio ayudante aislado, `lord-sql`, y su propia fila en el cortafuegos y el Monitor.
- **Botones de ventana a cualquier lado.** Ajustes → Escritorio y Dock → Botones de ventana los pone a la izquierda o a la derecha en los dos temas, y las apps de Linux que dibujan su propia barra de título los siguen.
- **Opciones de ventana (desde la 0.8.9.5; #151, #219).** Ajustes → Apariencia → Opciones de ventana: botones de ventana Normal, Grande o Muy grande, con vista previa en vivo; mover y cambiar el tamaño de una ventana desde cualquier parte con ❖ + arrastrar o Alt + arrastrar (apagado por defecto; también las apps de Linux); y las opciones de mosaico del menú de ventana a la vista u ocultas.
- **Las pantallas siguen encendidas al bloquear, cerrar sesión e iniciarla.** Cada pantalla encendida recibe un cuadro negro propio antes de que la siguiente sesión tome el monitor, en lugar de que se le quiten los búferes de la sesión de abajo de la pantalla, cosa que algunas placas rechazaban y dejaba las pantallas a oscuras.
- **El lituano está completo,** los CD y DVD se montan en solo lectura en Archivos, y las carpetas de la Nube y de red ya no congelan el escritorio.

## Nuevo en la 0.8.8.6

Publicada el 8 de noviembre de 2026.

- **Leer en voz alta.** Voz en toda app con texto, ❖Esc para la selección, un reproductor pequeño con la onda de la voz, Voz en tiempo real y una Voz personal, todo en el equipo y sin internet (mirá *Leer en voz alta* en las funciones).
- **Capturas en todas las pantallas.** ❖⇧3 guarda un archivo por pantalla y ❖⇧4 selecciona en todas a la vez, con lupa y selector de color; T copia el texto del área, que lee un ayudante aislado. Toda captura también queda en el portapapeles. Desde la 0.8.9.5, las Opciones eligen qué hace Imprimir pantalla: toda la pantalla, un área, una ventana, la barra o nada.
- **Sacudir el puntero para encontrarlo.** Unos trazos rápidos agrandan el cursor por un momento; viene activado en Ajustes → Mouse y trackpad.
- **Teclado.** Las luces de Bloq Mayús, Bloq Num y Bloq Despl siguen al teclado, y un usuario que nunca eligió una distribución escribe con la del equipo en lugar de una latinoamericana predeterminada.

## Muchas pantallas, texto nítido

El compositor maneja varias pantallas a la vez, extendidas o en espejo, y dibuja cada una con su propia escala: del 100 al 200 % en pasos de 25 %, y desde la 0.8.8.6 hasta el 300 % para paneles 4K de notebook, mientras el escritorio conserve al menos 1024 × 600 (un panel de 3840 × 2160 al 300 % es un escritorio de 1280 × 720); desde la 0.8.9 también ofrece el 75 % y el 80 % para tener más espacio en pantallas chicas. Texto, vectores e imágenes se rasterizan a la resolución real de cada pantalla, así que un panel 4K al 150 % al lado de uno 1080p al 100 % se ve nítido en los dos. Las apps de Linux reciben un `wl_output` por pantalla y el protocolo de escala fraccionaria, así que GTK 4, Qt 6 y Chromium también se ven nítidos. Desde 0.8.5, Ajustes → Pantallas numera cada pantalla, Identificar muestra ese número en grande en el propio monitor, y una pantalla arrastrada se pega borde con borde sin superponerse. El menú Ventana puede mover una ventana a otra pantalla, y el Dock puede asignar una app a una.

**Apagar una pantalla (desde la 0.8.10.5).** Ajustes → Pantallas → **Usar esta pantalla**: queda a oscuras y sus ventanas pasan a otra, como si la hubieras desenchufado. LordOS la vuelve a encender a los 15 segundos si no confirmás el cambio, y el interruptor para recuperarla está en la misma página. La última pantalla encendida no se puede apagar, y las de inicio de sesión y de bloqueo siguen usando todas. Todavía no se probó con monitores reales. (#406)

[[shot:1]]

## Límites honestos

- **Las placas NVIDIA se verificaron en solo siete máquinas.** La composición por GPU funciona en gráficos Intel reales de 2008 (una G41) y de 2010 (Ironlake) a 2019 (Whiskey Lake), Skylake, Tiger Lake, Raptor Lake de 2023, Cherry Trail, Braswell y Gemini Lake, y en ocho generaciones de AMD de TeraScale 1 (una Radeon HD 4200) a RDNA 4, dos de ellas integradas en el procesador (un Ryzen 5 5500U y una Radeon 890M), entre las 48 máquinas de los [reportes de hardware](https://github.com/lordbasex/LordOS/blob/main/docs/HARDWARE-REPORT.md). Se reportaron siete placas NVIDIA dibujando el escritorio: cuatro con el driver libre nouveau de Mesa (una GT 730 y una GTX 650 compuestas en la GPU y fluidas, una GeForce 210 fluida, y los gráficos de chipset de una GeForce 8300 compuestos en la GPU), y tres con el driver de NVIDIA: en una RTX 3060 con el driver propietario el escritorio funciona y se dibujó con la CPU (0.8.8.9), en una GTX 1070 con el driver propietario 580 se compuso en la GPU y anda fluido, y en una RTX 5070 Ti con los módulos de kernel abiertos anda fluido. nouveau de Mesa se reportó solo en esas cuatro y NVK en ninguna, y nadie reportó todavía gráficos Intel Ice Lake, Alder Lake o más nuevos que Raptor Lake (`docs/GPU.md`).
- **GPU drag, encendido por defecto en la 0.8.7, está verificado solo en V3D y SVGA3D.** En una Raspberry Pi 5, en arrastres reales, reduce a la mitad el CPU de la sesión sin carga y lleva una carga de memoria de 29 a 35 cuadros por segundo. En cualquier otra GPU solo lo protege su autoprueba, y `LORD_GPU_DRAG=0` lo apaga (`docs/GPU.md`).
- **Las pantallas múltiples se probaron con dos salidas virtuales y en una PC con una Radeon RX 580 y tres monitores** (`docs/DISPLAYS.md`), la máquina en la que el autor usa LordOS todos los días, instalado directo en el equipo desde noviembre de 2026. Esa PC trajo el tamaño del cursor por hardware y la pantalla de inicio de sesión en la pantalla principal elegida en la 0.8.8.6, y en la 0.8.8.7 el traspaso que mantiene encendidos los monitores DisplayPort al bloquear, cerrar e iniciar sesión. Además, [21 máquinas más de la comunidad](https://github.com/lordbasex/LordOS/blob/main/docs/HARDWARE-REPORT.md) (9 reportes de hardware y 12 máquinas nombradas en otros issues) cubren gráficos Intel (14) y AMD (3 más: una FirePro W6150M, una RX 7800 XT con dos monitores de 120 Hz y una RX 9060 XT), de notebooks a tablets x86; todavía nadie reportó una placa NVIDIA, y los hubs DisplayPort no se probaron.
- **La Raspberry Pi 5 solo se probó con un monitor HDMI.** Desde la 0.8.4.1 la imagen muestra la pantalla de ingreso y el escritorio en un monitor HDMI desde el primer arranque, y LordBench la midió así; dos monitores y 4K todavía no se probaron en la placa (`docs/RASPBERRY.md`).
- **En la Raspberry Pi 5 una app ocupada todavía reduce a la mitad los cuadros por segundo del escritorio:** unos 31 en vez de 60 en la prueba de escritorio de LordBench mientras todos los núcleos están ocupados. Con esa carga el chip gráfico tarda 14–16 ms por cuadro en vez de 1,5, sin bajar su frecuencia ni por temperatura; en la 0.8.7, una medición puso la causa en la memoria: 28 ms por cuadro con cuatro núcleos leyendo memoria, 1,4 ms con cuatro núcleos solo girando. Cuánto de eso puede evitar el compositor sigue abierto (`docs/GPU.md`).
- **Los fondos en movimiento copian cada cuadro en su camino a la pantalla.** En la Raspberry Pi 5, en la pantalla de inicio de sesión, a 1080p y 60 cuadros por segundo, `lord-media` usó el 41 % de un núcleo y `lord-server` el 147 %; un camino sin esa copia está planeado para una versión posterior. El decodificador por hardware de la Pi 5 maneja solo HEVC, así que los clips H.264, VP9 y AV1 no se reproducen ahí.
- **Cambiar de tema cierra y vuelve a abrir las ventanas de LordOS.** Desde la 0.8.10.2 vuelve lo que tenían sin guardar; antes se perdía, sin aviso.
- **Las apps X11 funcionan con Xwayland desde 0.8.3** y pueden verse entre sí, como en cualquier escritorio X11. Desde la 0.8.8.8 se escalan solas en HiDPI (antes eran nítidas solo al 100 %) y aceptan arrastres por XDND, las dos cosas ya construidas pero todavía sin verificar en nuestra máquina de pruebas. Los métodos de entrada de LordOS componen en las apps Wayland, no en las X11 (`docs/WAYLAND.md`).
- **La accesibilidad está mayormente por delante:** hoy hay un ajuste de "reducir movimiento", un teclado en pantalla y, desde la 0.8.8.6, leer en voz alta y Voz en tiempo real, y desde la 0.8.8.8 la navegación con el teclado con un anillo de foco; un lector de pantalla y el zoom están en la hoja de ruta, y el alto contraste existe solo en Workspaces, desde la 0.8.9.

## Leé el código

- [docs/ARCHITECTURE.md](https://github.com/lordbasex/LordOS/blob/main/docs/ARCHITECTURE.md): las capas y la política de dependencias
- [server/src/kms.c](https://github.com/lordbasex/LordOS/blob/main/server/src/kms.c): modos de pantalla con ioctls de DRM, sin libdrm
- [server/src/input.c](https://github.com/lordbasex/LordOS/blob/main/server/src/input.c): entrada por evdev
- [server/src/gpu/gpu.c](https://github.com/lordbasex/LordOS/blob/main/server/src/gpu/gpu.c): composición opcional en GPU con Mesa
- [server/src/ui/layout.c](https://github.com/lordbasex/LordOS/blob/main/server/src/ui/layout.c) y [server/src/ui/paint.c](https://github.com/lordbasex/LordOS/blob/main/server/src/ui/paint.c): layout y pintado
- [runtime/index.js](https://github.com/lordbasex/LordOS/blob/main/runtime/index.js): el renderizador de React para el motor nativo
- [server/src/wl/wl.c](https://github.com/lordbasex/LordOS/blob/main/server/src/wl/wl.c): el compositor Wayland
- [docs/GPU.md](https://github.com/lordbasex/LordOS/blob/main/docs/GPU.md), [docs/DISPLAYS.md](https://github.com/lordbasex/LordOS/blob/main/docs/DISPLAYS.md), [docs/ISO.md](https://github.com/lordbasex/LordOS/blob/main/docs/ISO.md)
