## En pocas palabras

LordOS trae cuatro apps nativas para tu información personal: **Mail**, **Calendario**, **Contactos** y **Recordatorios**. Son apps comunes de LordOS, dibujadas por el mismo motor que el resto del escritorio. Lo inusual es dónde se hace el trabajo riesgoso: cada protocolo de red y cada lector de datos que vienen de afuera corre en un único proceso ayudante encerrado, **`lord-maild`**, que ni siquiera tiene permitido abrir una conexión de red por su cuenta.

[[shot:0]]

El correo es la forma más común de atacar una computadora. Un mensaje es un documento de un desconocido: HTML, imágenes, adjuntos, invitaciones. Por eso LordOS lo trata como un paquete que se abre en una habitación sellada. Si algo adentro es malicioso y toma la habitación, igual no puede llamar afuera, no puede ejecutar nada y no puede llegar a tus archivos.

[[diagram:mail]]

## Qué tenés

- **Mail:** tres paneles, bandeja de entrada unificada, conversaciones, marcas y seis categorías de color que también ven otros clientes, firmas, borradores guardados en el servidor, "enviar más tarde", adjuntos que se abren con tus apps predeterminadas y notificaciones de correo nuevo. Escribís en texto enriquecido, markdown o texto plano.
- **Una nueva ventana de Correo, desde la 0.8.10** (etapa 1 de la hoja de ruta de Correo): una disposición de escritorio clásica con la apariencia propia de LordOS. Buscador en la franja de título, barra de comandos, carpetas de Todas las cuentas, cada cuenta con su nombre y su color, Prioritarios y Otros en la bandeja, secciones por fecha, conversaciones fijadas, marcas con fecha de vencimiento, el panel de lectura al costado, abajo o apagado, **Mi día** con los eventos y tareas de hoy y de mañana, Calendario, Contactos y Tareas dentro de la ventana de Correo, **perfiles** de cuentas con sus propios avisos y una ventana de Ajustes.
- **Escribir y enviar, desde la 0.8.10** (etapa 2 de la hoja de ruta de Correo): texto enriquecido editado en el lugar y sin marcas (fuentes, tamaños, colores, listas, enlaces, imágenes), «De» con la etiqueta y el color de cada cuenta, varias firmas por cuenta con logo y tarjeta de contacto, plantillas, autocorrección con tus propios reemplazos, **deshacer envío**, **programar el envío** con zona horaria y una carpeta Programados (sale al siguiente arranque si la computadora estaba apagada), y **seguimientos** que te avisan o reenvían cuando nadie responde, también con Correo cerrado.
- **Avisos de estafa, desde la 0.8.10** (etapa 3 de la hoja de ruta de Correo): cada mensaje se revisa con reglas fijas en tu computadora: el nombre de una marca desde un dominio que no es suyo, dominios parecidos, SPF, DKIM o DMARC fallidos según tu propio proveedor, respuestas que van a un buzón gratuito, adjuntos riesgosos, urgencia con un pedido de datos o dinero. Un aviso dice por qué; los enlaces y adjuntos quedan bloqueados hasta que elijas *Mostrar igual*, o lo movés a correo no deseado y bloqueás al remitente. Los remitentes que pasan todas las pruebas llevan la insignia *Verificado*.
- **Alma en Correo, desde la 0.8.10** (etapa 4 de la hoja de ruta de Correo): solo en tu computadora, Alma resume un mensaje, una conversación o la bandeja de hoy, te muestra en tu idioma un correo escrito en otro, sugiere respuestas y responde cada pregunta, y te deja responder en el idioma del remitente después de ver la traducción y cómo se lee de vuelta. Preguntale a Alma responde preguntas sobre tu correo desde el índice local (“¿cuánto pagué de luz este año?”) y recibe órdenes como “archivá los boletines de más de 7 días”: siempre pregunta antes, nunca envía ni borra nada para siempre, y todo se puede deshacer.
- **Cuentas de Microsoft completas, desde la 0.8.10** (etapa 5 de la hoja de ruta de Correo): una cuenta de Outlook.com o Microsoft 365 sincroniza en los dos sentidos sus calendarios, contactos y listas de To Do, configura desde Correo sus respuestas automáticas y sus reglas del servidor, y le entrega al servidor el “enviar más tarde”, así el mensaje sale a su hora con la computadora apagada.
- **Reglas, respuestas automáticas y desuscribirse con un clic, desde la 0.8.10** (etapa 6 de la hoja de ruta de Correo): las reglas ordenan el correo nuevo al llegar (o cuando tocás Ejecutar ahora), y podés probar una con los últimos 30 días o escribirla con palabras (“el correo de facturas@luz.com va a la carpeta Facturas”). Las cuentas IMAP envían tus propias respuestas automáticas mientras no estás, nunca a listas de correo ni a direcciones no-reply. Desuscribite de una lista con un clic y mirá en Cuidado de la bandeja las listas que nunca abrís. El modo concentración deja avisar solo al correo Prioritario, siempre o con horario.
- **Dictar, desde la 0.8.10**: en un mensaje nuevo, tocás Dictar, hablás y tocás Detener; lo que dijiste queda escrito donde está el cursor, con Whisper en tu computadora, sin internet. Correo recibe el texto, nunca el audio. El modelo Whisper se descarga en Ajustes → Inteligencia artificial → Oído. Leer en voz alta lee un mensaje con la voz de LordOS.
- **Una cinta de redacción, etiquetas y paneles, desde la 0.8.10**: una barra de una línea o una cinta clásica con tablas, subíndice y superíndice, copiar formato, emoji, elementos rápidos, imágenes con texto alternativo, un lienzo de dibujo, Comprobar accesibilidad, combinación de correspondencia y opciones de importancia y de confirmación de lectura o de entrega (Correo nunca contesta solo una confirmación de lectura). Fijá mensajes y ponéles hasta 38 etiquetas con color e ícono; Alma puede etiquetar el correo nuevo si lo encendés, y Estafa sale solo de las verificaciones propias de Correo, nunca del modelo. El panel de carpetas y la lista se redimensionan y se ocultan, y un segundo diseño muestra la lista en columnas. Los borradores nunca pierden texto: una copia sellada en tu computadora un momento después de que dejás de escribir, después la del servidor, y un guardado que falla dice por qué. Una respuesta conserva el aspecto del original, rearmado desde la copia segura que hace Correo. Correo tiene su propia apariencia Clara, Oscura o del Sistema.
- **Calendario:** vistas de día, semana y mes, varios calendarios con colores, locales o sincronizados por CalDAV, eventos que se repiten y alarmas.
- **Invitaciones** que llegan por correo: Aceptar, Quizás o Rechazar. El evento va al Calendario y la respuesta le llega al organizador.
- **Recordatorios:** listas, fechas de vencimiento, prioridades, banderas y las vistas Hoy / Programados / Todos / Con bandera / Completados, sincronizados por CalDAV.
- **Contactos:** locales o sincronizados por CardDAV, con grupos y fotos. Mail autocompleta a partir de ellos.
- **Cuentas de calendarios y contactos desde las mismas apps** (desde la 0.8.8.4): *Agregar cuenta…* en Calendario y Contactos agrega cualquier servidor CalDAV/CardDAV (los contactos pueden estar en su propia dirección), o usa un ajuste incluido para un proveedor grande cuyos calendarios y contactos piden una contraseña específica de app. Si el mismo evento o contacto también cambió en otro dispositivo, gana la versión del servidor y la tuya se guarda en esta computadora, con una notificación que dice dónde.
- **Las alarmas suenan con las apps cerradas,** porque el ayudante sigue corriendo durante toda la sesión.
- **Cualquier cuenta IMAP y SMTP** funciona. Para algunos proveedores muy usados, la configuración de servidores se completa desde una tabla incluida, sin consultar nada en línea.

[[shot:7]]

[[shot:5]]

[[shot:6]]

## Cómo funciona

1. **El ayudante arranca encerrado.** `lord-server` lanza `lord-maild` desde una ruta fija, sin argumentos y con un entorno mínimo. Antes de leer nada de la red, carga las autoridades certificantes del sistema y se encierra con la misma caja de arena para ayudantes que los otros decodificadores de LordOS: escritura solo en su carpeta de caché, sin `socket`, `connect`, `bind`, `execve` ni `fork`, solo hilos, sin capacidades, con su propio cgroup.
2. **Pide cada conexión.** Para llegar a un servidor le manda a `lord-server` un pedido: host y puerto. `lord-server` compara ese destino con tu archivo de cuentas, y recién entonces se conecta y le devuelve el socket conectado. Los destinos permitidos son exactamente los servidores IMAP, SMTP y de calendario/contactos de tus cuentas, más otros hosts del mismo dominio en el puerto 443 cuando un servidor de calendario redirige durante el descubrimiento.
3. **TLS se verifica como corresponde.** Cada conexión se verifica contra el almacén de certificados del sistema y el nombre del servidor. Un certificado que no verifica nunca se acepta en silencio: Mail muestra el problema y su huella, y solo si tocás *Confiar en este certificado* se recuerda exactamente ese certificado para esa cuenta.
4. **El HTML se traduce, no se ejecuta.** Mail no usa ningún motor web (WebKit corre solo en `lord-web`, el proceso aparte de las apps web opcionales), y no lo necesita. El sanitizador propio de LordOS convierte el HTML de un mensaje en un árbol chico de bloques, tablas, tramos de texto, imágenes y enlaces, y Mail lo dibuja con vistas nativas. Se descartan scripts, estilos, frames, formularios, SVG, multimedia, manejadores de eventos y los trucos de "preencabezado" oculto.

## Qué ves y qué decidís

- **Las imágenes remotas están bloqueadas** hasta que tocás *Cargar imágenes* para ese mensaje o *Siempre de este remitente*. Incluso así, `lord-server` permite solo esos hosts de imágenes, en los puertos 80 y 443, por diez minutos, y rechaza cualquier dirección que no sea pública (red local, loopback, metadatos de la nube y similares), verificada sobre la dirección a la que de verdad se conecta. Los píxeles de rastreo se cuentan y nunca se muestran.
- **Los enlaces engañosos se marcan** en rojo con una advertencia cuando el texto visible parece una dirección pero apunta a otro lado, o usa trucos como una dirección IP, `user@` o caracteres parecidos. Al tocarlo se muestra el destino real. Mail nunca abre un navegador por su cuenta; podés copiar la dirección.
- **Rastreo quitado de los enlaces** (desde la 0.8.10): se quitan `utm_` y otros parámetros de rastreo y se desenvuelven los redirectores conocidos, así la dirección que copiás es adonde va de verdad el enlace. No se descarga nada para hacerlo.
- **Las apps mismas están aisladas.** Desde 0.8.2, Mail, Calendario, Contactos y Recordatorios corren cada una como su propio proceso aislado, igual que una app `.lpk` instalada, y llegan al correo y al llavero solo con pedidos al broker permitidos para estas cuatro apps y ninguna otra. Desde 0.8.5, las conexiones a tus servidores de correo también salen de un proceso propio, así que tienen su propia fila y sus propias reglas en Monitor → Red.
- **Las contraseñas nunca tocan un archivo.** Mail guarda las contraseñas de las cuentas en el llavero del sistema (ver Contraseñas) y se las pasa a `lord-maild` solo en memoria. Desde la 0.8.8.6, cuando el llavero sigue bloqueado al arrancar (con inicio de sesión automático, o después de cambiar la contraseña de inicio de sesión fuera de LordOS), las cuentas esperan, el aviso del llavero aparece una vez, y cada cuenta en espera recibe su contraseña apenas se abre el llavero, en lugar de que Mail la pida otra vez en cada arranque; cuando una contraseña no se puede guardar, Mail dice por qué. El archivo de cuentas guarda servidores, nombres de usuario, firmas y huellas de certificados de confianza, y el código se niega a escribir una contraseña ahí.
- **Un agente de IA nunca envía por vos** (en desarrollo, todavía no está en una versión; la última es la 0.8.10.1 Beta). Con Manos, un agente puede escribir un mensaje y guardarlo como borrador, pero enviar, programar, Enviar ahora en la bandeja de salida y la respuesta a una invitación se le rechazan a su entrada en todo nivel, verificado en `lord-server` sobre el pedido mismo, así que un botón, un atajo o una fila de menú encuentran la misma regla. Los eventos del calendario con invitados también son tuyos: un agente no puede guardar, cambiar, mover ni borrar uno, porque el servidor les escribiría a todos los invitados.

[[shot:1]]

[[shot:2]]

## Las preguntas del lector escéptico

**¿Y si un mensaje aprovecha un error en el lector?** Es justamente lo que el diseño supone que en algún momento va a pasar. El lector corre en `lord-maild`, que no puede crear sockets, no puede ejecutar programas y solo puede escribir en su propia caché. Los lectores se prueban a fondo: 47.467 controles en `mail-test`, con fuzzing por mutación de MIME, juegos de caracteres, el sanitizador de HTML, iCalendar, vCard, XML y las ayudas de sincronización de calendarios, más baterías aparte para la capa de red y el conector.

**¿Un ayudante tomado podría hablar con mi red local?** Solo con los servidores de tu archivo de cuentas. Los permisos para imágenes se limitan a direcciones públicas, y el control corre sobre la dirección a la que realmente se conectó, así que un truco de DNS no lo puede redirigir a tu router.

**¿Se congela el escritorio mientras se sincroniza el correo?** No. Los pedidos son asíncronos; dentro del ayudante, el trabajo de red corre en un hilo por cuenta. Medido en una VM de prueba: una carpeta de 10.000 mensajes se sincroniza en unos 2 s y se abre desde la caché local en unos 20 ms.

**¿Se puede ingresar con OAuth?** Con Microsoft, sí, desde la 0.8.9.6.3: las cuentas de Outlook.com, Hotmail y Live, y las cuentas de trabajo o de estudios de Microsoft 365 una vez que el administrador de su organización aprobó "LordOS Mail", pueden **iniciar sesión con Microsoft** en tu propio navegador predeterminado, así Mail nunca ve tu contraseña. La respuesta del inicio de sesión vuelve a un ayudante aislado muy chico, `lord-oauthcb`, que escucha solo en 127.0.0.1 durante 5 minutos como máximo; los tokens quedan en la memoria del ayudante de correo y en el llavero del sistema, nunca en el JavaScript del escritorio, y Mail los usa para IMAP y SMTP (XOAUTH2). Si tu organización desactivó IMAP o SMTP para tu buzón, Mail te lo dice. Se probó el 29 de noviembre de 2026 con dos cuentas personales de Microsoft; una cuenta de trabajo o de estudios no se probó. Gmail sigue necesitando un ID de cliente registrado, así que usa contraseñas de aplicación. Desde la 0.8.9.6.3, Agregar cuenta muestra los pasos para crearla en Gmail, Yahoo y los otros proveedores incluidos apenas escribís la dirección, con un botón **Abrir página** a cada página, y saca los espacios de una contraseña de aplicación de Gmail pegada. Un proveedor grande permite sus calendarios y contactos solo con OAuth: Agregar cuenta lo muestra como "todavía no disponible" en lugar de pedir una contraseña.

[[shot:3]]

[[shot:4]]

## Límites honestos

- **No se probaron cuentas de proveedores reales.** La VM de prueba usó servidores IMAP, SMTP y CalDAV/CardDAV locales con una autoridad certificante de prueba. La configuración incluida de los proveedores sale de los valores que publican ellos; el ajuste de calendarios y contactos se probó contra un servidor Radicale local y con respuestas de prueba con la forma de las del proveedor.
- **Todavía no:** editar una sola repetición de un evento que se repite, crear calendarios o libretas de direcciones en el servidor, juegos de caracteres CJK multibyte e IMAP QRESYNC.
- **Iniciar sesión con Microsoft** (desde la 0.8.9.6.3) se probó solo con cuentas personales, no con una de trabajo o de estudios; el ingreso con OAuth de Gmail espera un ID de cliente registrado.

## Leé el código

- [server/src/mail/maild.c](https://github.com/lordbasex/LordOS/blob/main/server/src/mail/maild.c): el ayudante `lord-maild` y su caja de arena
- [server/src/mail/mailc.c](https://github.com/lordbasex/LordOS/blob/main/server/src/mail/mailc.c): el conector en `lord-server` que decide qué destinos se permiten
- [server/src/mail/html.c](https://github.com/lordbasex/LordOS/blob/main/server/src/mail/html.c): el sanitizador de HTML
- [server/src/ui/js_mail.c](https://github.com/lordbasex/LordOS/blob/main/server/src/ui/js_mail.c): `lord.mail`, la API de la sesión
- [apps/mail](https://github.com/lordbasex/LordOS/tree/main/apps/mail), [apps/calendar](https://github.com/lordbasex/LordOS/tree/main/apps/calendar), [apps/contacts](https://github.com/lordbasex/LordOS/tree/main/apps/contacts), [apps/reminders](https://github.com/lordbasex/LordOS/tree/main/apps/reminders)
- [server/tests/mail_test.c](https://github.com/lordbasex/LordOS/blob/main/server/tests/mail_test.c): las pruebas de los lectores y el sanitizador
- [docs/MAIL.md](https://github.com/lordbasex/LordOS/blob/main/docs/MAIL.md)
- **Firmar y cifrar (desde la 0.8.10):** OpenPGP y S/MIME. Tus claves están en Contraseñas → Sistema → Claves de correo y solo un helper aislado las usa; al redactar ves Firmado y Cifrado, un candado en cada destinatario con clave, y el correo cifrado lleva la línea de LordOS adentro y oculta el asunto afuera.
