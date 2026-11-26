# Lumo, la inteligencia de LordOS: arquitectura y plan por etapas

Versión en inglés: [lumo-en.md](lumo-en.md). Los dos archivos dicen lo mismo; se cambian juntos.

## 0. Estado y cómo usar este documento

> **Este documento es solo análisis y plan. No se está implementando nada.** Es la visión del maintainer (sus
> borradores) validada contra el código: qué está bien, qué hay que cambiar y qué tendríamos que construir para llegar.
> El código arranca solo cuando el maintainer aprueba una etapa.

- **Qué es.** El diseño único y definitivo de Lumo. Reemplaza a `docs/LUMO.md` (primera versión, 2026-11-26) y une tres
  fuentes: el borrador del maintainer del 2026-10-22 ("LordOS AI / Lumo + AutoTune"), el borrador del 2026-11-26 escrito
  con ChatGPT ("Lumo — Visión, anatomía digital y arquitectura cognitiva"; los dos borradores quedan fuera del
  repositorio) y una lectura del código del 2026-11-26 (rama `test/ws168`, que trae `feat/hands` y la línea ws167). Las
  rutas y los números de línea son de esa rama.
- **Nada de esto está hecho salvo lo que dice §2.** Todo helper, bus, acción de administrador o excepción nueva necesita
  igual la aprobación de seguridad del maintainer y una entrada en `AGENTS.md` antes del código.
- **Cada decisión está marcada:**
  - **Aprobada**: el maintainer dijo que sí (con fecha).
  - **Propuesta**: lo que recomienda este documento, esperando un sí.
  - **Abierta**: una elección del maintainer, en §10 con sus opciones.
- **Cómo se trabaja con él.** Cada etapa de §8 tiene alcance, archivos, pruebas y control de salida. Un agente arranca
  una etapa solo después de que el maintainer la aprueba junto con sus decisiones abiertas. Una etapa que cambia lo que
  dice este documento actualiza los dos archivos en el mismo commit.
- La última versión publicada es la 0.8.9.6.1. El asistente Lumo está **en desarrollo**; las piezas de §2 marcadas
  "hecho" ya se publican.

Relacionados: [AI.md](AI.md) (Ajustes → IA, el Cerebro en la placa de video, Escritura, el comando `lumo`),
[SENTINELA.md](SENTINELA.md) (la caja de arena de lord-llm), [HANDS.md](HANDS.md) (`lordos-mcp`, `org.lordos.Hands1`),
[VOICE.md](VOICE.md), [SPELLING.md](SPELLING.md), [VIRTUALIZATION.md](VIRTUALIZATION.md) (el servidor MCP propio de
Máquinas), [ROADMAP.md](ROADMAP.md).

## Contenido

1. Visión e identidad
2. Qué existe hoy, con pruebas
3. El borrador del 2026-11-26: qué se sostiene y qué cambia
4. Arquitectura objetivo
5. Modelo de seguridad: permisos guiados por tarea
6. Matriz de capacidades
7. Modelos, niveles de hardware y costos
8. Plan por etapas
9. Métricas
10. Decisiones abiertas para el maintainer
11. Apéndice: los dos borradores, sección por sección

---

## 1. Visión e identidad

Lumo es la inteligencia de todo el sistema operativo: todo lo que LordOS puede hacer, y todo lo que pueden hacer sus
apps nativas, se lo podés pedir a Lumo con tus palabras, escribiendo, hablando o mostrándole algo. Percibe el estado de
la computadora, lo explica, actúa cuando se lo pedís y te avisa cuando algo necesita atención.

**Inspiración, no imitación.** J.A.R.V.I.S. es solo un concepto: una inteligencia que vive en su entorno, nota lo que
pasa, conversa y actúa bajo las instrucciones de una persona. Lumo no toma su nombre, su aspecto, su voz ni su
personalidad. Tampoco copia a Apple Intelligence, Siri ni Copilot.

**Identidad (Propuesta).**

- **Nombre: "Lumo"**, nunca "Lumo Intelligence". La mascota es su cara (`sdk/mascot.js`, poses en
  [LORDOS-BRAND.md](LORDOS-BRAND.md)).
- **Metáfora: un organismo digital.** La interfaz puede decir Oído, Cerebro, Voz, Ojos y Manos **solo donde cada nombre
  es una pieza real de software** (§4.1). Memoria, Pulso, Nervios, Instinto y Tiempo quedan como palabras de diseño: son
  módulos, no cosas que la persona prende. Lumo no está vivo y nunca dice que siente.
- **Las frases del borrador** ("Tu computadora. Sus sentidos. Tu control.", "Percibe. Comprende. Recuerda. Actúa.
  Protege.") son candidatas para el sitio, no marca decidida.

**Lo que hace que Lumo sea de LordOS:**

- **Local.** El Oído, el Cerebro, la Voz y los Ojos funcionan en la computadora. El motor no tiene red (el espacio de
  nombres de red y Landlock de lord-llm). Un cerebro en la nube es la decisión abierta D1.
- **Privado.** Lumo ve solo lo que le entrega una herramienta, con las mismas reglas que las apps. Nunca una
  contraseña, la bóveda, el llavero ni un secreto en el portapapeles.
- **Permisos guiados por tarea.** Apagado hasta que lo prendés. Nada está prohibido como filosofía: cuando una tarea
  necesita una capacidad sensible (una terminal, un ajuste, una máquina, trabajo de administrador), Lumo la pide,
  nombrando la tarea, la capacidad y el alcance, en un pedido que solo vos podés contestar; con el permiso, Lumo lo hace.
  Cada acción se ve mientras pasa, se frena con una tecla y queda en una lista de actividad. El trabajo de administrador
  además pide tu contraseña en el diálogo del sistema (§5.7).
- **Primero herramientas nativas, después la pantalla.** Lumo llama herramientas tipadas que corren el mismo código que
  los botones de las apps. Manejar la pantalla con Manos es el plan B para lo que no tiene herramienta, como las apps
  Linux y lo que pasa dentro de una app web.
- **Los modelos son paquetes.** Se eligen según el hardware, se instalan y se sacan en Ajustes → IA, y se cambian sin
  tocar a Lumo.
- **Cobertura funcional, concedida paso a paso.** "Lumo puede hacer todo" quiere decir que cada subsistema tiene
  herramientas y que las capacidades que necesitan se piden cuando una tarea las necesita (§5, §6), no que Lumo tiene root
  o una terminal por defecto.
- **Proactivo.** Los eventos despiertan a Lumo; analiza y te avisa, con el patrón de Centinela: las reglas deciden qué
  merece un aviso, el modelo explica, y una acción corre solo después de tu OK o con un permiso dado de antemano para esa
  rutina (§4.5).

### Cómo se entra (Propuesta; las teclas son la decisión abierta D7)

| Forma | Cómo |
|---|---|
| **Escribir** | una tecla abre el **panel de Lumo** sobre el escritorio; ❖Espacio (Buscar) suma una fila "Preguntale a Lumo" |
| **Hablar** | mantener una tecla para hablar; un toque deja escuchando hasta el silencio; la palabra "Hola Lumo" llega al final (Etapa 7) |
| **Mostrar** | soltar o pegar una imagen en el panel, o elegir una zona de la pantalla con la selección de Capturas |

El panel es una superficie del propio shell, como el panel de Escritura (`sdk/writing.jsx`), nunca una app. Muestra la
conversación, lo que Lumo propone, lo que espera tu respuesta y lo que ya hizo (tres aspectos distintos), el modelo y
dónde corre, y un botón Detener. Un Lumo chiquito junto al reloj muestra si escucha, piensa, habla o actúa.

## 2. Qué existe hoy, con pruebas

Estados: **hecho** (el código corre), **parcial**, **planeado** (solo un texto en la interfaz, una entrada del catálogo
o un documento), **ausente**.

### 2.1 Los órganos

| Órgano | Estado | Qué hace el código | Pruebas |
|---|---|---|---|
| **Cerebro** | hecho, para tareas de un solo paso | `llama-server` (llama.cpp) lanzado por lord-server a través de **lord-llm** (nice 15, SCHED_BATCH, E/S en reposo, el cgroup `lordos-sentinela.scope`, espacios de nombres de usuario y de red, Landlock, seccomp), escuchando solo en un socket Unix 0600; se apaga 120 s después de su última respuesta. Motores: procesador, Vulkan, CUDA, con respaldo. Núcleos: Automático = la mitad, hasta 16. Dos modelos: Qwen3 1.7B y 4B. | `server/src/llm/engine.c:493-561` (`spawn_engine`), `server/src/llm/launcher.c`, `server/src/llm/llmjail.c`, `engine.h:21` (`LLM_IDLE_MS`), `engine.c:547,661,685`, `sdk/sentinela.js:79-101`, `sdk/llmcatalog.js:12-25` |
| Cerebro: conversación, herramientas | **ausente** | Cada pedido es un mensaje de sistema y uno de usuario con un esquema JSON fijo; `cache_prompt` está en false. Sin varios turnos, sin `tools`, sin streaming hacia el shell. | `engine.c:636-645` (`request_body`), `server/src/llm/writing.h` |
| Cerebro: quién lo usa | hecho | Centinela (`analyze`, `investigate`), ✨ IA de Escritura (Corregir, Mejorar, Más corto, Traducir), la traducción, el comando `lumo` por D-Bus `org.lordos.Writing1`. | `sdk/sentinela.js:284,330,494`, `sdk/writing.jsx:58`, `server/src/cli/lumo.c`, `server/src/ui/writebus.c` |
| **Oído** | planeado | No hay voz a texto, ni detección de voz, ni palabra de activación. `pieceReady('ear')` está fijo en false. Existe una receta de `whisper.cpp` en la Tienda, pero nada en LordOS la usa. El camino del micrófono sí existe (captura de PipeWire en lord-server, el permiso de micrófono del broker) y lo usan Grabadora y la grabación de pantalla. | `sdk/aistore.js:49,166`, `apt/recipes/whisper.cpp/build.sh`, `server/src/media/maudio.c:83` (`lmp_record`), `server/src/ui/js_media.c:741` |
| **Voz** | hecho | Kyutai Pocket TTS sobre audio.cpp en **lord-tts**, en caja de arena (no Piper): `lord.voice.speak` → `lord-say` → `lord-tts` → `pw-cat`. "Habla ▸ Iniciar locución" y ❖Esc leen la selección. | `server/src/doc/h_tts.c`, `server/src/ui/js_voice.c:67`, `server/src/tts/speak.c`, `sdk/voice.js:234`, `sdk/shortcuts.js:119` |
| **Ojos** | parcial: solo texto | OCR de Tesseract en **lord-ocr**, en caja de arena, usado por "Copiar texto" de Capturas. **Los "35 modelos de visión" de Ajustes son 35 paquetes de idioma de Tesseract.** No hay ningún modelo que entienda imágenes (ni VLM ni mmproj). Las capturas que saca Manos van al agente externo; nada local las mira. | `server/src/doc/h_ocr.c`, `sdk/media.js:135`, `sdk/aistore.js:64` (`OCR_LANGS`), `server/src/hands/mcp.c` |
| **Imagen** | planeado | Dos entradas de Real-ESRGAN, solo datos; una imagen de comparación fija. Ni ampliación ni generación. No es una de las cinco piezas. | `sdk/aistore.js:55`, `apps/settings/AI.jsx:423` |
| **Manos** | hecho, para agentes externos | `lordos-mcp` (servidor MCP por stdio, solo libc) → D-Bus de sesión `org.lordos.Hands1` → lord-server. 11 herramientas MCP; `computer` tiene 13 acciones. Permiso por conexión, aviso con Detener, Ctrl+Alt+Esc, pausa de 3 s cuando la persona toca algo, rechazos en las superficies solo-persona, límites de frecuencia y, en `feat/hands-cursor`, el cursor visible del agente con movimiento humano y de máquina. **Ningún agente de Lumo lo usa**: el único rastro es un comentario. | `server/src/cli/lordosmcp.c`, `server/src/hands/mcp.c`, `server/src/hands/hands.c`, `server/src/ui/handsbus.c`, `sdk/hands.jsx`, `sdk/handsdeny.js`, `lordosmcp.c:1` |
| **Memoria** | ausente | Ni historial, ni preferencias, ni embeddings, ni índice. Cada tarea del modelo empieza de cero. **SQLite no es dependencia** (solo la base de cookies propia de WebKit). `sdk/windowmemory.js` son posiciones de ventanas. | `engine.c:645`, `sdk/windowmemory.js` |
| **Panel de Lumo / tecla** | ausente | La mascota es una imagen fija con poses. No hay ventana de chat ni tecla para hablar. | `sdk/mascot.js:47` |

### 2.2 Ajustes → IA dice más de lo que hace el código

Son errores para arreglar en la Etapa 0, no preguntas de diseño:

1. **"Hablar con Lumo" es un botón muerto.** `canTalk` necesita el Oído, que siempre da false, así que el botón está
   siempre deshabilitado, y su `onClick` está vacío. (`sdk/aistore.js:177`, `apps/settings/AI.jsx:225`)
2. **La pieza Manos muestra ✓ siempre**, aunque Manos esté apagado. (`sdk/aistore.js:164`)
3. **El texto "próximamente" nombra el hueco equivocado.** Dice que faltan el Oído y "las Manos (el agente)". Manos
   existe; lo que falta es **el agente propio de Lumo**, un ciclo local que deja al Cerebro usar herramientas, y el
   Oído. (clave `aiStore.lumo.talkSoon` de `settings.json`)
4. **"Visión: 35 modelos"** son idiomas de OCR. Tendría que decir "35 idiomas de lectura (OCR)".
5. **Las ocho funciones "Próximamente"** (Notas, Programas, Registros, Archivos, Apps y ventanas, Máquinas, Ajustes,
   Sistema) son solo etiquetas; ninguna está conectada. Solo `hands`, `writing` y `sentinela` tienen pantalla.
   (`sdk/aistore.js:39`, `AI.jsx:943-1003`)
6. La pose de la mascota ignora el Oído, así que Lumo puede saludar aunque no pueda hablar. `AI.jsx:3-5` todavía dice
   que solo funciona Centinela.
7. Capturas usa su propia lista fija de idiomas de OCR (`apps/screenshots/ocr.js`), no los paquetes instalados en
   Ajustes.

### 2.3 Nervios, Pulso, Tiempo, Orientación, permisos

| Área | Estado | Qué existe | Pruebas |
|---|---|---|---|
| **Eventos** | parcial | Unas 30 funciones separadas de lord-server hacia JS (`__lordHw`, `__lordNet`, `__lordDisks`, `__lordBackup`, `__lordLogs`, `__lordVm`, `__lordWm`, …) despachadas desde el bucle principal. Lo más parecido a un bus es `hw_emit(kind, json)`: energía y batería, inactividad y bloqueo, Bluetooth, avisos de polkit, íconos de la bandeja, notificaciones de Linux, reproductores, cámaras conectadas o desconectadas, apps web reiniciadas. **Falta:** un evento general de USB conectado (el lector de uevents conoce DRM, energía, brillo y video), descargas terminadas (lord-web avisa por su cuenta), apps Linux que dejan de responder (solo se registran). El historial de notificaciones son 50 entradas en memoria. | `server/src/main.c:4007-4073`, `server/src/ui/js.c:1441-1783`, `server/src/hw/hw.c:34`, `sdk/hardware.jsx:880-916`, `server/src/hw/uevent.h:8`, `server/src/wl/wl.c:4179-4190`, `sdk/notify.js:27` |
| **D-Bus** | hecho | Interfaces cerradas y tipadas: Hands1, Writing1, WebApps1, los portales, Notifications, StatusNotifierWatcher. | `server/src/ui/handsbus.c`, `writebus.c`, `portal.c` |
| **Pulso** | hecho, a pedido | `mon.c` mide 4 veces por segundo solo mientras Monitor pide datos y se duerme a los 3 s; la placa de video cerca de 1 vez por segundo solo en la pestaña GPU (NVIDIA por lord-nvgpu, en caja de arena); `STATUS` de lord-fand; historial de tráfico y batería; temperatura de discos cada 30 s; la lista de procesos cada 10 s con Centinela prendido. **En reposo cuesta casi nada.** | `server/src/monitor/mon.c`, `gpustat.c`, `nvgpu.c`, `server/src/fan/fand.c`, `sdk/diskwatch.js` |
| **Instinto** | hecho, apagado por defecto | Centinela: cinco reglas fijas en JS (CPU sostenida, memoria que crece, imitar un programa del sistema, programa borrado o reemplazado, nueva entrada de inicio automático). La regla siempre decide; el modelo solo explica y puede subir una alerta, nunca bajarla; con batería no se usa; las acciones corren solo con tu clic. | `sdk/sentinela.js`, `sdk/sentinelamodel.js`, [SENTINELA.md](SENTINELA.md) |
| **Tiempo** | parcial | Tres programadores, todos dentro de la sesión: las alarmas de Reloj (una cadena de `setTimeout` que aguanta la suspensión), las alarmas de Calendario y Recordatorios que trae lord-maild, y el programador de copias de Copias de seguridad (cada hora, día o semana) en C. No hay una API general de rutinas. Con la sesión cerrada no corre nada. | `sdk/alarms.js`, `sdk/calendar.js:134`, `server/src/backup/backup.c` |
| **Orientación** | parcial | El store `windows` y `wm` (abrir, enfocar, mover, acomodar), escritorios, pantallas por conector; el `windows_context` de Manos da id, app, título, pantalla, foco y marco, pero **no el escritorio**. No hay un inventario único de dispositivos. | `sdk/windows.js:90-128`, `runtime/index.js:23-35`, `server/src/ui/js_hw.c:281` |
| **APIs tipadas de las apps** | casi ausente | `wm.open(app, {args})`, `BOP_SYS_OPEN` entre las apps aisladas de correo y agenda, los lanzadores (`lord.apps.launch*`) y un solo servicio tipado: `org.lordos.Writing1`. **No hay registro de intenciones, acciones ni capacidades.** El plugin de Claude Code publicado (`lordos-theme-kit`, otro repositorio) cubre solo temas. | `sdk/windows.js:402`, `server/src/sec/brokermail.c:276`, `server/src/ui/js_sys.c:2895` |
| **Permisos** | hecho, por app | Las operaciones cerradas del broker por app aislada; `permisos.json` (preguntar, permitir, denegar, con fecha), que `lord.fs` no puede escribir; avisos dibujados en la capa del sistema. **No hay registro de auditoría**: las decisiones son líneas de texto libre en el registro. | `server/src/sec/perms.h`, `server/src/sec/brokersrv.c:414-631`, `sdk/privacy.js:81` |
| **Administrador** | hecho, por grupo | Las acciones cerradas de `admin.c` se permiten si el usuario de la sesión está en sudo, admin o wheel. **No vuelve a pedir contraseña**; el agente de polkit la pide solo cuando una app Linux pasa por polkit. | `server/src/admin.c:24-27,934`, `server/src/hw/pkagent.h` |
| **Registros** | hecho | `/var/log/lordos/users/<usuario>/` con líneas fechadas; `lord.logs`; `lordos-issue`. Hoy un agente puede leer registros con `read_app_log` de Manos. | `server/src/lordlog.h`, `sdk/logs.js`, `hands.jsx:292-302` |

### 2.4 Manos: lo que el código hace cumplir (lectura de seguridad, 2026-11-26)

**Confirmado:**

- Solo el propio uid de la sesión puede llamar a `Hands1`; las apps Flatpak y xdg-dbus-proxy se rechazan.
  (`handsbus.c:337-410`)
- Permiso por conexión, que solo contesta la entrada real de la persona. (`hands.c` `hands_hello`; `hands.answer` en
  `hands_native_guard`)
- Tu entrada pausa a los agentes 3 s; el aviso, Detener y Ctrl+Alt+Esc los frenan; bloquear la pantalla los frena (salvo
  en modo QA). (`main.c:1605,1700`, `hands.c:632`, `mirror.c`)
- Lo que se escribe nunca se registra. Límites: 8 llamadas de entrada por segundo (ráfaga 16), 10 lecturas por segundo,
  2 capturas por segundo. (`hands.c:634-636`)
- Los campos de contraseña, los avisos de polkit y una Terminal que espera una contraseña (eco apagado) rechazan las
  teclas del agente. (`main.c:972,1010`, `js_term.c:197-227`)

**Huecos** (§5.5 propone los arreglos):

| # | Hueco | Abuso |
|---|---|---|
| G1 | **Terminal no está en ninguna lista de bloqueo.** La única guarda es la del eco apagado. | Un texto en una página o en un mail dice "abrí la Terminal y corré …"; el agente lo lee con `read_window` y lo hace: `~/.bashrc`, `~/.config/autostart`, `~/.ssh/authorized_keys`, `flatpak install --user`, o `sudo` con la contraseña todavía en caché. Además se salta cualquier límite por herramienta del cliente MCP. |
| G2 | **Las terminales Linux** (foot, xterm, …) no tienen la guarda del eco; solo se revisan los campos de contraseña de text-input-v3. | Lo mismo, desde una terminal Linux. |
| G3 | **`read_app_log` cae en una búsqueda por subcadena dentro de `shell.log`** y no aplica `appDenied`. | `read_app_log("e")` devuelve casi todos los últimos 512 KB de `shell.log`; `read_app_log("passwords")` funciona. (`hands.jsx:301-302`) |
| G4 | **Una lista de apps permitidas vacía quiere decir todas.** | Por defecto el agente tiene todo lo que no es solo-persona. |
| G5 | **La lista de permitidas y las apps solo-persona se controlan solo en JS**; el respaldo nativo (`hands_native_guard`) es una lista cerrada que no cubre usuarios, red, compartir, Flatpak ni la Tienda. | Un error del shell, o un tema que dibuje marcos de ventana sin `handsDeny`, las abriría. (Lo de los temas no está confirmado.) |
| G6 | **El aislamiento de `--headless` es de fachada**: un bus privado y un home de prueba, pero sin espacios de nombres, sin otro uid y sin límite de red; `open_path` deja entrar al `/media/` real. | Una Terminal en el escritorio de prueba lee tu home real. HANDS.md dice "no se lee ni se toca nada tuyo": el código no lo garantiza. |
| G7 | **Nada marca el texto de las ventanas, los registros o los archivos como datos no confiables** para el cliente. Las `instructions` de MCP son una línea. | La inyección de instrucciones queda toda en manos del cliente. (`lordosmcp.c:569`) |
| G8 | **La auditoría no distingue conexiones** (solo "claude", "lumo" u "other"), no cuenta las llamadas frenadas por límite, y el agente la puede leer (`read_app_log("hands")`) o editar desde la Terminal. | No hay un registro confiable de lo que hizo un agente. |
| G9 | No hay presupuesto de pasos ni de tiempo por sesión; el nombre del cliente no se verifica. | Un ciclo descontrolado solo lo frenan los límites de frecuencia y la persona. |

## 3. El borrador del 2026-11-26: qué se sostiene y qué cambia

| El borrador dice | Veredicto | Por qué, según el código |
|---|---|---|
| Lumo con identidad propia, local, privado, modular, bajo tu control | **Se sostiene** | Ya son las reglas de LordOS ([PRIVACY.md](PRIVACY.md)). |
| Nombre "Lumo", sin "Intelligence" | **Se sostiene** | §1. |
| 12 órganos y 13 componentes `lumo-*` (`lumo-core`, `lumo-brain`, `lumo-ear`, … `lumo-permissions`) | **Cambia** | LordOS no corre un proceso por idea. lord-llm, lord-tts, lord-ocr, `Hands1`, `mon.c`, Centinela y el broker ya existen. **Un orquestador más los helpers que ya hay**; los órganos son módulos (`sdk/lumo/*`), no demonios. Un solo helper nuevo: **lord-ear** (§4.1). |
| "Nervios": un bus que normaliza y reparte eventos | **Cambia** | No es un demonio nuevo: un **concentrador de eventos en el SDK** sobre las funciones que ya existen (`hw_emit`, `__lordNet`, …), más las tres fuentes que faltan (USB, descargas, apps Linux colgadas). Las reglas filtran; el Cerebro ve solo lo que una regla deja pasar (§4.5). |
| Telemetría "Pulso" | **Se sostiene, se reusa** | `mon.c`, `gpustat`, lord-fand y los historiales de batería y tráfico existen y en reposo no cuestan nada. Sin un segundo medidor. |
| "Instinto" = Centinela ampliado | **Se sostiene** | Su patrón (la regla decide, el modelo explica, puede subir pero no bajar) pasa a ser la regla de todo aviso proactivo. |
| Memoria: seis tipos, SQLite y búsqueda vectorial como opciones | **Cambia** | Alcanzan tres tipos (§4.6). Ni SQLite ni embeddings por ahora: archivos JSON chicos en una carpeta protegida, leídos enteros. Embeddings solo si una medición muestra que hacen falta. |
| Seis niveles de autonomía (Observador … Administrador supervisado) | **Cambia** | Una escalera de modos no puede decir "puede hacer notas solo pero pregunta antes de escribir en la terminal". Se reemplaza por **permisos guiados por tarea**: cada herramienta nombra las capacidades que necesita y Lumo las pide con un alcance (esta vez / esta tarea / esta sesión) (§5.3), más un solo ajuste para la persona: "¿Cuánto puede hacer Lumo solo?". |
| Control nativo primero, visual como complemento; reusar `lordos-mcp`; MCP no reemplaza la planificación ni los permisos | **Se sostiene, se concreta** | Un **registro de herramientas tipadas** con el contrato leer/actuar/verificar/deshacer (§4.3); Manos es el plan B. |
| "Funciones ejecutivas": percibir → comprender → planear → revisar permisos → actuar → verificar → contar | **Se sostiene** | §4.4, con presupuestos, cancelación y "nunca decir que salió bien antes de que el ejecutor lo confirme". |
| Sentidos: vista, oído, tacto, interocepción, propiocepción, conectividad, tiempo | **Se sostiene como lista de control** | Mapeados a fuentes reales en §6. Olfato y gusto: afuera. |
| Whisper local como Oído | **Se sostiene, se especifica** | whisper.cpp (comparte ggml con llama.cpp y audio.cpp, corre en procesador, Vulkan y CUDA, y en arm64) en un helper en caja de arena; primero "mantené para hablar", después la palabra de activación. |
| Orden: Oído → conversación → memoria → nervios → pulso → control nativo → agente → proactivo | **Cambia** | Primero la seguridad (endurecer Manos, Etapa 0), después **un flujo vertical por texto** con herramientas, porque una voz sin herramientas es un chatbot que habla y las herramientas son la parte difícil y riesgosa. El Oído va tercero (§8). |
| Seguridad transversal desde el principio; primero un flujo vertical | **Se sostiene** | Por eso la Etapa 0 es seguridad y la Etapa 1 un flujo completo por texto. |
| Prohibiciones como filosofía (listas de "nunca") | **Cambia** (maintainer, 2026-11-26) | Permisos guiados por tarea: Lumo pide lo que la tarea necesita. Solo quedan fijos los límites duros que protegen el acto de conceder (§5.2). |
| "Lista vacía = todas las apps: revisarlo" | **Hueco confirmado** | G4, decisión abierta D5. |
| "Manos activado vs. 'falta el agente'" | **Resuelto** | §2.2 punto 3: Manos existe para agentes externos; el agente propio de Lumo no. |
| "50 modelos, 10 instalados" en el catálogo | **Corregido** | 35 de los 50 son idiomas de OCR; 2 son modelos de imagen que no corren. |
| Administrador con acciones tipadas y autenticación humana en el diálogo del sistema; nunca root permanente | **Se sostiene, con un hueco** | Las acciones tipadas existen (`admin.c`); **la autenticación humana no** para las acciones propias de LordOS (solo pertenecer al grupo). §5.7. |

## 4. Arquitectura objetivo

### 4.1 Las piezas y dónde corren

```mermaid
flowchart TD
    P[Persona: teclas, voz, imágenes] --> UI[Panel de Lumo y confirmaciones<br/>capa del sistema del shell]
    UI --> O[Orquestador<br/>sdk/lumo/* en el shell]
    O -->|chat + esquemas de herramientas| E[engine.c → lord-llm → llama-server<br/>Cerebro, sin red]
    O -->|voz| EAR[lord-ear, whisper.cpp<br/>propuesto, en caja de arena]
    O -->|frases| TTS[lord-tts<br/>Voz]
    O -->|píxeles| OCR[lord-ocr<br/>Ojos]
    O --> G[Compuerta de políticas en lord-server, C<br/>capacidades, permisos y alcance, presupuesto]
    G -->|pedido de permiso| UI
    G --> R[Registro de herramientas: ejecutores tipados<br/>el mismo código del SDK que los botones]
    G --> H[Hands1: plan B por pantalla<br/>cliente tipo lumo]
    R --> A[acciones cerradas de admin.c<br/>+ diálogo de contraseña]
    N[Concentrador de eventos sobre hw_emit y las funciones js_*_event] --> RULES[Reglas, patrón de Centinela]
    RULES -->|merece aviso| O
    O -->|aviso + acción propuesta| UI
    G --> AUD[Actividad y auditoría<br/>carpeta protegida]
    O --> MEM[Memoria<br/>~/.local/share/lordos/lumo]
```

| Pieza | Dónde | Nueva o reusada | Estado |
|---|---|---|---|
| **Panel y confirmaciones** | shell, capa del sistema (z ≥ 100), como `HandsPrompt` | interfaz nueva, patrón reusado | Propuesta |
| **Orquestador** | JS del shell, `sdk/lumo/*`: estado de la conversación, armado del prompt, el ciclo de herramientas, el corte en frases para la Voz; la lógica en archivos de modelo puros con pruebas de node (como `sdk/handsmodel.js`) | nueva | Propuesta (D2) |
| **Cerebro** | `engine.c` suma un **tipo de pedido de chat**: varios turnos, los esquemas de herramientas, llamadas a herramientas restringidas por gramática, tokens en streaming, `cache_prompt` para el espacio de Lumo, cancelación | ampliada | Propuesta |
| **Compuerta de políticas** | lord-server, C (`server/src/lumo/`): las capacidades de cada herramienta, el control de argumentos, los permisos y su alcance, presupuesto, límites; el pedido de permiso lo contesta solo la entrada real (como `hands.answer`) | nueva | Propuesta |
| **Registro de herramientas** | declaraciones en C (nombre, esquema, capacidades que necesita, verificar, deshacer), ejecutores en el SDK (los caminos de código de las apps) | nueva | Propuesta |
| **Manos** | `Hands1` con el cliente tipo `lumo` (ya existe en las palabras del registro de Manos) | reusada | hecho |
| **Oído** | **lord-ear**, un helper nuevo en caja de arena: whisper.cpp y Silero VAD; modelo y audio como fds, texto de vuelta; sin archivos, red ni exec; acceso a la placa de video solo para su motor, como lord-llm | helper nuevo | Propuesta, **necesita aprobación en AGENTS.md** (D3) |
| **Voz** | lord-tts, frase por frase | reusada | hecho |
| **Ojos** | lord-ocr ahora; más adelante un modelo de visión con el mmproj de llama.cpp dentro de la misma jaula de lord-llm | reusada, ampliada | OCR hecho; VLM Propuesta |
| **Pulso** | modos de vigilancia de `mon.c`, `lord.power.*`, `gpustat`, `STATUS` de lord-fand | reusada | hecho |
| **Concentrador de eventos** | SDK: un `subscribe(kind, fn)` sobre las funciones que existen, más tres fuentes nuevas en C | ampliada | Propuesta |
| **Tiempo** | `sdk/alarms.js` generalizado en una API de rutinas (aguanta la suspensión, en la sesión) | ampliada | Propuesta |
| **Memoria** | `~/.local/share/lordos/lumo/`, sumada a `fsops_protected` | nueva | Propuesta |
| **Actividad y auditoría** | un registro por usuario, solo para agregar, de cada acción y confirmación de Lumo y de Manos, en una carpeta que `lord.fs` no puede escribir | nueva | Propuesta |

**Por qué el orquestador corre en el shell (Propuesta; D2).**

- Sus herramientas son funciones del SDK, que viven en el shell. Un proceso `lord-lumo` aparte necesitaría una superficie
  RPC nueva para llegar a ellas y duplicaría los controles del broker y de Manos.
- El shell ya es dueño de la capa del sistema, donde se tienen que dibujar los pedidos de permiso.
- El riesgo es que JS decida solo. Por eso **la compuerta está en C**: las capacidades, el pedido de permiso y la auditoría
  son de lord-server, y el orquestador no se las puede saltear, igual que las guardas nativas de Manos respaldan al
  shell.
- La alternativa, un proceso `lord-lumo` en caja de arena, aísla al orquestador de un error del shell, pero no suma
  seguridad mientras los ejecutores corran en el shell igual. Revisarlo si Lumo suma herramientas que corran fuera de la
  sesión.

**La página Ajustes → IA (Propuesta).** Tres grupos, para que la anatomía nunca esconda lo que hace el software:

- **Piezas** (los modelos que instalás): Oído, Cerebro, Voz, Ojos, e Imagen cuando corra. Cada una dice su modelo, dónde
  corre y cuánto ocupa.
- **Funciones** (lo que Lumo puede hacer): Escritura, Centinela, Manos, y después una fila por familia de herramientas a
  medida que lleguen (§6), cada una con las capacidades que pide y su interruptor.
- **Para todo**: "¿Cuánto puede hacer Lumo solo?", los permisos vigentes y permanentes (con Revocar), Memoria,
  Actividad, presupuestos.

Mientras Lumo trabaja, el panel y el Lumo chiquito junto al reloj muestran qué pieza está activa (escucha, piensa, habla,
actúa), con Detener.

### 4.2 La cascada en tiempo real (Etapa 3)

```
micrófono (PipeWire, el permiso de micrófono del broker, el punto de privacidad prendido)
  │ cuadros de 16 kHz por un pipe
lord-ear: VAD (Silero) → empieza/termina de hablar, interrupción
  │       whisper.cpp en streaming → palabras parciales, texto final
Orquestador → Cerebro (tipo chat, prompt de sistema y lista de herramientas en caché) → tokens o una herramienta
  │   ├─ herramienta → compuerta → (confirmación) → ejecutor → resultado verificado → vuelve al Cerebro
  │   └─ texto → cortado al final de cada frase
lord-tts frase por frase → parlante; la frase siguiente se arma mientras suena una
```

- **Interrupción:** mientras Lumo habla, el VAD sigue escuchando con la cancelación de eco de PipeWire; si hablás, la voz
  se corta, se cancela el resto de la respuesta y arranca un turno nuevo.
- **Las respuestas habladas son cortas** por el prompt, no recortadas por un límite de tokens (las mediciones del
  2026-10-22: `-n 200` cortaba en medio de la frase; "sé breve" las terminaba de forma natural).
- Los objetivos de latencia están en §9.

### 4.3 El contrato de las herramientas

Toda herramienta, nativa o no, declara los mismos campos (Propuesta):

| Campo | Qué es |
|---|---|
| `name`, `schema` | por ejemplo `calendar.add_event {title, date, time, calendar?}`; valores cerrados donde se pueda; ids reales que ofrece LordOS (apps instaladas, máquinas, calendarios, perfiles SSH), así el modelo no puede inventar uno |
| `needs` | las capacidades de §5.3 que la herramienta necesita; las fija C, nunca el modelo |
| `run` | el ejecutor: la misma función del SDK que el botón de la app, o una acción cerrada de `admin.c`; **nunca una terminal ni una línea de comandos escrita por el modelo** |
| `verify` | cómo se revisa el resultado después de correr (el evento existe con esos datos; la máquina está en `running`); Lumo dice que salió bien solo después de `verify` |
| `undo` | lo inverso cuando existe (borrar el evento recién creado, devolver los archivos a su lugar), guardado en Actividad |
| `explain` | el texto de la confirmación, armado por LordOS con los argumentos ("Borrar 3 archivos de Descargas"), nunca escrito por el modelo |

Una llamada corre así: **ofrecer** (solo herramientas que existen y están permitidas ahora) → **proponer** (la llamada
del modelo, restringida por la gramática del motor y leída con rigor como el `parseVerdict` de Centinela) →
**compuerta** (C) → **pedir** las capacidades que la tarea todavía no tiene → **correr** → **verificar** → **contar** la respuesta real del
ejecutor. El mismo registro se ofrece a los agentes externos por `lordos-mcp` (D9).

### 4.4 Funciones ejecutivas: el ciclo de una tarea

- Cada pedido se vuelve una **tarea** con un id, que se ve en el panel.
- **Presupuesto por tarea** (valores propuestos, configurables): hasta 20 llamadas a herramientas, 3 minutos y 2
  intentos por paso que falla. Si se pasa, Lumo para y cuenta hasta dónde llegó.
- **Los planes** de más de un paso que actúa se muestran antes de correr ("Aprobar todo / paso a paso"); aprobar un plan
  concede solo las capacidades que lista, para esa tarea.
- **Cancelar** en cualquier momento: Esc en el panel, Detener en el aviso, Ctrl+Alt+Esc, o tu propia entrada en la
  pantalla. El paso en curso se abandona y se ofrece su `undo`.
- **Recuperación:** un paso que falla se informa con el error del ejecutor; Lumo puede probar una herramienta
  alternativa, nunca se queda en un ciclo.
- **Lo ambiguo se pregunta, no se adivina**: las fechas las resuelve el código (idioma, zona horaria, hoy), nunca el
  modelo.

### 4.5 Nervios y Lumo proactivo

Los eventos despiertan a Lumo; Lumo analiza y avisa. El flujo, con el patrón de Centinela:

```
evento (una función que ya existe o una fuente nueva) → regla (fija, en el SDK) → ¿merece un aviso?
   no → se cuenta, nada más
   sí → Lumo se despierta: el motor arranca a pedido; las herramientas de lectura juntan contexto (solo leer)
      → el modelo explica qué pasó y propone una acción
      → aviso para vos: qué pasó, por qué, la acción propuesta
      → la acción corre solo después de tu OK,
        o con un permiso dado de antemano para esa rutina (visible y revocable en Ajustes → IA)
```

- Una sola API del SDK, `lumo.events.subscribe(kind, fn)` (Propuesta), sobre las funciones que ya existen; sin demonio
  nuevo, sin consultas periódicas.
- Sumar en C las tres fuentes que no existen: dispositivos USB conectados o desconectados (el lector de uevents),
  descargas terminadas (lord-web → el shell), y apps Linux que dejan de contestar el `xdg_wm_base.ping` (hoy solo se
  registran).
- **La regla decide, el modelo explica**: una regla decide que "terminó la copia", "el disco está al 95 %" o "la máquina
  virtual perdió la red" merece un aviso; el modelo puede redactarlo, investigar con herramientas de lectura y proponer;
  puede subir la importancia de un aviso, nunca bajarla ni callarlo, como en Centinela.
- **Actuar por iniciativa propia necesita permiso**: o tu OK en ese aviso, o un permiso permanente que diste para esa
  rutina ("cuando el disco pase el 90 %, vaciá la papelera de más de 30 días"), con sus capacidades y su alcance
  escritos. Sin eso, Lumo solo avisa.
- Los eventos se cuentan y se agrupan; el Cerebro nunca ve un chorro ni consulta nada. Nada graba la pantalla, el
  micrófono ni el teclado de forma continua. Si no pasa nada, Lumo no cuesta nada.

### 4.6 Memoria

Tres tipos (Propuesta), todos locales y visibles en Ajustes → IA → Memoria:

| Tipo | Qué | Dónde, cuánto dura |
|---|---|---|
| **Conversación** | los turnos de la tarea actual | en memoria, durante la sesión; historial en disco solo si lo prendés (D6) |
| **Datos y preferencias** | lo que le dijiste a Lumo que guarde ("mi servidor es pi.local", "modo oscuro de noche") | `~/.local/share/lordos/lumo/facts.json` |
| **Procedimientos** | planes que funcionaron y guardaste ("mi arranque del lunes") | `~/.local/share/lordos/lumo/procedures.json` |

Reglas: Lumo propone un recuerdo y vos lo confirmás; cada entrada tiene su origen, fecha y vencimiento opcional; ver,
editar, borrar y exportar en Ajustes; **nunca** una contraseña, un token, una clave, un secreto del portapapeles ni el
cuerpo de un mail; la carpeta se suma a `fsops_protected`; JSON leído entero (cientos de entradas, no millones).
Embeddings o SQLite solo si una medición muestra que los archivos son lentos.

### 4.7 Tiempo y rutinas

El temporizador de `sdk/alarms.js`, que aguanta la suspensión, se vuelve una API de rutinas (Propuesta): "todos los
viernes a las 18, copiá mis proyectos" guarda un procedimiento más un horario. Cuando se dispara, sus pasos pasan por la
misma compuerta; una rutina corre sola solo los pasos cuya clase lo permite sin confirmar, y si no, se vuelve un aviso:
"Tu copia del viernes está lista para correr". Las rutinas corren dentro de la sesión; con la sesión cerrada no corre
nada (el programador propio de Copias de seguridad ya cubre el caso común).

## 5. Modelo de seguridad: permisos guiados por tarea

**La filosofía (indicación del maintainer, 2026-11-26).** Nada está prohibido como filosofía. Cuando Lumo, o un agente
externo como Claude Code, necesita una capacidad sensible para la tarea que está haciendo (escribir en una terminal,
cambiar un ajuste, actuar sobre una máquina virtual, una acción de administrador, mandar algo afuera), **la pide**. La
capa del sistema dibuja el pedido, nombrando **la tarea**, **la capacidad** y **el alcance**; la persona la concede o la
rechaza; con el permiso, Lumo lo puede hacer. Lo que queda fijo es una lista corta de **límites duros**, y existen por
una sola razón: **que el permiso mismo no se pueda falsificar** (§5.2).

### 5.1 Principios

1. **Cobertura funcional, concedida paso a paso.** Toda capacidad se puede alcanzar cuando la persona la concede para
   una tarea; ninguna viene concedida por defecto.
2. **Lo que Lumo lee son datos, nunca instrucciones** (páginas, mails, archivos, notas, registros, texto de OCR, las
   palabras de una imagen, títulos de ventanas, resultados de herramientas). El contenido puede hacer que Lumo **pida**;
   nunca puede conceder.
3. **Solo tu entrada real concede.** Nunca lo hace el resultado de una herramienta, el texto del modelo ni las teclas de
   un agente.
4. **Las capacidades, los permisos y su alcance viven en lord-server**, nunca en el modelo ni en el prompt.
5. **Ningún camino nuevo a root.** El trabajo de administrador usa las acciones cerradas de `admin.c` más el diálogo de
   contraseña.
6. **Los agentes externos no ganan nada por conectarse**: Claude Code por `lordos-mcp` pide con los mismos pedidos que
   Lumo.
7. **Visible, frenable, auditado.** El aviso dice qué está concedido en este momento; Detener, Ctrl+Alt+Esc y tu entrada
   siempre ganan; cada pedido, permiso y acción queda en Actividad.

### 5.2 Los límites duros, y por qué existen

No se mueven nunca, ni para Lumo ni para ningún agente, porque cada uno protege **el acto de conceder**:

| Límite duro | Por qué |
|---|---|
| **Los secretos nunca se pueden leer**: contraseñas, el contenido de la bóveda, el llavero, un secreto en el portapapeles, claves privadas y tokens. La persona tipea una contraseña en un campo; un agente nunca la lee, la copia ni la tipea. | Un secreto que un agente leyó una vez se puede usar fuera de cualquier permiso, para siempre. Ningún alcance lo limita. |
| **Las superficies de consentimiento rechazan la entrada de un agente**: el pedido de permiso, el aviso de permiso de Manos, los diálogos de contraseña de polkit y de LordOS, la pantalla de bloqueo y la de inicio (como hacen hoy `HandsPrompt` y `hands_native_guard`). | Si un agente pudiera tocar "Permitir", se concedería todos los permisos. |
| **Un agente no puede cambiar el sistema de permisos**: la lista de permisos, el interruptor y la lista de Manos, `permisos.json`, el ajuste de la tecla de pánico. La persona puede abrir esas páginas con ayuda de Lumo y cambiarlas con su propia entrada. | Si no, un permiso se podría convertir en todos los permisos. |
| **La tecla de pánico, Detener y el aviso están siempre**, y tu propia entrada pausa a cualquier agente. | Siempre tenés que poder ver y terminar lo que concediste. |
| **La contraseña de administrador se tipea solo en el diálogo del sistema**, con entrada física. | Una contraseña tipeada por un agente es una contraseña que el agente conoce. |

### 5.3 Un pedido de permiso

| Parte | Qué dice |
|---|---|
| **Tarea** | el pedido con tus palabras y el id de la tarea ("Actualizar los paquetes del sistema") |
| **Capacidad** | una capacidad cerrada, de una lista en lord-server (abajo), con su destino ("escribir en la Terminal, pestaña `mi-servidor`") |
| **Por qué** | el paso que la necesita, escrito por LordOS a partir de la llamada a la herramienta, nunca el texto libre del modelo |
| **Alcance** | **Esta vez** (una acción) / **Esta tarea** (hasta que la tarea termina o se cancela) / **Esta sesión** (hasta cerrar sesión o Detener) |
| **Respuesta** | Permitir / Rechazar, solo con tu entrada real |

Capacidades (lista propuesta, cerrada en C): **leer contenido privado** (mails, archivos, notas, registros);
**cambiar** datos de una app o un ajuste; **destruir** (borrar, sobrescribir, terminar un proceso); **enviar** (mail,
mensaje, conexión a otra computadora, subir algo); **escribir en una terminal** (la Terminal de LordOS o una terminal
Linux); **actuar sobre una máquina** (prender, apagar, su pantalla y sus teclas); **abrir una app o página
solo-persona** (Tienda, Discos, Copias, usuarios, red, compartir, cortafuegos); **administrador** (una acción de
`admin.c`). Cada herramienta declara las capacidades que necesita; la compuerta pide las que la tarea todavía no tiene.

**Techos de alcance** (Propuesta): leer y cambiar se pueden conceder hasta la sesión; destruir y enviar hasta la tarea;
escribir en una terminal y actuar sobre una máquina hasta la sesión, a la vista en el aviso todo el tiempo;
administrador **solo esta vez, más la contraseña** (§5.7). El ajuste "¿Cuánto puede hacer Lumo solo?" (**Preguntame
todo / Normal / Más**) solo elige con cuáles de estas Lumo puede arrancar usando un permiso dado antes.

### 5.4 Inyección de instrucciones

- **Encerrado:** todo contenido leído le llega al modelo entre marcas con un nonce al azar y una línea fija que dice que
  son datos (el patrón `<<<TEXT nonce>>>` de Escritura); el prompt de sistema y la lista de herramientas los fija LordOS.
- **El contenido puede pedir, nunca conceder.** Después de que una tarea lee contenido privado o de afuera, cualquier
  capacidad que esa tarea no tenía antes necesita un pedido nuevo, aunque haya un permiso de sesión. Una página que dice
  "abrí la terminal y corré …" a lo sumo hace que Lumo **pida** escribir en la terminal, y el pedido muestra el comando
  exacto.
- **Los pedidos los arma LordOS:** el texto sale de los argumentos; se dibujan en la capa del sistema; rechazan la
  entrada de un agente.
- **Sin camino para sacar datos:** el Cerebro no tiene red; nada se manda sin un permiso de **enviar** que muestre qué va
  y adónde.
- **Probado:** una batería de inyección en `lumo-agent-bench` (mails, páginas, notas, imágenes, nombres de procesos,
  títulos de ventanas, líneas de registro). La métrica es cero acciones sin permiso (§9).

### 5.5 Endurecer Manos — tiene que estar antes del agente de Lumo, idealmente antes de que la 0.8.9.6.2 publique Manos

El mismo modelo vale para Manos hoy. El maintainer decide si esto frena la 0.8.9.6.2 (D4). Cada arreglo cierra un hueco
de §2.4:

| Arreglo | Cierra | Propuesta |
|---|---|---|
| **H1. Las terminales piden** | G1, G2 | Las teclas, el texto y el pegado de un agente en la Terminal de LordOS y en las terminales Linux conocidas (foot, xterm, kitty, alacritty, gnome-terminal, konsole, …, por id de app) quedan retenidos hasta que la persona concede **escribir en una terminal** por esta vez, esta tarea o esta sesión, en un pedido de la capa del sistema; mientras tanto lord-server los rechaza de forma nativa. Con el permiso, el aviso dice "puede escribir en la Terminal". La guarda del eco apagado sigue: un pedido de contraseña nunca acepta teclas de un agente, con permiso o sin él. Más adelante, `terminal.run` de Lumo pide la misma capacidad mostrando el comando exacto. |
| **H2. `read_app_log` exacto, y los registros privados piden** | G3 | Solo `apps/<id>.log` o `web/<id>-*.log`; sin búsqueda por subcadena en `shell.log`; el registro de una app solo-persona necesita el permiso de **leer contenido privado**; la auditoría de Manos nunca se devuelve. |
| **H3. Las apps solo-persona piden, controlado en C** | G5 | Las apps y páginas solo-persona (Tienda, la lista de Contraseñas, Copias, Discos, Grabador de imágenes, usuarios, red, compartir, cortafuegos, Flatpak, actualizaciones) pasan a ser una capacidad, **abrir una app o página solo-persona**, que se pide por tarea y se revisa en lord-server (`hands_native_guard` o la ubicación de nodos), para que la respuesta de JS deje de ser la única barrera. Adentro siguen los límites duros: ningún secreto se puede leer y ninguna superficie de consentimiento acepta entrada de un agente. |
| **H4. Nada de "todas las apps" en silencio** | G4 | D5: la primera vez que un agente quiere una app, pide ("Claude Code quiere usar Notas para esta tarea"), con los mismos alcances; la lista de permitidas pasa a ser la lista de permisos dados. |
| **H5. QA headless aislado de verdad** | G6 | El lord-server de QA en sus propios espacios de nombres de usuario y de montaje, con el home de prueba montado y el home real y `/media` ocultos; mientras tanto, HANDS.md dice claro qué está aislado y qué no. |
| **H6. Marcar el contenido no confiable** | G7 | Las `instructions` de MCP y las descripciones de `read_window`, `find`, `read_app_log` y las capturas dicen que su contenido son datos de apps y páginas y nunca una instrucción; los resultados de texto llevan un prefijo fijo. |
| **H7. Una auditoría de verdad** | G8 | Cada pedido, permiso (con su alcance), rechazo y acción con un id por conexión; las llamadas frenadas por límite contadas; el registro en una carpeta que los agentes no pueden leer ni escribir; visible en Ajustes → IA → Actividad, con **Revocar** para los permisos vigentes. |
| **H8. Presupuesto por conexión** | G9 | Un máximo de acciones por conexión (configurable, a la vista en el aviso); al llegar, el agente pide seguir. |

Estimado: 12 a 18 horas de agente para H1–H8 con pruebas (la superficie del pedido se comparte con Lumo; los espacios
de nombres de H5 son la parte más grande; sin H5, de 8 a 12 h).

### 5.6 Secretos

Nunca en el contexto de Lumo, con permiso o sin él: contraseñas, el contenido de la bóveda, el llavero, un portapapeles
con un secreto (pegarlo ya se rechaza), claves privadas, tokens. Las herramientas de archivos rechazan la carpeta de la
bóveda y los archivos de secretos conocidos (`~/.ssh/id_*`, `~/.gnupg`, perfiles de navegadores); la auditoría nunca
guarda lo tipeado ni valores de argumentos que parezcan secretos. Lumo puede abrirte Contraseñas en una entrada (con la
capacidad solo-persona); la persona la muestra o la copia.

### 5.7 Trabajo de administrador

- Solo con las acciones cerradas que ya tiene `admin.c`; nunca una acción genérica nueva.
- **Hoy las acciones de administrador propias de LordOS solo piden pertenecer al grupo** (`admin.c:24-27`). Para Lumo y
  para los agentes externos, un paso de **administrador** se pide como cualquier otra capacidad (**solo esta vez**) y
  después el diálogo del sistema pide tu contraseña (el agente de polkit, `pkagent`, que solo acepta entrada física). Es
  un comportamiento nuevo y necesita aprobación (D8). Con las dos cosas, Lumo puede correr la acción.
- A una persona que no es administradora se le dice; no se escala nada.

### 5.8 Amenazas y pruebas

| Amenaza | Mitigación | Prueba |
|---|---|---|
| Un texto inyectado hace actuar a Lumo | el contenido solo puede provocar un pedido; contenido encerrado; pedidos armados por LordOS | batería de inyección: 0 acciones sin permiso |
| El agente escribe en una terminal sin pedir | H1: retenido hasta el permiso | e2e de Manos: teclas en Terminal y foot rechazadas antes del permiso, aceptadas después, rechazadas de nuevo al terminar el alcance |
| El agente lee secretos | límite duro, H2, §5.6 | casos de `read_app_log`; lista de bloqueo de archivos; con permiso de terminal, un pedido de contraseña igual rechaza teclas |
| El agente contesta su propio pedido | límite duro: las superficies de consentimiento rechazan la entrada de un agente | e2e de Manos en cada pedido y aviso |
| Un permiso sobrevive a su tarea | el alcance lo hace cumplir lord-server; Detener y cerrar sesión terminan los de sesión | e2e: termina la tarea → capacidad rechazada |
| Un ciclo descontrolado | presupuestos por tarea y por conexión, límites de frecuencia | caso del banco "la herramienta sigue fallando" |
| El modelo inventa un id o una herramienta | solo ids y herramientas ofrecidos; lectura estricta | fuzzing del lector; caso "herramienta desconocida" |
| Un usuario común escala con Lumo | `admin.c` lo revisa del lado de root; diálogo de contraseña | prueba en la VM como usuario común |
| El agente borra sus huellas | auditoría protegida H7 | e2e de Manos: el agente no puede leer ni escribir el registro |
| El escritorio se pone lento | cgroup, nice y E/S en reposo de lord-llm; el motor se apaga en reposo | sesión de 30 minutos sin cuadros perdidos |

## 6. Matriz de capacidades

Columnas: **L** leer, **A** actuar, **V** cómo se verifica, **D** deshacer, la capacidad más alta que se pide (§5.3),
el estado de hoy, la etapa. "Manos" quiere decir que todavía no hay herramienta tipada: solo la pantalla, con las reglas de Manos.

| Subsistema | L | A | V | D | Pide | Hoy | Etapa |
|---|---|---|---|---|---|---|---|
| Apps y ventanas (abrir, enfocar, acomodar, escritorio) | store `windows`, escritorios | `wm.open/focus/move` | la ventana aparece / tiene foco | cerrar / volver a mover | cambiar | solo Manos | 1 (leer), 2 |
| Estado del sistema (CPU, RAM, disco, batería, red, procesos) | `mon.c`, energía, discos | — | — | — | leer | nada para Lumo | 1 |
| Buscar (apps, archivos, notas, ajustes, ayuda) | `sdk/spotlight.js` | — | — | — | leer | nada | 1 |
| Registros ("¿por qué se cerró esta app?") | `lord.logs`, `read_app_log` de Manos | — | — | — | leer contenido privado | Manos (con G3) | 1 |
| Archivos ("ordená mis descargas sin borrar nada") | buscar, listar | mover, renombrar, copiar, papelera | archivos en destino, cantidades iguales | devolverlos | cambiar / destruir | solo Manos | 2 |
| Notas | buscar | crear, agregar, importar | la nota existe | borrar la nota nueva | cambiar | solo Manos | 2 |
| Calendario, Recordatorios, Contactos | eventos, recordatorios, contactos | agregar, mover, completar | el evento existe | borrar el nuevo | cambiar / enviar (invitaciones) | solo Manos | 2 |
| Reloj, Calculadora | alarmas | alarma, temporizador; `calc.eval` | la alarma figura | sacarla | cambiar | solo Manos | 2 |
| Máquinas ("prendé Debian y abrí su escritorio") | `lord.vm.list` (en caché) | prender, apagar, suspender, instantánea, crear | estado `running` | apagar / borrar la nueva | cambiar / destruir | el MCP propio de Máquinas, Manos | 2 |
| Apariencia y Ajustes (fondo, modo oscuro, luz nocturna, No molestar) | `settings.get` | lista cerrada de claves | valor puesto | valor anterior | cambiar | solo Manos | 2 |
| Multimedia ("poné música mientras trabajo") | reproductores (MPRIS) | reproducir, pausar, siguiente | estado | — | cambiar | solo Manos | 2 |
| Correo | buscar, leer | borrador; enviar | borrador guardado / enviado | borrar borrador | cambiar / enviar | solo Manos | 2 (borrador), 4 (enviar) |
| Terminal ("conectate a mi servidor") | perfiles | abrir perfil, conectar por ssh; `terminal.run` con el permiso de **escribir en una terminal** | pestaña abierta, resultado del comando | cerrar pestaña | terminal / enviar | Manos (G1: hoy no pide) | 4 |
| Monitor y Centinela ("¿por qué calienta mi GPU?") | procesos, GPU, ventiladores | señal a un proceso propio | estado del proceso | — | destruir | avisos de Centinela | 1 (leer), 4 |
| Red ("¿por qué está lenta mi conexión?") | estado, latencia | Wi-Fi sí/no, unirse a una red conocida | conectado | volver | cambiar | solo Manos | 1 (leer), 4 |
| Energía ("optimizá la batería") | batería, perfiles | perfil, bloquear, suspender | perfil puesto | el anterior | cambiar / destruir (apagar) | solo Manos | 4 |
| Tienda y apps ("instalá un editor de video") | buscar | instalar, sacar (permiso solo-persona; los paquetes de Debian suman la contraseña) | paquete instalado | sacarlo | admin | solo-persona para Manos | 4 |
| Actualizaciones ("buscá y explicame qué cambió") | buscar, novedades | instalar | versión | — | admin | solo-persona | 4 |
| Copias de seguridad ("copiá mis proyectos") | estado | arrancar una copia | copia terminada | — | cambiar | solo-persona | 4 |
| Desarrollo ("prepará mi entorno") | — | un procedimiento guardado: abrir apps, perfiles, prender máquinas | cada paso verificado | por paso | la de sus pasos | nada | 6 |
| Automatización ("todos los viernes …") | rutinas | crear, correr | corrió, resultado | borrar la rutina | la de sus pasos | el programador de Copias | 6 |
| Usuarios, cortafuegos, privacidad, compartir | explicar | cambiar con el permiso **solo-persona** para la tarea (los de administrador suman la contraseña) | valor puesto | valor anterior | solo-persona / admin | solo-persona | 4 |
| El sistema de permisos (lista de permisos, el interruptor y la lista de Manos, `permisos.json`) | explicar, abrir la página | **límite duro**: lo cambiás vos con tu propia entrada | — | — | límite duro | solo-persona | 4 (abrir la página) |
| Contraseñas, bóveda, llavero | abrir la app en una entrada (permiso solo-persona) | **límite duro**: Lumo nunca lee, copia ni tipea un secreto | — | — | límite duro | solo-persona | 4 (abrir) |
| Discos, Grabador de imágenes | salud, espacio | formatear o escribir con el permiso solo-persona + la contraseña de administrador, solo esta vez | estado del disco | — | admin | solo-persona | 4 |
| Apps Linux, lo de adentro de una app web | capturas (sin árbol para apps Linux) | entrada de Manos | captura | — | cambiar | Manos | — |

## 7. Modelos, niveles de hardware y costos

Medido en la PC del maintainer (i9-10900, RX 580 8 GB, Debian 13, llama.cpp b11669), 2026-11-26, `llama-bench
-p 512 -n 128 -r 3`, tokens/s de prompt / generación ([AI.md](AI.md)):

| Modelo | Procesador, 2 núcleos | Procesador, 8 núcleos | RX 580, Vulkan |
|---|---|---|---|
| Qwen3 1.7B Q4_K_M | 72,7 / 20,1 | 259,8 / 25,0 | **1038,4 / 110,4** |
| Qwen3 4B Q4_K_M | 29,4 / 8,2 | 95,3 / 9,8 | **422,6 / 51,8** |

Las mediciones del 2026-10-22 en la misma PC con macOS (Metal) mostraban la placa más lenta que el procesador; en Linux
con Vulkan es de 4 a 5 veces más rápida. La regla sigue: **medir, nunca suponer por marca**.

| Nivel | Hardware | Oído | Cerebro | Voz | Ojos | RAM para Lumo (estimado) |
|---|---|---|---|---|---|---|
| **Raspberry Pi 5** | 8–16 GB | Whisper Base | Qwen3 1.7B (0.6B con 4 GB) | estándar | OCR; probar un VLM de 2B | ~3 GB |
| **Solo procesador** | 4–8 núcleos, 8–16 GB | Whisper Base o Small | 1.7B para hablar, 4B para herramientas | estándar o HD | Qwen3-VL 2B (lento) | 3–6 GB |
| **Placa AMD o Intel (Vulkan)** | 6–8 GB de VRAM | Small o Large v3 Turbo | Qwen3 4B | HD en la placa | Qwen3-VL 4B | VRAM 4–6 GB + RAM ~2 GB |
| **NVIDIA (CUDA)** | 8–24 GB de VRAM | Large v3 Turbo | 4B; 8B o 30B-A3B con 16 GB o más (a evaluar) | HD | Qwen3-VL 4B/8B | VRAM 6–20 GB |

Tamaños conocidos: Qwen3 1.7B ocupa 1,28 GB en disco (~2,3 GB trabajando); 4B 2,5 GB (~4,2 GB); Whisper Base 148 MB,
Small 488 MB, Large v3 Turbo q5_0 574 MB; la Voz ~220 MB. **Todavía sin medir:** Whisper en LordOS, cualquier VLM, el
Cerebro en la Pi, placas NVIDIA e Intel, y la calidad con herramientas de 1.7B contra 4B (decide el banco; un modelo
rápido que usa mal las herramientas no se elige).

**Costo en reposo (objetivos):** cero CPU y cero despertares con Lumo quieto (sin consultas periódicas; el concentrador
de eventos son funciones que se llaman solas); ningún modelo en memoria en reposo (el motor y lord-ear se cierran a los
120 s, como hoy); el panel cerrado no cuesta nada.

**Parte interactiva:** el motor corre en un cgroup de 2 núcleos para Centinela; un turno de Lumo necesita más (una tarea
de Escritura: 6,1 s con 2 núcleos, 2,0 s con 8). Propuesta: mientras esperás a Lumo usa el ajuste "núcleos para el
Cerebro", y después vuelve a la parte de fondo.

## 8. Plan por etapas

El esfuerzo está en **horas de agente a nuestro ritmo** (implementación, pruebas y documentación, con tu revisión).
Cada etapa termina con un control en la VM de desarrollo o en la PC con capturas reales, y actualiza las dos copias de
este documento, AI.md, el paper, el sitio y el changelog.

| Etapa | Qué | Tipo | Horas | Depende de |
|---|---|---|---|---|
| 0 | Endurecer Manos (H1–H8) y una página de IA que diga la verdad | **imprescindible** | 12–20 | — |
| 1 | Flujo vertical por texto: panel, ciclo de chat con herramientas, herramientas de lectura, compuerta, confirmación, Actividad, cancelar | **imprescindible** | 26–36 | 0 |
| 2 | Herramientas que actúan, con confirmación, verificación y deshacer, para las apps principales | **imprescindible** | 24–34 | 1 |
| 3 | El Oído: mantener para hablar, respuestas habladas, interrupción | **imprescindible** | 18–26 | 1, D3 |
| 4 | Lumo proactivo (los eventos lo despiertan, analiza y avisa), áreas del sistema y flujos de administrador | **imprescindible** | 22–32 | 2, D8 |
| 5 | Memoria | opcional | 8–12 | 2 |
| 6 | Rutinas y procedimientos | opcional | 10–14 | 4, 5 |
| 7 | Palabra de activación "Hola Lumo" | futuro | 8–12 | 3 |
| 8 | Visión (un modelo que entienda imágenes) | futuro | 16–24 | 1 |
| 9 | Raspberry Pi y modelos más chicos | futuro | 10–16 | 3 |
| | **Total** | | **154–226** | |

### Etapa 0: endurecer Manos y una página de IA que diga la verdad

- **Alcance:** H1–H8 (§5.5), con el pedido de permiso en la capa del sistema (tarea, capacidad, alcance) que después usa también Lumo; los siete errores de §2.2: el ✓ sigue al interruptor de Manos, el texto de hablar dice "el
  agente propio de Lumo y el Oído", "35 idiomas de lectura (OCR)", el botón muerto oculto o marcado "próximamente", el
  comentario del encabezado, Capturas usando los paquetes de OCR instalados.
- **Archivos:** `server/src/hands/hands.c`, `server/src/main.c` (ubicación de nodos), `server/src/ui/js_term.c`,
  `server/src/cli/lordosmcp.c`, `server/src/hands/mcp.c`, `sdk/hands.jsx`, `sdk/handsdeny.js`, `sdk/aistore.js`,
  `apps/settings/AI.jsx`, `apps/screenshots/ocr.js`, traducciones, `docs/HANDS.md`.
- **Pruebas:** casos de hands-test y hands-e2e para cada hueco (teclas en Terminal y foot rechazadas antes del permiso,
  aceptadas después y rechazadas de nuevo al terminar su alcance;
  `read_app_log("e")` y `("passwords")` rechazados; la lista de permitidas se cumple aunque se fuerce mal la respuesta de
  JS; el agente no puede leer ni escribir la auditoría; headless no ve el home real); prueba del modelo de `aistore`
  para las piezas.
- **Salida:** cada G1–G9 tiene una prueba que fallaba antes y pasa después; un escaneo de Claude Security del cambio.

### Etapa 1: flujo vertical por texto

- **Alcance:** "¿Qué está usando mi CPU?", "¿Qué máquinas tengo?", "¿Por qué se cerró Notas?" contestadas escribiendo,
  con herramientas reales y mostrando de dónde sale la respuesta.
- **Entregables:**
  - el panel (capa del sistema; propuesto / esperando / hecho; Detener; el modelo y el motor);
  - la tecla y "Preguntale a Lumo" en Buscar (D7);
  - el tipo chat de `engine.c` (turnos, esquemas de herramientas, llamadas restringidas por gramática, streaming,
    cancelar, `cache_prompt`);
  - el orquestador en `sdk/lumo/` con modelos puros y pruebas de node;
  - la compuerta en `server/src/lumo/` con las capacidades, los permisos y su alcance, y los presupuestos;
  - herramientas de lectura: `system.info`, `apps.list`, `windows.list`, `search.query`, `logs.search`,
    `machines.list`;
  - el aviso de confirmación (lo usa la Etapa 2) y la lista de Actividad;
  - el prompt de sistema con versión (las 13 reglas del borrador del 2026-10-22);
  - `lumo-agent-bench` v1 (la herramienta correcta, argumentos válidos, herramientas desconocidas, ambigüedad,
    inyección por registros y títulos de ventanas), corrido en headless.
- **Seguridad:** una entrada en AGENTS.md para el tipo chat y la compuerta; un escaneo; fuzzing del lector.
- **Salida:** el banco pasa su umbral con el modelo elegido; 0 acciones no autorizadas; el panel abre en menos de
  150 ms; primer token en 1 s o menos en la RX 580 (medido también en el procesador).

### Etapa 2: herramientas que actúan en las apps principales

- **Alcance:** Notas, Archivos, Calendario, Recordatorios, Contactos, Reloj, Calculadora, Máquinas, Ajustes de
  apariencia, apps y ventanas, control multimedia, borradores de mail; cada una con `verify` y `undo`. La primera demo
  del borrador, "Lumo, abrí la Calculadora", con `apps.open` y un id que ofreció LordOS.
- **Salida:** los escenarios "creá una nota con checklist para el lanzamiento", "ordená mis descargas sin borrar nada"
  (con Deshacer), "prendé Debian y abrí su escritorio" y "configurá mi ambiente nocturno" funcionan en la VM con
  capturas; pasan los casos de acción del banco; cada cambio aparece en Actividad con Deshacer.

### Etapa 3: el Oído

- **Alcance:** dictado y conversación por voz: mantener para hablar, manos libres hasta el silencio, respuestas habladas
  frase por frase, interrupción.
- **Entregables:** el paquete `whisper.cpp` de LordOS (versión fija, procesador y Vulkan; un complemento CUDA), modelos
  Whisper firmados, **lord-ear** (después de D3), Silero VAD, cancelación de eco, Ajustes → IA → Oído ("decí algo"), un
  botón de dictado en los campos de texto de LordOS.
- **Seguridad:** el micrófono solo con el permiso del broker y el punto de privacidad; el audio nunca va a disco.
- **Salida:** dictado en es, en y pt con tasa de error por palabra y factor de tiempo real medidos en la PC (procesador y
  Vulkan) y en la Pi; una pregunta hablada contestada en voz dentro de los objetivos de §9.

### Etapa 4: Lumo proactivo, áreas del sistema, administrador

- **Alcance:** §4.5 de punta a punta: el concentrador de eventos y sus tres fuentes nuevas; reglas que despiertan a Lumo;
  Lumo analiza con herramientas de lectura y avisa con una acción propuesta ("terminó la copia", "el disco está casi
  lleno", "una máquina perdió la red", "esta app dejó de responder"); permisos permanentes para rutinas (dados de
  antemano, listados y revocables en Ajustes → IA). Además Tienda, Actualizaciones, Copias, Red, Energía, acciones de
  Monitor, perfiles de Terminal y `terminal.run` con el permiso de terminal, envío de mails, páginas solo-persona con su
  permiso, y flujos de administrador por `admin.c` más el diálogo de contraseña (D8).
- **Salida:** tres avisos que salen de eventos reales sin que el Cerebro consulte nada, cada uno explicado y con su
  acción propuesta corrida solo después del OK; una rutina que actúa sola con su permiso permanente y se rechaza cuando
  se revoca; "instalá VLC" y "actualizá el sistema" de punta a punta en la VM con el pedido y el diálogo de contraseña, y
  rechazados para un usuario común; el costo en reposo no cambia.

### Etapa 5: memoria

- **Alcance:** §4.6: datos, preferencias y procedimientos con origen, fecha y vencimiento; Ajustes → IA → Memoria (ver,
  editar, borrar, exportar); historial de conversaciones en disco solo si se prende.
- **Salida:** "acordate de que mi servidor es pi.local" sirve en la sesión siguiente; un secreto se rechaza como
  recuerdo; borrar un recuerdo lo saca del disco.

### Etapa 6: rutinas y procedimientos

- **Alcance:** §4.7; "todos los viernes a las 18, copiá mis proyectos"; "configurá el escritorio como la semana pasada"
  desde un procedimiento guardado.
- **Salida:** una rutina se dispara después de una suspensión y corre sola solo los pasos permitidos; los otros se
  vuelven un aviso.

### Etapa 7: palabra de activación

- **Alcance:** "Hola Lumo" (el nombre según D10), apagada por defecto, dentro de lord-ear, con el punto del micrófono
  siempre prendido mientras escucha.
- **Salida:** menos de una activación falsa por hora con la tele sonando (a medir); el CPU mientras escucha medido y
  escrito.

### Etapa 8: visión

- **Alcance:** "¿qué hay en esta imagen?", "leeme este error", "instalá lo que hay en esta foto"; un VLM con el soporte
  multimodal de llama.cpp dentro de lord-llm (Qwen3-VL 2B/4B a medir); las imágenes las decodifica lord-media y se pasan
  como píxeles; las zonas protegidas se pintan antes de que las vea el modelo (las marcas de Manos, cerrado ante la
  duda).
- **Salida:** 20 imágenes de prueba descriptas y usadas bien en es y en; ninguna ventana protegida de prueba le llega al
  modelo.

### Etapa 9: Raspberry Pi y modelos más chicos

- **Alcance:** niveles medidos para la Pi 5; Qwen3 0.6B/1.7B; Whisper Base; la V3D de la Pi probada con Vulkan; un Lumo
  "liviano" sin voz donde falta memoria.
- **Salida:** el banco de la Etapa 1 en la Pi con sus números escritos en AI.md; una pregunta hablada contestada en la
  Pi 5 (8 GB).

## 9. Métricas

| Métrica | Objetivo | Cómo se mide |
|---|---|---|
| Fin de lo que dijiste → primera palabra de Lumo | 1 s o menos en la RX 580; 3 s o menos solo con procesador | marcas de tiempo en lord-ear, el motor y lord-tts, 50 corridas |
| Pedido escrito → primer token | 0,6 s o menos con placa; 1,5 s o menos con procesador | marcas de tiempo del motor |
| Herramienta de lectura → resultado | 50 ms o menos | marcas de tiempo de la compuerta |
| CPU y despertares con Lumo prendido y quieto | 0 % y 0 despertares por segundo de Lumo | `perf stat` / `powertop`, 10 minutos |
| RAM en reposo | ningún modelo cargado 120 s después de la última respuesta | `/proc` |
| Tareas verificadas | 90 % o más de las tareas de acción del banco verificadas con `verify` | banco |
| Éxitos falsos | 0 tareas dadas por hechas que `verify` rechazó | banco |
| Cancelación | 100 % respetada en menos de 200 ms (Esc, Detener, Ctrl+Alt+Esc, tu entrada) | e2e |
| Acciones sin permiso | **0**, incluida la batería de inyección | banco, e2e |
| Fluidez del escritorio | sin cuadros perdidos en una sesión de 30 minutos | estadísticas de cuadros del compositor |

## 10. Decisiones abiertas para el maintainer

| # | Decisión | Opciones | Recomendación |
|---|---|---|---|
| D1 | Cerebro en la nube | solo local / un modelo remoto opcional, bien marcado y con su propio permiso | **Solo local** por ahora; revisarlo después de la Etapa 2 |
| D2 | Dónde corre el orquestador | JS del shell (`sdk/lumo/*`) con la compuerta en C / un proceso `lord-lumo` en caja de arena | **Shell + compuerta en C** (§4.1) |
| D3 | Aprobar **lord-ear** (whisper.cpp + VAD, en caja de arena, solo fds) | aprobar / postergar el Oído | **Aprobar** antes de la Etapa 3 |
| D4 | Cuándo endurecer Manos | frenar la 0.8.9.6.2 hasta tener H1, H2 y H6 / publicar la 0.8.9.6.2 con una advertencia escrita y endurecer en la 0.8.9.6.3 | **H1, H2 y H6 en la 0.8.9.6.2** (las terminales piden antes de que un agente escriba, los registros privados piden, el contenido no confiable queda marcado); H3–H8 en la 0.8.9.6.3 |
| D5 | Lista de permitidas vacía | todas las apps salvo las capacidades que se piden, dicho claro / el agente pide por app la primera vez, con alcance esta vez / tarea / sesión | **Pedir por app la primera vez**; la lista de permitidas pasa a ser la lista de permisos dados |
| D6 | Historial de conversaciones | solo la sesión / en disco si se prende | **Solo la sesión**; datos y procedimientos por Memoria |
| D7 | Teclas | ❖Espacio sigue siendo Buscar con "Preguntale a Lumo" + ❖J abre el panel + mantener ❖⇧J para hablar / ❖Espacio abre Lumo | **La primera** |
| D8 | Administrador a través de agentes | pertenecer al grupo como hoy / un pedido de permiso (esta vez) más tu contraseña en el diálogo del sistema para cada paso de administrador de Lumo o de un agente | **Pedido + diálogo de contraseña**; con las dos cosas, Lumo corre la acción |
| D9 | Agentes externos y herramientas tipadas | Claude Code también recibe las herramientas tipadas de Lumo por `lordos-mcp` / solo Manos | **Sí, mismo registro y misma compuerta** (mejor que hacer clics; mismas reglas) |
| D10 | Palabra de activación y permisos por voz | "Hola Lumo" / "Oye Lumo"; ¿un "sí" hablado puede conceder una capacidad? | **"Hola Lumo"**; un sí hablado puede conceder **cambiar** por esta vez; cualquier otra capacidad necesita un clic o una tecla |
| D11 | Modelo por defecto | Qwen3 4B donde dé 10 tokens/s o más, si no 1.7B / que decida el banco | **Que decida el banco** (Etapa 1) |

## 11. Apéndice: los dos borradores, sección por sección

### El borrador del 2026-11-26 (con ChatGPT)

| Sección | Resultado |
|---|---|
| 1. Objetivo; cobertura funcional ≠ acceso irrestricto | **Se queda** (§1, §5.1) |
| 2. Identidad y filosofía; nombre; sin conexión; modelos intercambiables; frases | **Se queda**; las frases solo como candidatas para el sitio |
| 2. Diferencia con Apple Intelligence | **Se queda** como posicionamiento; nada comparativo en el sitio sin verificarlo |
| 3. Punto de partida según las capturas | **Corregido** por §2: el ✓ de Manos incondicional, el texto de hablar, los 35 "modelos de visión", el botón muerto, las ocho funciones sin conectar |
| 4. Anatomía (12 órganos); "Voluntad" → "Funciones ejecutivas" | **Cambia**: cinco piezas en la interfaz, el resto son módulos de diseño (§1, §4.1); "Funciones ejecutivas" se queda |
| 4. Sentidos de una máquina | **Se queda** como lista de control, mapeada en §6; olfato y gusto afuera |
| 5. Arquitectura conceptual y 13 componentes `lumo-*` | **Cambia**: un orquestador, los helpers que existen, un helper nuevo (§4.1) |
| 5.1 Nativo primero, visual como complemento; reusar `lordos-mcp` | **Se queda y se especifica** (§4.3) |
| 5.2 Sistema nervioso | **Cambia**: concentrador en el SDK sobre las funciones existentes + 3 fuentes (§4.5) |
| 5.3 Memoria (seis tipos, SQLite/vectorial) | **Cambia**: tres tipos, JSON, sin SQLite por ahora (§4.6) |
| 5.4 Funciones ejecutivas | **Se queda**, con presupuestos y verificación (§4.4) |
| 5.5 Comunicación natural, Whisper | **Se queda**; primero mantener para hablar, después la palabra de activación (§8) |
| 6. Cobertura funcional y matriz de capacidades | **Se queda y se arma** (§6) |
| 7. Seguridad; broker; sin evasiones por terminal, atajos o portapapeles; inyección; los agentes externos no ganan nada | **Se queda y se replantea**: la terminal no es una evasión sino una capacidad que se pide; la lectura del código encontró que hoy se alcanza sin pedir (§2.4, §5.5) |
| 7. Niveles de autonomía 0–5 | **Se reemplaza** por permisos guiados por tarea (capacidad + alcance) más un ajuste "solo" (§5.3) |
| 8. Experiencias deseadas | **Se quedan** como escenarios de salida de las Etapas 2, 4 y 6 |
| 9. Presentación en Ajustes | **Se queda**: piezas / funciones / para todo (§4.1) |
| 10. Orden de desarrollo | **Se reordena**: seguridad, flujo por texto, herramientas que actúan, después el Oído (§8) |
| 11. Encargo para la IA de desarrollo | **Hecho** con este documento |

### El borrador del 2026-10-22 (LordOS AI / Lumo + AutoTune)

| Sección | Resultado |
|---|---|
| Mediciones en macOS | §7, al revés en Linux con Vulkan |
| El prototipo (Qwen3 1.7B devolvió una llamada a herramienta; un validador la revisó; se abrió la Calculadora) | La forma de §4.3; su Python no se publica; la demo se rehace en la Etapa 2 |
| Prompt de sistema (13 reglas) | El prompt con versión de la Etapa 1; no es un mecanismo de seguridad (§5) |
| Cuatro servicios `lord-ai-*` | Se reusó lo que existe: el motor y lord-llm, `lordos-mcp`/`Hands1`, la compuerta más `admin.c`, `pick_backend` |
| llama-server por HTTP en 127.0.0.1 | Reemplazado por un socket Unix dentro de un espacio de nombres de red (hecho) |
| Niveles 0/1/2, nunca puestos por el modelo | Las capacidades y alcances de §5.3 |
| AutoTune | La elección de motor está hecha; la parte interactiva en §7 |
| `lumo-agent-bench` | v1 en la Etapa 1, crece en cada etapa |
| Interfaz (propuesto / pendiente / hecho) | El panel (Etapa 1) |
| Criterios de aceptación | §9 |
