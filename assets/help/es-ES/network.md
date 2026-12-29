---
title: Red y Wi-Fi
section: system
order: 60
keywords: red, wifi, internet, ethernet, cable, dhcp, ip, dns, compartir, carpetas compartidas, smb, samba
---
# Red y Wi-Fi

La red se gestiona en [Ajustes → Red](settings:network). Su menú tiene una fila por conexión (cable,
Wi-Fi y VPN); el Centro de control muestra la principal.

- **Cable:** se conecta solo por DHCP. También se puede poner una **IP fija** (dirección,
  puerta de enlace y DNS).
- **Wi-Fi:** elige la red y escribe la contraseña. Las redes guardadas se reconectan solas, y
  «Olvidar» las borra.
- **Estado:** dirección IP, puerta de enlace, DNS y tráfico de cada conexión.

La red es del **sistema**, no de tu sesión: se levanta al arrancar el equipo, antes de que alguien
entre, y sigue aun así cuando cambias de usuario o cierras la sesión. Por eso la pantalla de inicio de sesión
ya muestra la IP del equipo.

Conectarse a una Wi-Fi no necesita ser administrador; cambiar la configuración de una placa sí.
Las contraseñas de las redes se guardan en el sistema y solo las lee root. Para las VPN, ver
[VPN](help:vpn).

## Compartir carpetas

[Ajustes → Compartir](settings:sharing/folders) → **Compartir carpetas** deja que otros ordenadores de tu red abran las carpetas que
elijas. Está apagado hasta que lo active un administrador. Cada persona necesita una **contraseña para compartir**, que no es la
de inicio de sesión, y la página muestra la dirección para abrir desde el otro ordenador. En una red donde no lo activaste, se
pone en pausa solo.
