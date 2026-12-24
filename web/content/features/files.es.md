## En pocas palabras

Archivos es el explorador de archivos propio de LordOS. Tiene pestañas, cuatro vistas (iconos, lista, columnas y galería), Vista rápida con la barra espaciadora, la Papelera, etiquetas, búsqueda, archivos comprimidos que se abren como carpetas, las computadoras y carpetas compartidas de tu red, carpetas remotas por SFTP, FTP y WebDAV, y tus cuentas en la nube. Todo cambio en el disco pasa por `lord.fs`, que solo escribe en tu carpeta personal y en tus propios discos.

[[shot:0]]

## Dos paneles lado a lado (desde la 0.8.10.3)

Apretá **F3**, o elegí **Visualización → Vista dividida**, y la ventana muestra dos paneles lado a lado. Cada panel tiene su propia carpeta, su propio Atrás y Adelante, su propia vista y su propia selección. Una franja sobre cada panel dice qué carpeta muestra, y el panel en el que estás trabajando queda subrayado con el color de acento.

- **Tab** pasa al otro panel y vuelve. **Mayús+Tab** te lleva a los botones y campos de la ventana, y después Tab los recorre como siempre. Un clic en cualquier parte del otro panel hace lo mismo, y el elemento en el que hiciste clic queda seleccionado, listo para arrastrar.
- **Arrastrá** archivos de un panel al otro, o a una carpeta dentro de él. Como en todo Archivos, arrastrar mueve y arrastrar con ⌥ copia. En desarrollo: a otro disco (un pendrive, una carpeta de red, la nube) arrastrar copia, y con Mayús mueve.
- **F5** copia la selección a la carpeta del otro panel y **F6** la mueve. Los dos están también en el menú Edición y en el menú del clic derecho de un archivo, junto a **Abrir en el otro panel** para una carpeta. Si un nombre ya existe, Archivos pregunta, como siempre.
- Cada ventana recuerda su propia división.
- En una ventana angosta, como un mosaico de Workspaces, los paneles van uno arriba del otro.
- En los idiomas de derecha a izquierda los paneles cambian de lado, y su texto queda a la derecha.
- La barra de menús de cada tema muestra las opciones nuevas. Un tema que redibuja Archivos con un skin de app puede activar y cambiar los paneles con las mismas acciones.

Las copias y los movimientos entre paneles usan el mismo motor de copia que un arrastre, así que traen sus mismas comprobaciones: una carpeta que Archivos solo explora dice por qué no se puede cambiar, y el otro panel tiene que mostrar una carpeta real. Recientes, la Papelera, la página Red y el interior de un archivo comprimido no son carpetas a las que se pueda copiar.

[[shot:1]]

## Cómo se mantiene seguro

Archivos nunca ejecuta un comando. Copiar, mover, renombrar y la Papelera son llamadas a `lord.fs` que comprueba `lord-server`, que rechaza las carpetas que el sistema lee para iniciar o instalar algo. La vista dividida no agrega ningún permiso nuevo: el segundo panel usa las mismas llamadas que el primero.
