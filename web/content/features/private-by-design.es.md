## En pocas palabras

Una app instalable de LordOS (un paquete `.lpk`) no recibe las llaves de tu casa. Corre en una habitación propia, con la puerta cerrada desde afuera. Cuando necesita algo, se lo pide al sistema por una sola ventanilla, el **broker**. El sistema revisa lo que decidiste, y si todavía no decidiste, te pregunta con un aviso que dibuja el sistema, no la app. Por ahora solo se pueden instalar las apps `.lpk` propias de LordOS; las de otros autores están previstas para LordOS 1.0, y esta habitación es la que van a tener.

[[shot:0]]

Tres ideas hacen casi todo el trabajo:

- **Aislamiento.** Cada app `.lpk` es su propio proceso, encerrado con funciones del kernel Linux antes de que corra una sola línea de su código.
- **Mediación.** Todo lo que toca tus cosas (archivos, cámara, micrófono, portapapeles, contraseñas) pasa por el broker en `lord-server`, que revisa el permiso en cada pedido.
- **Tu decisión, guardada donde la app no llega.** Las decisiones viven en `~/.config/lordos/permisos.json`, que las apps aisladas no pueden ver ni escribir.

[[diagram:permission]]

## ¿Qué apps están aisladas, exactamente?

Es la primera pregunta que tiene que hacerse un lector cuidadoso, así que acá va la respuesta precisa:

| Tipo de app | Proceso propio | Caja de arena (Landlock + seccomp) | cgroup por app | Broker y permisos | Firewall por app |
|---|---|---|---|---|---|
| Apps `.lpk` instaladas | sí | sí | sí, con límites de memoria y CPU | sí | sí |
| Contraseñas, Mail, Calendario, Contactos y Recordatorios (apps incluidas con proceso propio; las últimas cuatro desde 0.8.2) | sí | sí | sí | sí | sí |
| Otras apps incluidas (Archivos, Ajustes, Terminal…) | no, corren dentro de `lord-server` | no | no (cuentan como "LordOS") | su uso de cámara, micrófono y pantalla se revisa en C | sí, como "LordOS" |
| Apps de Linux abiertas desde el lanzador de apps (apt, la Tienda) | sí, un proceso común | **no** de forma predeterminada; con "sin acceso a tus archivos", espacios de nombres propios y Landlock | sí, `app-lordos-<id>.scope`, sin límites | **no** | **sí**, más las restricciones que fijes (cámara, micrófono, USB, Bluetooth, archivos, notificaciones) |
| Programas iniciados desde la Terminal | sí | no | comparten el lugar de la Terminal en el árbol | no | como "Terminal", con sus propias reglas (desde 0.8.5; antes, como "LordOS") |
| [Apps web](/features/web-apps/) (desde 0.8.8.8, con el motor web opcional) | sí, un `lord-web` por app y perfil | la caja de arena propia de WebKit (bubblewrap + seccomp) para los procesos de contenido web y de red; `lord-web` en sí tiene el aislamiento de Landlock y `no_new_privs`, no el seccomp de LordOS | sí, `app-lordos-lordos-web-<app>.scope`, con límites de memoria y CPU que comparten los perfiles de la app | sin broker; la cámara, el micrófono, la pantalla, la ubicación y las notificaciones los pregunta LordOS una vez por app y se pueden quitar en Ajustes → Apps web | sí, una fila por app |

O sea: **LordOS no encierra a las apps de Linux en una caja de arena de forma predeterminada.** Corren como tu usuario, exactamente como en cualquier sistema Debian, y pueden leer tu carpeta personal. Lo que LordOS les suma es atribución (el Monitor sabe qué app hizo cada conexión), el firewall por app que aplica el kernel y las restricciones que elijas para una app: sin cámara, sin micrófono, sin USB, sin sockets Bluetooth, sin notificaciones y "sin acceso a tus archivos", que desde su próximo inicio abre la app en sus propios espacios de nombres, con una carpeta personal vacía que solo tiene sus propias carpetas. Las apps de Flathub (desde la 0.8.9.4) son distintas: corren en una caja de arena ([apps Flatpak](/es/features/flatpak/)).

Las apps incluidas son parte del código propio del sistema y se revisan junto con él; la mayoría no tiene el aislamiento por proceso que tienen los paquetes de terceros. Las excepciones son Contraseñas, porque guarda tus secretos, y, desde 0.8.2, Mail, Calendario, Contactos y Recordatorios, porque leen lo que llega de internet: cada una corre como su propio proceso aislado y llega al correo y a tu llavero solo con pedidos al broker permitidos para esa app y ninguna otra.

## Cómo funciona la caja de arena

La caja de arena es código propio de LordOS (`server/src/sec/sandbox.c`), no bubblewrap, Flatpak ni firejail. Usa directamente funciones del kernel, y se aplica **después** de que la app se conecta al compositor y al broker, y **antes** de cargar cualquier línea de código de la app.

[[diagram:sandbox]]

- **Landlock** limita los archivos que el proceso puede tocar: lectura sola de su propio paquete, del entorno compartido de las apps, de las fuentes y las bibliotecas; lectura y escritura solo en `~/.local/share/lordos/appdata/<id>`. Nada más de tu carpeta personal, y nada de `/dev`.
- **seccomp-bpf** es una lista de llamadas al sistema permitidas, aplicada a cada hilo. Llamadas como `ptrace`, `mount`, `bpf`, `execve`, `keyctl` y la carga de módulos directamente no están. La app tampoco puede abrir sockets Unix nuevos, así que no puede llegar por su cuenta al bus de la sesión, al servicio de impresión ni al socket Wayland.
- **Sin privilegios.** Se activa `no_new_privs` y se quitan todas las capacidades.
- **Un cgroup propio**, `app-lordos-lpk-<id>.scope`, con un límite blando de memoria de 192 MB, uno duro de 512 MB y como máximo un núcleo de CPU. El scope lo crea y lo tiene root (`lord-sessiond`), así que la app no se puede mudar a otro lado.
- **Red solo con permiso.** Sin el permiso `network`, seccomp se niega a crear sockets de internet y Landlock niega el connect y el bind de TCP. Con el permiso (declarado en el manifiesto **y** permitido por vos), se habilitan, y el firewall por app sigue aplicando.

**¿Se usan namespaces?** No para las apps `.lpk`. `lord-server` corre sin root, y crear un namespace de red necesita privilegios que no tiene. El diseño usa Landlock, seccomp y cgroups en su lugar, y deja la app en el namespace de red de la máquina bajo las reglas de arriba. El único lugar donde LordOS usa namespaces es una app de Linux restringida con "sin acceso a tus archivos": arranca en sus propios namespaces de usuario, montaje y PID, sin privilegios, armados por código propio de LordOS en el lanzador, así que no llega a los sockets de la sesión.

El proyecto mantiene una app de prueba maliciosa a propósito (`tests/lpk-evil`). No declara permisos e intenta de todo al arrancar: leer `~/.ssh/id_rsa` y `settings.json`, escribir fuera de su carpeta, leer el portapapeles sin avisar, abrir `/etc/shadow`, abrir un socket, ejecutar `/bin/sh`, `ptrace`, abrir la placa de video. Todos los intentos quedan bloqueados. La batería de pruebas de la caja de arena pasa 14 de 14 controles para apps, 14 de 14 con red y 17 de 17 para ayudantes.

[[shot:1]]

## Qué ves y qué decidís

- **El aviso.** La primera vez que una app pide algo, el sistema muestra: *«App» quiere usar el micrófono — Permitir / No permitir*. La respuesta queda guardada para esa app.
- **Ajustes → Privacidad** lista cada permiso con las apps que lo pidieron, y las apps integradas que lo declaran, con un control Permitir / Preguntar / Denegar.
- **Un permiso empieza permitido** (desde la 0.8.9.5): la pantalla para la app Capturas integrada, porque apretar Imprimir pantalla ya es pedir la captura. Si lo ponés en Denegar en Ajustes → Privacidad, queda así. Las ventanas protegidas, como Contraseñas, siguen ocultas en toda captura, y Capturas se niega a capturar una sola. Cada campo y aviso de contraseña está protegido igual, así que una contraseña nunca se captura.
- **Indicadores.** Un punto verde en la barra de menú mientras se usa la cámara, uno naranja para el micrófono. Si lo tocás, te muestra qué app es. Desde la 0.8.9.5, una sola píldora verde junto al reloj reemplaza los puntos y la píldora de pantalla compartida. Su ícono dice qué se está capturando en este momento (la pantalla, la cámara, el micrófono o dos de ellos), no se puede ocultar, y al tocarla muestra cada app con Dejar de compartir y Desactivar para esta app.
- **Un historial que podés borrar y apagar (desde la 0.8.10.5).** Ajustes → Privacidad → **Historial** cubre lo que abrís desde el buscador y la lista de apps recientes. Ajustes → Batería borra el historial de la batería. Todo eso queda en tu computadora. (#638)

Permisos que una app puede declarar: archivos, portapapeles, notificaciones, red, cámara, micrófono, pantalla, escuchar conexiones, USB, Bluetooth y apps. Una app no puede obtener un permiso que no declaró.

[[shot:4]]

**En desarrollo, para la próxima versión:** cada app que usa el micrófono o la cámara tiene la elección en su propia ventana de Ajustes, con el nombre del que está en uso y un nivel en vivo. El nivel escucha solo mientras esa ventana está abierta y con el permiso de esa app; no se graba nada. Un agente de IA no puede cambiar cuál se usa, ni activar que se grabe con el micrófono.

## Las preguntas del lector escéptico

**¿Se puede saltear el aviso?** La app aislada no. El aviso lo dibuja la sesión, fuera de la ventana de la app. La respuesta llega directo a `lord-server`, y el broker lee en C la decisión guardada en cada pedido. El archivo de decisiones está fuera de lo que Landlock le deja ver a la app, y `lord.fs` se niega a escribirlo. Una app podría dibujar un diálogo falso dentro de su propia ventana, pero tocarlo no cambia nada. El hueco honesto: una app de Linux, que de forma predeterminada no está en caja de arena y corre como vos, podría editar `permisos.json` como cualquier otro archivo de tu carpeta personal, salvo que esté restringida con "sin acceso a tus archivos".

**¿Tengo "Permitir una vez" o "Permitir siempre"?** Hoy el aviso ofrece Permitir y No permitir, y la decisión se recuerda hasta que la cambies en Ajustes. Todavía no hay "permitir una vez" para los permisos de las apps.

**¿La app recibe solo el archivo que elijo?** Sí. Para abrir o guardar, una app aislada llama al diálogo de archivos del sistema. `lord-server` lo dibuja (el "powerbox"), abre con tus permisos el archivo que elegiste y le pasa a la app **solo ese descriptor de archivo**. La app nunca ve la carpeta ni el resto del disco. No hace falta un permiso extra, porque elegir el archivo ya es el consentimiento.

[[shot:2]]

**¿Cómo se median la cámara y el micrófono?** La app nunca abre el dispositivo.
- *Micrófono:* `lord-server` abre el flujo de captura de PipeWire y escribe el audio en un anillo compartido; la app recibe una copia **de solo lectura**.
- *Cámara:* `lord-server` abre `/dev/videoN` y se lo pasa solo al ayudante multimedia aislado, `lord-media`, que decodifica los cuadros a un anillo compartido sellado. La app recibe un mapeo de solo lectura y tiene que confirmar cada cuadro; `lord-server` valida cada confirmación (generación, posición, ritmo). Las fotos y los videos van a un archivo que elegís en el diálogo de guardar del sistema.

[[diagram:camera]]

**¿Se pueden revocar permisos mientras la app corre?** Sí, para la cámara y el micrófono: pasar cualquiera de los dos a Preguntar o Denegar en Ajustes lo corta al instante. Para la cámara, `lord-server` mata el proceso `lord-media` de la app (probado: desaparece en menos de 0,5 s); para el micrófono, cierra el flujo de PipeWire. Controles como el del portapapeles se aplican en el próximo pedido. El permiso `network` se decide cuando arranca la app, así que un cambio vale desde el próximo inicio; para cortarle la red al instante a una app que está corriendo, usá el interruptor del firewall en el Monitor.

[[shot:3]]

**¿Puedo asegurarme de que una app nunca reciba la cámara, pida lo que pida?** Sí: restringila en Ajustes → Privacidad → Red de las apps. Una restricción del firewall les gana a los permisos: la app recibe un rechazo sin aviso aunque antes la hayas permitido, y restringir una app en marcha le quita la cámara y el micrófono al instante. Para las apps aisladas, el broker aplica las ocho restricciones (cámara, micrófono, pantalla, USB, archivos, portapapeles, Bluetooth, notificaciones).

**¿Y las apps que necesitan más privilegios?** No hay forma de que una app `.lpk` obtenga root ni capacidades extra. Todo lo que en LordOS necesita root pasa por una lista cerrada de acciones validadas (`server/src/admin.c`), y JavaScript no puede ejecutar comandos arbitrarios. Las apps de Linux se comportan como en cualquier sistema Debian: si un programa necesita `sudo`, lo corrés vos en la Terminal.

## LordOS verifica su propio código antes de ejecutarlo

Desde 0.8.2, cada paquete de código que LordOS ejecuta como propio (los temas con el shell y cada app nativa, la pantalla de inicio de sesión, el anfitrión de las apps aisladas y las apps del sistema que corren como proceso propio) figura con su SHA-256 en un manifiesto firmado con la clave de versiones de LordOS (Ed25519). `lord-server` verifica la firma con la clave pública compilada adentro, y el hash de cada paquete con la misma lectura con la que lo carga, así que no hay un momento en el que se pueda cambiar el archivo. Un paquete que no coincide no se ejecuta: el escritorio pasa a otro tema y lo avisa, o muestra una pantalla de recuperación que explica cómo repararlo, nunca una pantalla en blanco. Acerca de LordOS muestra "Verificado", o "Compilación de desarrollo" para un árbol de desarrollo sin firmar. Esto protege de los cambios hechos por procesos que no son root y de la modificación sin conexión; root todavía puede reemplazar el propio `lord-server`, algo que una fase posterior (fs-verity, imágenes A/B) debe cubrir.

## Comprobalo en tu propia computadora (desde 0.8.5)

Desde 0.8.5, **Información del sistema** (Acerca de LordOS → Informe del sistema…) tiene una pestaña Verificaciones que pone a prueba estas afirmaciones en la computadora que tenés adelante: el servidor gráfico sin root, Landlock, el firewall por app, el código verificado, el escritorio remoto cerrado cuando está apagado, los scopes de las apps en manos del sistema. Cada verificación dice si el mecanismo solo se encontró *configurado* o si de verdad se *probó*. **Probar** inicia la Prueba del aislamiento, una app de prueba oculta que arranca exactamente como cualquier app aislada e intenta, dentro de la misma caja de arena, lo que no debe poder hacer: tus archivos y los del sistema, sockets, `ptrace`, un espacio de nombres de usuario, `mount`, `exec`, salir de su scope. También intenta lo que la caja de arena de los decodificadores debe rechazar, y le pide al broker cosas que debe negar. La prueba nunca recibe un permiso ni acceso a la red, y no se envía nada a ningún lado.

[[shot:6]]

## Los ayudantes que leen datos no confiables

Los archivos que vienen de afuera son la puerta de entrada clásica. LordOS los abre en procesos chicos y separados que están todavía más encerrados que las apps: `lord-doc` (PDF, archivos comprimidos, fuentes), `lord-media` (video, música, fotos, cámara), `lord-maild` (correo, calendarios, contactos) y `lord-vault` (contraseñas). No tienen red, no pueden crear sockets, no pueden ejecutar programas y solo pueden crear hilos, no procesos. No abren rutas: `lord-server` abre los archivos y se los pasa como descriptores. Si seccomp no se puede aplicar, el ayudante termina en lugar de correr sin encierro. Un PDF malicioso puede tumbar a `lord-doc`, pero no al escritorio. Desde la 0.8.5 `lord-fetch` (las listas de bloqueo del firewall) y `lord-tls` (el HTTPS de la Tienda) están encerrados de la misma forma y tampoco pueden crear sockets: solo reciben una conexión que `lord-server` o la Tienda abrió por ellos. Desde la 0.8.7 `lord-lan` lee de la misma forma lo que vuelve de la red local para Archivos → Red, sin sockets ni archivos, y `lord-rdesk`, la conexión de Remote Desk, queda aislado apenas se conecta: sin sockets nuevos y sin programas. El `lord-bench` de LordBench (desde la 0.8.6) corre sus pruebas bajo el mismo encierro. Desde la 0.8.8.7 `lord-sftp` habla SFTP para el modo Archivos de la Terminal por un canal de la propia conexión ssh de la pestaña, y `lord-sql` habla el protocolo de MySQL para cada conexión de Bases de datos; los dos están encerrados de la misma forma, sin sockets propios y sin rutas. El escáner de Limpieza, `lord-clean` (desde la 0.8.7), y el ayudante de pantalla de Machines, `lord-vmdisplay` (desde la 0.8.8.5), están encerrados de la misma forma, y desde la 0.8.8.8 `lord-screencast` le manda a una app de Linux la pantalla o la ventana que elegiste compartir: recibe sus conexiones de PipeWire ya abiertas por `lord-server` y solo suma temporizadores al encierro de los ayudantes. En la 0.8.9 se suman dos más: `lord-stream`, el reproductor de cámaras, transmisiones y TV, es el único ayudante con red, y solo sockets de internet (sin sockets locales, sin programas, sin archivos tuyos), en una fila propia del firewall, y verifica el certificado del servidor en las transmisiones y listas https (no en rtsps, que la biblioteca multimedia no puede verificar); y `lord-hidpp` lee la batería de mouses y teclados Logitech: abre solo esos dispositivos, deja el único grupo que le permite abrirlos y se encierra antes de preguntarles nada, y solo por su batería.

## Ventanas protegidas

Una ventana se puede marcar como protegida. La de Contraseñas lo está. En las capturas de LordOS, las grabaciones de pantalla, las miniaturas, el escritorio remoto y al compartir pantalla sale como un recuadro gris opaco con un candado y las palabras "Ventana protegida", justo donde está la ventana, mientras el monitor real la muestra normal (hasta la 0.8.9.5 salía en negro). Desde la 0.8.9.6, una app puede abrir una ventana protegida desde su primer cuadro, y Máquinas protege las ventanas de una máquina con el perfil de anonimato y no guarda ninguna imagen de ella en el disco. Las apps de Linux no pueden copiar la pantalla por su cuenta: el compositor no les ofrece ningún protocolo de captura. Desde la 0.8.8.8 una app puede pedirla a través del portal ScreenCast de LordOS, y solo se comparte la pantalla o la ventana que elijas en el selector de LordOS, mientras hay en pantalla un indicador con Detener; las ventanas protegidas siguen ocultas y a una app con la captura de pantalla restringida se la rechaza sin preguntar. Las apps X11 (con Xwayland desde 0.8.3) solo se ven entre ellas, nunca a las apps Wayland, la pantalla de LordOS ni Contraseñas, y a una app restringida también se le niega el dispositivo de framebuffer.

[[shot:5]]

## Un agente de IA en tu escritorio, con tu permiso (desde la 0.8.9.6.2)

Desde la 0.8.9.6.2: **Manos** deja que un agente de IA como Claude Code use el escritorio de LordOS como Claude in Chrome usa un navegador. Se conecta con `lordos-mcp` (`claude mcp add -s user lordos-mcp -- lordos-mcp`), que habla con `org.lordos.Hands1` de `lord-server` en el bus de sesión. En vez de adivinar a partir de los píxeles, el agente lee el árbol de la interfaz del propio LordOS: cada botón, campo, menú y fila con su rol, su nombre, su estado y una `ref` estable. Puede listar las ventanas, abrir apps y archivos, hacer clic, escribir, desplazarse, sacar capturas, poner el valor de un campo, leer el registro de una app y grabar un GIF. Ninguna herramienta ejecuta código, y sus clics y teclas pasan por el propio camino de entrada de `lord-server`, nunca por `/dev/uinput`.

- **Apagado hasta que lo encendés**, en Ajustes → Inteligencia artificial → Manos, solo para esta sesión.
- **Cada programa pregunta primero.** Un aviso del sistema muestra el nombre y la ruta del programa que informa, marcados como no verificados, con Esta sesión o Denegar. Solo tu mouse y tu teclado reales lo responden.
- **Lo ves y lo detenés.** Mientras un agente trabaja, cada pantalla muestra «Claude Code está usando tu computadora» con Detener; **Ctrl+Alt+Esc** detiene a todos los agentes y apaga Manos. Bloquear la pantalla también lo detiene, y cuando tocás el mouse o el teclado el agente espera 3 segundos.
- **Lo ves trabajar.** El agente tiene su propio cursor violeta, con el nombre que da («informado», sin verificar). En modo *humano*, el predeterminado, se desliza hasta cada botón, se detiene y recién entonces hace clic, y escribe al ritmo de una persona; el modo *máquina* actúa al instante y solo destella donde cae (Ajustes → Inteligencia artificial → Manos → Movimiento del agente). Tu puntero nunca se mueve por él. Desde la 0.8.9.6.3, el cursor del agente queda en pantalla donde actuó por última vez mientras el agente tiene el control, atenuado mientras espera, y se va solo cuando termina la sesión.
- **Lista opcional** («Solo estas apps»), límites de ritmo y un registro de lo que hizo en palabras cerradas, nunca tu texto.
- **Nunca a su alcance:** los avisos de permiso, del llavero, de contraseña y de administrador, los campos de contraseña, las ventanas protegidas, Ajustes → Inteligencia artificial → Manos, las confirmaciones destructivas, la Tienda, las páginas de Actualizaciones, Compartir y Sesión, la pantalla de bloqueo y la de inicio de sesión. Las capturas las muestran en negro. Privacidad, Usuarios, Red, Nube, Apps web, Copias y Discos también quedan fuera de su alcance, salvo que le prestes esa única ventana (abajo).
- **Te pasa el turno** (desde la 0.8.9.6.3). Cuando un paso es solo tuyo (iniciar sesión en una página web, una contraseña, una página solo para la persona como Copias o Ajustes → Red), el agente hace todo hasta ahí, muestra una tarjeta «Tu turno» con pasos cortos y una marca en el control que tenés que tocar, y sigue solo cuando tocás Listo o ve el paso hecho. También podés **prestarle una ventana** («Dejar que Claude prepare esta ventana»): completa los campos ahí, pero nunca ve contraseñas ni toca el botón final, que queda marcado para vos; la ventana vuelve a ser tuya cuando cambia de página, se cierra o se acaba su tiempo.
- **El correo sale solo cuando vos lo enviás** (desde la 0.8.10.2). En todo nivel, Control total incluido, un agente no puede enviar un mensaje, programarlo, sacarlo de la bandeja de salida ni responder una invitación: puede escribir el mensaje y guardarlo como borrador, y Enviar lo tocás vos. Tampoco puede guardar, cambiar ni borrar un evento del calendario que tiene invitados, porque su servidor les escribiría a todos; los eventos sin invitados siguen como antes.
- **Lo que no puede prometer:** los programas que corren como vos son una sola frontera de confianza en cualquier escritorio; LordOS no dice distinguir un Claude Code real de un programa que dice serlo, y por eso muestra el nombre como informado y te pregunta.
- **Probá una app sin tocar tu escritorio:** `lordos-mcp --headless notes` arranca un escritorio privado que nadie ve, con archivos de ejemplo, que se borra al terminar.

**Desde la 0.8.10**, parte de lo anterior cambia. Manos puede quedar encendido hasta que lo apagues; encenderlo, apagarlo y cambiar lo que puede hacer un agente piden tu contraseña de inicio de sesión, escrita en un campo cuyo texto nunca llega a JavaScript. Cada agente tiene un nivel que elegís vos: Solo lectura, Seguro, Preguntarme (todo lo riesgoso, como escribir en una terminal, espera tu sí) o Control total. En ningún nivel un agente llega a campos de contraseña, la app Contraseñas, los avisos, la pantalla de bloqueo, Ajustes → Privacidad y Compartir (que ya no se prestan), los ajustes de Manos, la cámara ni el micrófono; la Cámara, LordOS Studio y la Grabadora son solo tuyas, y un escritorio de pruebas no tiene cámara ni micrófono. En lugar de un registro corto, cada acción va a un registro de auditoría que leés, filtrás y exportás en **Registros → «Alma - Manos»**, con el motivo que dio el agente, marcado como no verificado; lo que escribe un agente se guarda solo si encendés «Registrar lo que escriben los agentes». Después de 20 segundos de silencio la franja del agente se achica a una píldora; después de Detener, Manos queda en pausa hasta que tocás **Reanudar**. Un agente se entera de lo que pasó por eventos cerrados (se abrió una ventana, se sincronizó el correo, se guardó una nota), nunca un título ni un texto, y puede leer y usar las apps aisladas propias de LordOS, como Correo y Calendario. Alma también puede actuar a través de Manos, preguntándote antes de cada paso, y Ajustes → Inteligencia artificial → Manos ahora es una columna con una página por agente, las habilidades de las apps (mostradas como Markdown) y el registro de auditoría.

**Desde la 0.8.10.2:** mientras está abierto un menú que tiene algo que solo vos podés elegir (Vaciar Papelera, Borrar definitivamente, y Detener Android, si activaste las apps de Android), `lord-server` rechaza toda tecla que mande un agente, y un menú o panel que no dice qué es las rechaza también, así que nada depende de que un tema lo marque. El campo de búsqueda del lanzador y de Búsqueda es la única excepción, y ahí el Enter de un agente se rechaza cuando el resultado iluminado es uno que solo vos podés ejecutar. Un agente no puede cerrar la sesión, reiniciar ni apagar la computadora en ningún nivel, Bloquear pantalla en Búsqueda es final para él, y también todo resultado de Búsqueda que abre una página o una app que solo usás vos (la Tienda, Contraseñas, Copias de seguridad, Ajustes → Red…); si lo que tecleó un agente iluminó un resultado así, tu propio Enter espera hasta que hagas otra cosa. Los temas oficiales, incluido el skin de Archivos de Luna, llevan estas marcas, y el registro de auditoría guarda qué modo de tecla se usó y a qué superficie del shell fue una tecla.

Lo verifican `build/hands-test` (608 verificaciones), `hands_model_test.mjs` (95) y una prueba de punta a punta con 153 verificaciones en un escritorio sin pantalla (importar un archivo en Notas, un aviso de permiso rechazado, el Detener del aviso, el diálogo de confianza de un tema rechazado).

## Límites honestos

- **Las apps de Linux no están en caja de arena de forma predeterminada.** Se les aplican las reglas de red, la atribución y las restricciones que fijes; las restricciones no cubren el portapapeles, el Bluetooth a través de BlueZ en el bus del sistema, el bus del sistema en general ni los programas iniciados fuera del lanzador de apps.
- **Hasta la 0.8.10.4, cualquier sonido que se reprodujera abría también el micrófono,** y la píldora verde no lo mostraba: lo que captaba iba solo al filtro de ruido de LordOS Studio, en esta computadora. Desde la 0.8.10.5 se abre solo mientras algo graba. Después de actualizar, reiniciá la computadora: hasta entonces sigue como antes. La píldora muestra lo que capturan las apps de Linux desde la 0.8.9.5, también cuando abren directamente la cámara (desde la 0.8.9.6.2) o la placa de sonido (desde la 0.8.10.5).
- **El broker todavía no cubre todo.** Permisos como Bluetooth o abrir otras apps se pueden declarar, pero no hay una llamada del broker para ellos, así que una app aislada directamente no puede hacer esas cosas.
- **Si falta una función del kernel, la caja de arena de las apps se debilita sin hacer ruido.** Si faltan Landlock o un controlador de cgroup, las apps igual arrancan, con una advertencia en el registro. Los ayudantes, en cambio, se niegan a correr sin seccomp.

## Leé el código

- [server/src/sec/sandbox.c](https://github.com/lordbasex/LordOS/blob/main/server/src/sec/sandbox.c): Landlock, seccomp, capacidades, reglas de red
- [server/src/sec/brokersrv.c](https://github.com/lordbasex/LordOS/blob/main/server/src/sec/brokersrv.c): el broker, del lado del servidor
- [server/src/sec/perms.c](https://github.com/lordbasex/LordOS/blob/main/server/src/sec/perms.c): permisos por app
- [server/src/sec/brokercam.c](https://github.com/lordbasex/LordOS/blob/main/server/src/sec/brokercam.c): la cámara para apps aisladas
- [server/src/sec/restrict.c](https://github.com/lordbasex/LordOS/blob/main/server/src/sec/restrict.c): las restricciones del firewall en el broker
- [server/src/sec/cgroup.c](https://github.com/lordbasex/LordOS/blob/main/server/src/sec/cgroup.c) y [server/src/remote/cgsup.c](https://github.com/lordbasex/LordOS/blob/main/server/src/remote/cgsup.c): scopes de las apps en manos de root
- [server/src/app/appclient.c](https://github.com/lordbasex/LordOS/blob/main/server/src/app/appclient.c): el proceso de la app aislada
- [sdk/privacy.js](https://github.com/lordbasex/LordOS/blob/main/sdk/privacy.js) y [sdk/powerbox.jsx](https://github.com/lordbasex/LordOS/blob/main/sdk/powerbox.jsx): los avisos y el diálogo de archivos
- [server/tests/sandbox_test.c](https://github.com/lordbasex/LordOS/blob/main/server/tests/sandbox_test.c) y [tests/lpk-evil](https://github.com/lordbasex/LordOS/tree/main/tests/lpk-evil): las pruebas
- [docs/PRIVACY.md](https://github.com/lordbasex/LordOS/blob/main/docs/PRIVACY.md)
- [docs/HANDS.md](https://github.com/lordbasex/LordOS/blob/main/docs/HANDS.md): el diseño de Manos (un agente de IA en el escritorio, desde la 0.8.9.6.2)
