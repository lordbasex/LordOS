---
title: Desktop remoto
section: system
order: 63
keywords: remoto, acesso remoto, navegador, compartilhar tela, lan
---
# Desktop remoto

De outro computador da sua rede você pode usar o LordOS com um navegador, sem instalar nada.

1. Ligue em [Ajustes → Compartilhar](settings:sharing/access) → “Permitir o acesso pela rede”. Vem
   **desligado**.
2. No outro computador abra o endereço que os Ajustes mostram (`https://<IP>:5673`).
3. O navegador avisa que o certificado é próprio: compare a **impressão digital** com a que os
   Ajustes mostram.
4. Entre com o seu usuário e a sua senha.

- Com **o mesmo usuário** você vê e controla a mesma sessão que está no monitor.
- Com **outro usuário**, essa pessoa tem a própria área de trabalho, ao mesmo tempo.
- Nos Ajustes você escolhe quem pode entrar (todos ou só o grupo `lordos-remote`) e vê quem está
  conectado, com um botão para desconectar.

Funciona antes de alguém entrar no computador. As tentativas erradas esperam cada vez mais. As
janelas protegidas aparecem pretas.
