---
title: Privacidade e permissões
section: system
order: 64
keywords: privacidade, permissões, câmera, microfone, tela, isolamento, segurança, senhas, kdbx
---
# Privacidade e permissões

- **Permissões:** na primeira vez que um app quer usar a **câmera**, o **microfone**, a **tela** ou
  os seus arquivos, o sistema pergunta. Em [Ajustes → Privacidade](settings:privacy) você vê e muda
  cada permissão (Permitir, Perguntar, Negar); a mudança vale na hora.
- **Indicadores:** enquanto algo usa a câmera, o microfone ou a tela, aparece um ponto na barra de
  menus.
- **Apps isolados:** os apps instalados pela Loja (`.lpk`) rodam no próprio processo, isolados:
  não veem os seus arquivos, exceto os que você der, e não podem executar programas.
- **Assinaturas:** cada app instalado é verificado pela assinatura antes de abrir.
- **Arquivos de fora:** os PDFs, compactados, imagens e vídeos são abertos em processos separados
  e isolados.
- **Janelas protegidas:** as que mostram senhas saem pretas nas capturas, gravações e no desktop
  remoto.

O [Monitor](help:monitor) mostra com quem cada app se conecta e quais apps usaram a câmera ou o
microfone.

## Suas senhas em um arquivo seu

O Senhas guarda o seu cofre na pasta do LordOS. Se você quer que outros gerenciadores de senhas o abram, escolha **Ajustes →
Arquivo → Converter…** no Senhas: ele cria um arquivo `.kdbx` padrão na pasta que você escolher e compara cada item. O cofre de
antes fica até você apagá-lo. Se outro programa ou outro computador muda o arquivo, o Senhas junta as mudanças, e pergunta quando
os dois lados mudaram o mesmo item.
Um clique duplo em um `.kdbx` o abre no Senhas, ou pergunta se você quer adicioná-lo à lista; isso não muda nada no arquivo.
Em **Ajustes → Apps padrão** você escolhe outro programa para eles.
