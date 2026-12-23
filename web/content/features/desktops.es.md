## La versión corta

**Workspaces es nuevo en la 0.8.9, publicada el 18 de noviembre de 2026.**

LordOS no tiene un escritorio: tiene cuatro, y elegís vos. **Flow** tiene una barra de menús arriba y un Dock abajo. **Classic** pone todo en una barra de tareas con menú de inicio. **Workspaces** organiza tu trabajo por actividades, con una disposición para cada pantalla y widgets en el escritorio. **Luna** es un homenaje a los escritorios de 2001.

Los cuatro corren sobre el mismo servidor gráfico, el mismo motor de interfaz y las mismas apps. Archivos, Ajustes, Correo, la Terminal y tus apps de Linux son iguales en todos. Lo que cambia es cómo llegás a ellas, y lo podés cambiar cuando quieras, en vivo, sin cerrar sesión.

## Flow

**Desde la 0.8.0, la primera versión.** Una barra de menús arriba y un Dock abajo, con vidrio suave y esquinas redondeadas. Es el escritorio que mucha gente ya sabe usar, para que nadie tenga que aprender otra forma de trabajar solo para probar un sistema nuevo.

- **El Dock** se agranda bajo el puntero, muestra qué apps están abiertas y le da a cada app sus propias acciones. También puede ir a la izquierda o a la derecha.
- **La barra de menús** tiene los menús de la app, los ítems de estado y el reloj; el **Centro de control** junta red, sonido, brillo, No molestar y el resto.
- **El lanzador de apps** muestra todas las apps, y la Búsqueda encuentra apps, ajustes y archivos.
- **Acomodá ventanas** arrastrándolas a los bordes: media pantalla, un cuarto o la pantalla entera (en Flow desde la 0.8.9).
- **Apps de Linux: una sola barra de menús** (desde la 0.8.9.6.3, en todos los escritorios de LordOS). LibreOffice, GIMP o cualquier otra app de Linux conserva solo sus propios menús: ya no hay una segunda fila de LordOS debajo de la barra de título. Las opciones de la ventana están en su **menú de la ventana**, que se abre desde el ícono de la app en la barra de título, con clic derecho en la barra de título, con **Alt+Espacio** o desde la barra de título propia de la app (una barra de encabezado de GNOME, las pestañas de Chrome); en Flow, el nombre de la app y un solo menú Ventana en la barra de arriba. *Mostrar la fila de menús de LordOS en esta app* trae la fila de vuelta para una app que la necesite.
- **Opciones de la barra de menús y del Dock** (desde la 0.8.10). Ajustes → Escritorio y Dock: la opacidad de la barra, qué ítems muestra y en qué orden (los indicadores de privacidad, el Centro de control y el reloj siempre quedan), y las ventanas minimizadas en una sección propia del Dock; todo apagado o sin cambios hasta que lo cambies. Con Efectos de transparencia apagado, la barra y el Dock de Flow son sólidos. Ajustes → Teclado → Atajos de apps abre una app con las teclas que elijas. En Flow también podés ocultar la barra de menús mientras una ventana está maximizada: la ventana toma su lugar y la barra vuelve cuando apoyás el puntero en el borde de arriba; el indicador de pantalla compartida pasa a la esquina y nunca desaparece. En Ajustes → Apariencia → Ajustes del estilo → Opciones de ventana, los botones de ventana suman un tamaño **Pequeño** con una barra de título de 24 px, **Altura de la barra de título** fija la altura de la barra en píxeles para cada estilo, y apoyar el puntero en el botón de maximizar abre un menú de mosaico (mitades, esquinas, tercios, arreglos, Pantalla completa).
- **Pantalla completa en su propio escritorio** (desde la 0.8.10). En Flow, Classic y Luna, una ventana de LordOS en pantalla completa (Entrar en pantalla completa en el menú Ventana, ❖⌃F, el botón de la propia app o el menú del botón de maximizar) tiene un escritorio propio justo después del que venía, con el nombre de la app. Las teclas de escritorios y el deslizamiento llegan a él, las barras se ocultan y vuelven en los bordes, los otros monitores siguen mostrando tu escritorio, y al salir de pantalla completa la ventana vuelve a donde estaba. Se desactiva en Ajustes → Escritorio y Dock → Escritorios. La pantalla completa propia de las apps de Linux (F11, un video) también tiene su escritorio. Encima, la píldora verde de captura se muestra 3 segundos cuando empieza una captura (o cuando la pantalla completa empieza con una en curso) y otra vez cuando apoyás el puntero en el borde de arriba, así un juego o un video siguen fluidos; el aviso de Manos y los pedidos de contraseña y de permiso quedan siempre arriba, y una contraseña escrita en un pedido nunca le llega a la app.
- **Siempre encima** en el menú de la ventana deja una ventana sobre las demás mientras escribís en otra (desde la 0.8.9.5, en todos los escritorios de LordOS; las apps X11 también pueden pedirlo).
- **Minimizar al hacer clic** (desde la 0.8.10.3, GitHub #427; desactivado por defecto). Ajustes → Escritorio y Dock: un clic en el icono del Dock o de la barra de tareas de la app que está al frente minimiza todas sus ventanas, y otro clic las trae de vuelta; una app que está detrás de otra sigue pasando al frente. En Flow, Classic, Luna y Cube, igual para apps de LordOS, aisladas y de Linux.
- **Alt+F4 cierra la ventana que está al frente** en todos los escritorios de LordOS (desde la 0.8.10.2; antes, solo en Classic y Luna), sea una app de LordOS, de Linux o de Android (las apps Android todavía no están disponibles). Es la tecla que muestra Cerrar en el menú de la ventana.
- **Una presentación de fondos** (desde la 0.8.10.3; antes, solo en Workspaces). Ajustes → Fondo de pantalla → *Cambiar el fondo automáticamente* recorre una categoría con un fundido lento, y la categoría puede ser **Tus imágenes**: elegí varias imágenes a la vez, o *Agregar una carpeta…* para sumar cada PNG y JPEG de una carpeta (hasta 60 imágenes), y después *Usar como presentación*.
- **Escritorios** con una Vista general, desde la 0.8.7, y un selector de apps con ❖Tab.

**Para quién es:** quien quiere ponerse a trabajar sin aprender nada nuevo.

[[shot:0]]

## Classic

**Desde la 0.8.3.** Todo en una barra abajo: el botón de inicio, la búsqueda, las apps fijadas y abiertas, una bandeja con ajustes rápidos y el reloj.

- **El menú de inicio** tiene un campo de búsqueda que busca como la búsqueda del sistema (apps, ajustes, archivos, notas, la calculadora, Ayuda), una grilla de apps fijadas que acomodás vos, las apps usadas hace poco, todas las apps de la A a la Z o por categoría (Juegos, Gráficos, Internet, Oficina…, cada una con su cantidad y que se abre ahí mismo, también con el teclado; desde la 0.8.9.5) y el botón de apagado.
- **Ajustes rápidos** junto al reloj: red, Bluetooth, No molestar, Luz nocturna, modo oscuro, volumen.
- **Una barra de tareas en cada pantalla**, activada de fábrica; el menú de inicio y los paneles se abren en la pantalla donde hiciste clic.
- **La barra de tareas** puede ir centrada o alineada al inicio, en cualquier lado de la pantalla.
- **Menús dentro de la ventana**: sin barra de menús arriba, los menús de una app van en una franja bajo su título.

**Para quién es:** quien viene de un escritorio con barra de tareas y quiere sentirse en casa.

[[shot:1]]

## Workspaces

**Nuevo en la 0.8.9.** Tu trabajo no es una pila de ventanas: es un conjunto de cosas que estás haciendo. Workspaces le da a cada una su lugar.

- **Actividades.** Hasta nueve, cada una con su nombre, ícono, color, apps fijadas y disposición de ventanas por pantalla. Unas píldoras arriba cambian entre ellas, y si dejás el puntero sobre una te muestra qué tiene antes de ir. Los grupos dentro de una actividad llegan a 36 lugares de trabajo.
- **La Context Spine**, un riel fino a la izquierda con la corona, tus actividades, apps, archivos y el Control Atlas. En pantallas más chicas se pliega a íconos.
- **Seis disposiciones por pantalla**: Libre, De a una, Dos mitades, Principal y lateral, Tres columnas y Cuadrícula. Cada monitor tiene la suya, y las ventanas minimizadas esperan en el encabezado del monitor de donde vinieron.
- **El Control Atlas**: claro u oscuro, alto contraste, el estilo de efectos (Opaco, Translúcido o Cristal), el color de acento, el fondo, la disposición y tus actividades, en un solo lugar.
- **Widgets**: 21, en seis grupos, sobre una grilla de cada pantalla. Todos leen de un mismo canal compartido, y solo mientras los ves: un widget detrás de una ventana, en una pantalla apagada o con la sesión bloqueada no lee nada.
- **Su propio estilo**: un acento rosa y los fondos de Cyberpunk City HD de fábrica, una presentación de fondos opcional y un puntero relleno con tu color de acento.
- **La barra de cada pantalla (desde la 0.8.9.6)** muestra las ventanas de la actividad en esa pantalla, abiertas y minimizadas, y un clic devuelve una a su lugar. Una ventana que abrís desde una pantalla va a esa pantalla y a esa actividad, en su lugar, aunque mientras tanto hayas cambiado. Chrome, Chromium, Brave y Edge abren en el perfil que usás en esa actividad, y Guardar como de Chrome usa el diálogo de archivos propio de LordOS.

**Para quién es:** quien trabaja con muchas ventanas, o con dos o tres monitores.

[[shot:2]]

## Luna (desde la 0.8.9.6.2)

Desde la 0.8.9.6.2: un homenaje a los escritorios de 2001, con arte dibujado por nosotros en ese estilo. Barras de título azules brillantes con la parte de arriba redondeada, un botón de inicio verde en una barra de tareas azul con inicio rápido y un botón por cada ventana, y Archivos como el explorador de esa época: botones grandes de Atrás, Adelante y Subir, una barra de dirección con Ir, y un panel de tareas con "Tareas de archivo y carpeta", "Otros sitios" y "Detalles".

También es el primer escritorio que trae un **paquete de estilo** y **apariencias de apps**: sus propios iconos, punteros blancos, unos sonidos cortos y su propio tipo de letra, y la barra de herramientas, la barra lateral, los elementos y la barra de estado de Archivos dibujados a su manera. Archivos sigue haciendo cada acción él mismo, con sus comprobaciones de siempre. En **Ajustes → Apariencia → De este estilo** podés apagar cada parte, por ejemplo para quedarte con sus marcos y usar los iconos propios de LordOS.

## Cube (desde la 0.8.10.1)

*Nuevo en la 0.8.10.1.* Cube pone tus escritorios en las caras de un prisma de vidrio con una pecera tropical viva adentro. No tiene fondo de pantalla: el fondo de tu escritorio **es** la pecera, vista desde justo delante del vidrio, con los peces nadando en vivo; ❖⇧↑ gira el cubo libremente y ❖⌃← / → lo gira al escritorio siguiente. Su propio shell son tres píldoras de vidrio flotantes y un lanzador de arrecife. Los peces son el Animated Cute Fish Pack de Quaternius (CC0), dibujados por el propio código de LordOS en la placa de video. La pecera se pausa cuando no se ve (una ventana maximizada o en pantalla completa, la pantalla bloqueada), baja el ritmo con batería, y sin placa de video se muestra una imagen fija de la pecera. Los estilos de la comunidad también pueden usar el cubo y traer sus propios peces, que LordOS lee solo en un ayudante aislado.

## Celeste (un estilo de la comunidad desde la 0.8.9.6.3)

*Desde la 0.8.9.6.3.* Celeste lo hizo el usuario de Reddit u/ExcuseOutside4981, inspirado en Caelestia Shell, y lo adaptó nuestro equipo para LordOS; vino con LordOS de la 0.8.9.5 a la 0.8.9.6.2, y por error figuraba como nuestro. Ahora está en [LordOS-themes-community](https://github.com/lordbasex/LordOS-themes-community) con el nombre de su autor, y se instala desde su .zip con **Ajustes → Apariencia → Instalar desde un archivo…** Como estilo de la comunidad corre con una API restringida: muestra Bluetooth, sonido, brillo, batería, lo que suena y tus notificaciones, y sus botones abren Ajustes para cambiarlos; no tiene ícono de Wi-Fi. Si usabas Celeste, la actualización te deja en Flow con tu fondo y el resto de tus ajustes, y una notificación te dice dónde está Celeste.

Dibuja un marco alrededor de cada pantalla con una barra en su lado grueso y cajones que salen de sus bordes: el panel, el lanzador, el menú de sesión y una barra lateral con tus notificaciones, en cinco esquemas de color y cuatro superficies.

## Nombres propios, y su propio repositorio (desde la 0.8.9.6.2)

Desde la 0.8.9.6.2, los escritorios sacaron "Lord" de sus nombres: Lord Flow, Lord Classic, Lord Workspaces y Lord Celeste ahora son **Flow**, **Classic**, **Workspaces** y **Celeste**, en todos los idiomas. Para vos no cambia nada: LordOS conserva tu elección, porque siempre se guardó con un id que no cambió. Cada escritorio ahora nombra a su autor en Ajustes → Apariencia (los nuestros: Federico Pereira, IPERFEX).

Los escritorios oficiales (Flow, Classic, Workspaces y Luna) ahora se desarrollan en su propio repositorio, **LordOS-themes-official** (LordOS-themes hasta el 28 de noviembre de 2026), como los fondos de pantalla: una carpeta por escritorio con su código, capturas, un README, su licencia y su procedencia, y un catálogo con el SHA-256 de cada archivo. LordOS se construye desde una copia verificada de una versión fijada, así que compilar LordOS sigue sin necesitar red, y cada archivo tiene que coincidir con el catálogo antes de copiarse. Para hacer el tuyo, empezá con [lordos-theme-kit](https://github.com/lordbasex/lordos-theme-kit).

## Íconos en el escritorio (desde la 0.8.10)

Desde la 0.8.10 (GitHub #307). Los archivos y carpetas de tu carpeta Escritorio aparecen como íconos en el escritorio de todos los estilos, y los manejás como en Archivos: seleccionar, arrastrar un rectángulo de selección, renombrar con Enter o F2, abrir, copiar y pegar, mandar a la Papelera, y arrastrarlos hacia y desde Archivos, apps de LordOS y apps de Linux. Inicio, la Papelera, tus discos y los lugares de red pueden sumarse, cada uno con su interruptor. Es opcional: **Ajustes → Escritorio y Dock → Íconos del escritorio → Mostrar íconos en el escritorio** los enciende o apaga para el estilo que usás. Empiezan encendidos en Flow, Classic y Luna, y apagados en Workspaces. Nada de la carpeta Escritorio se ejecuta nunca: un programa o un script que quede ahí solo se muestra en Archivos, y un acceso directo dejado por otro sistema solo abre la app instalada con el mismo nombre.

*Desde la 0.8.10.3 (GitHub #410):* Inicio, la Papelera (vacía o llena) y cada tipo de disco tienen su propio ícono, dibujado para LordOS: interno, externo, memoria USB, tarjeta de memoria, CD o DVD y lugar de red. Un disco con un sistema que LordOS reconoce por sus particiones lleva una marca pequeña y el nombre del sistema, como “Main (Windows)”. Los discos externos y los internos tienen un interruptor cada uno.

## Cómo cambiar

Andá a **Ajustes → Apariencia → Estilo del escritorio** y elegí otro. El cambio es inmediato, sin cerrar sesión: tus ventanas abiertas vuelven, cada una en su escritorio, y tus ajustes se quedan. *Desde la 0.8.10.2:* el trabajo sin guardar también viene, y también cuando cambiás el idioma. Las pestañas del Editor de texto vuelven con el texto que no habías guardado, todavía marcadas sin guardar; las anotaciones y los valores de formulario de un PDF, una foto en edición, un borrador de Correo y un contacto o evento en edición vuelven como estaban. Si una app tiene cambios que no se pueden llevar (una consulta de Bases de datos sin ejecutar o cambios que esperan Aplicar), Ajustes lista esas apps y pregunta antes de cambiar. El Visor de PDF y Fotos además preguntan antes de cerrar una ventana con trabajo sin guardar.

Algunas cosas son de cada escritorio. Workspaces arranca con un acento rosa; Flow y Classic mantienen el azul. Desde la 0.8.9.6.3, cada escritorio tiene además su propio fondo mientras no elijas uno: Alma Celestial en Flow, Royal Waves en Classic, el panorama de Cyberpunk City HD en Workspaces y Paper hills en Luna (una imagen del catálogo; Luna trae una copia en 1080p hasta que Ajustes → Fondo de pantalla descarga la del catálogo). Cuando elegís vos un acento o un fondo, queda tuyo en todos los escritorios. Los widgets de escritorio funcionan en todos desde la 0.8.9.

## El primer inicio

En una instalación nueva, la primera vez que entra una cuenta nueva, LordOS te pregunta qué escritorio querés:

1. **Elegí tu escritorio.** Tres tarjetas iguales, cada una con una imagen real. Aparecen en un orden al azar cada vez, ninguna viene elegida y ninguna está marcada como recomendada.
2. **Miralo en vivo.** El escritorio que elegiste se aplica de verdad. Un recuadro chico te deja cambiar entre los tres, en vivo, hasta que uno te cierre.
3. **Cambialo cuando quieras.** Una imagen de Ajustes → Apariencia te muestra dónde cambiarlo después.

Nunca aparece en el sistema live, en la pantalla de inicio de sesión ni a quien ya usó LordOS.

## Por qué podemos tener muchos

En LordOS, un escritorio es un tema sobre un motor. El servidor gráfico, el compositor y el motor de interfaz son de LordOS, escritos para él, y un tema es todo el escritorio encima: las barras, los paneles, los menús y cada marco de ventana, escritos en React y dibujados por ese motor. Por eso Workspaces no necesitó un fork del sistema, un toolkit nuevo ni una cadena de plugins, y por eso se cambia en vivo.

En otros escritorios, como GNOME o KDE, un escritorio que funcione como Workspaces significaría apilar extensiones: una para acomodar ventanas en mosaico, otra para espacios de trabajo por monitor, una tercera para una barra de tareas en cada pantalla, cada una con su propio calendario de versiones. Acá es el escritorio mismo.

Por eso también van a venir más. Si tenés una idea para el próximo, [contanos en GitHub](https://github.com/lordbasex/LordOS/issues/new?template=feature_request.yml).

## Límites honestos

- **Workspaces** se comprobó con pruebas de escena en tres pantallas y capturas sin pantalla. En monitores reales y por GPU solo corrió en la computadora del mantenedor, con versiones de prueba, y todavía no se comprobó en un idioma de derecha a izquierda.
- **Todavía no está en Workspaces:** miniaturas en vivo de las actividades ocultas (la Vista general muestra marcos con el ícono de cada app), vidrio esmerilado real sobre apps de Linux por GPU, y una actividad distinta en cada monitor.
- **La presentación de fondos** se comprobó solo en pantallas de prueba, no en monitores reales ni por GPU.
- **El selector del primer inicio** tiene pruebas automáticas en los tres escritorios, pero todavía no se vio en un primer inicio real.
- **Un tema que hagas vos** por ahora solo corre en una versión de desarrollo de LordOS: una versión publicada solo carga código que está en el manifiesto firmado de LordOS.
- **Luna** y las apariencias de apps se comprobaron con pruebas automáticas y capturas sin pantalla, en claro y oscuro; todavía no en una sesión real. Todas las apps nativas que corren en el proceso del escritorio admiten apariencias; Mail y Calendario, que corren como procesos aislados, solo toman los colores.
