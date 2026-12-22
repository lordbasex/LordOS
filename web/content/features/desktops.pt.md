## A versão curta

**O Workspaces é novo na 0.8.9, publicada em 18 de novembro de 2026.**

O LordOS não tem um desktop: tem quatro, e você escolhe. O **Flow** tem uma barra de menus em cima e um Dock embaixo. O **Classic** põe tudo numa barra de tarefas com menu iniciar. O **Workspaces** organiza seu trabalho por atividades, com um layout para cada tela e widgets na área de trabalho. O **Luna** é uma homenagem aos desktops de 2001.

Os quatro rodam sobre o mesmo servidor gráfico, o mesmo motor de interface e os mesmos apps. Arquivos, Ajustes, Mail, o Terminal e seus apps Linux são iguais em todos. O que muda é o caminho até eles, e você pode mudar quando quiser, ao vivo, sem sair da sessão.

## Flow

**Desde a 0.8.0, a primeira versão.** Uma barra de menus em cima e um Dock embaixo, com vidro suave e cantos arredondados. É o desktop que muita gente já sabe usar, para ninguém ter que aprender outro jeito de trabalhar só para experimentar um sistema novo.

- **O Dock** se amplia sob o ponteiro, mostra quais apps estão abertos e dá a cada app as suas próprias ações. Também pode ficar à esquerda ou à direita.
- **A barra de menus** tem os menus do app, os itens de status e o relógio; a **Central de controle** reúne rede, som, brilho, Não perturbe e o resto.
- **O lançador de apps** mostra todos os apps, e a Busca encontra apps, ajustes e arquivos.
- **Encaixe janelas** arrastando-as para as bordas: meia tela, um quarto ou a tela inteira (no Flow desde a 0.8.9).
- **Apps Linux: uma só barra de menus** (desde a 0.8.9.6.3, em todos os desktops do LordOS). LibreOffice, GIMP ou qualquer outro app Linux mantém só os seus próprios menus: não há mais uma segunda linha do LordOS embaixo da barra de título. As opções da janela ficam no **menu da janela**, que abre pelo ícone do app na barra de título, com clique direito na barra de título, com **Alt+Espaço** ou pela barra de título do próprio app (uma barra de cabeçalho do GNOME, as abas do Chrome); no Flow, o nome do app e um só menu Janela na barra de cima. *Mostrar a linha de menus do LordOS neste app* traz a linha de volta para um app que precise dela.
- **Opções da barra de menus e do Dock** (desde a 0.8.10). Ajustes → Mesa e Dock: a opacidade da barra, quais itens ela mostra e em que ordem (os indicadores de privacidade, a Central de controle e o relógio sempre ficam), e as janelas minimizadas numa seção própria do Dock; tudo desligado ou sem mudança até você mudar. Com Efeitos de transparência desligado, a barra e o Dock do Flow são sólidos. Ajustes → Teclado → Atalhos de apps abre um app com as teclas que você escolher. No Flow você também pode ocultar a barra de menus enquanto uma janela está maximizada: a janela ocupa o lugar dela e a barra volta quando você deixa o ponteiro na borda de cima; o indicador de compartilhamento de tela vai para o canto e nunca some. Em Ajustes → Aparência → Ajustes do estilo → Opções de janela, os botões de janela ganham um tamanho **Pequeno** com uma barra de título de 24 px, **Altura da barra de título** define a altura da barra em pixels para cada estilo, e deixar o ponteiro no botão de maximizar abre um menu lado a lado (metades, cantos, terços, arranjos, Tela cheia).
- **Tela cheia em sua própria área de trabalho** (desde a 0.8.10). No Flow, Classic e Luna, uma janela do LordOS em tela cheia (Entrar em tela cheia no menu Janela, ❖⌃F, o botão do próprio app ou o menu do botão de maximizar) ganha uma área de trabalho própria logo depois daquela de onde veio, com o nome do app. As teclas de áreas de trabalho e o deslize chegam a ela, as barras se escondem e voltam nas bordas, os outros monitores continuam mostrando sua área de trabalho, e ao sair da tela cheia a janela volta para onde estava. Desativa-se em Ajustes → Área de trabalho e Dock → Áreas de trabalho. A tela cheia própria dos apps Linux (F11, um vídeo) também ganha sua área de trabalho. Por cima dela, a pílula verde de captura aparece por 3 segundos quando uma captura começa (ou quando a tela cheia começa com uma em andamento) e de novo quando você deixa o ponteiro na borda de cima, assim um jogo ou um vídeo continuam fluidos; o aviso do Mãos e os pedidos de senha e de permissão ficam sempre por cima, e uma senha digitada num pedido nunca chega ao app.
- **Sempre no topo** no menu da janela deixa uma janela por cima das outras enquanto você digita em outra (desde a 0.8.9.5, em todos os desktops do LordOS; os apps X11 também podem pedir isso).
- **Minimizar ao clicar** (em desenvolvimento, GitHub #427; desativado por padrão). Ajustes → Mesa e Dock: um clique no ícone do Dock ou da barra de tarefas do app que está na frente minimiza todas as suas janelas, e outro clique as traz de volta; um app que está atrás de outro continua vindo para a frente. No Flow, Classic, Luna e Cube, igual para apps do LordOS, isolados e Linux.
- **Alt+F4 fecha a janela que está na frente** em todos os desktops do LordOS (desde a 0.8.10.2; antes, só no Classic e no Luna), seja um app do LordOS, do Linux ou do Android (os apps Android continuam em desenvolvimento). É a tecla que o Fechar do menu da janela mostra.
- **Uma apresentação de fundos** (desde a 0.8.10.3, em desenvolvimento; antes, só no Workspaces). Ajustes → Papel de parede → *Mudar o fundo automaticamente* percorre uma categoria com uma transição lenta, e a categoria pode ser **Suas imagens**: escolha várias imagens de uma vez, ou *Adicionar uma pasta…* para incluir cada PNG e JPEG de uma pasta (até 60 imagens), e depois *Usar como apresentação*.
- **Desktops** com uma Visão geral, desde a 0.8.7, e um seletor de apps no ❖Tab.

**Para quem é:** quem quer começar a trabalhar sem aprender nada novo.

[[shot:0]]

## Classic

**Desde a 0.8.3.** Tudo numa barra embaixo: o botão iniciar, a busca, os apps fixados e abertos, uma bandeja com configurações rápidas e o relógio.

- **O menu iniciar** tem um campo de busca que busca como a busca do sistema (apps, ajustes, arquivos, notas, a calculadora, Ajuda), uma grade de apps fixados que você mesmo organiza, os apps usados recentemente, todos os apps de A a Z ou por categoria (Jogos, Gráficos, Internet, Escritório…, cada uma com sua contagem e aberta ali mesmo, também pelo teclado; desde a 0.8.9.5) e o botão de desligar.
- **Configurações rápidas** junto ao relógio: rede, Bluetooth, Não perturbe, Luz noturna, modo escuro, volume.
- **Uma barra de tarefas em cada tela**, ligada por padrão; o menu iniciar e os painéis abrem na tela onde você clicou.
- **A barra de tarefas** pode ficar centralizada ou alinhada ao início, em qualquer lado da tela.
- **Menus dentro da janela**: sem barra de menus em cima, os menus de um app ficam numa faixa sob o título.

**Para quem é:** quem vem de um desktop com barra de tarefas e quer se sentir em casa.

[[shot:1]]

## Workspaces

**Novo na 0.8.9.** Seu trabalho não é uma pilha de janelas: é um conjunto de coisas que você está fazendo. O Workspaces dá a cada uma o seu lugar.

- **Atividades.** Até nove, cada uma com nome, ícone, cor, apps fixados e layout de janelas por tela. Pílulas em cima trocam entre elas, e deixar o ponteiro sobre uma mostra o que ela tem antes de você ir. Grupos dentro de uma atividade chegam a 36 lugares de trabalho.
- **A Context Spine**, um trilho fino à esquerda com a coroa, suas atividades, apps, arquivos e o Control Atlas. Em telas menores ela vira só ícones.
- **Seis layouts por tela**: Livre, Uma por vez, Duas metades, Principal e lateral, Três colunas e Grade. Cada monitor tem o seu, e as janelas minimizadas esperam no cabeçalho do monitor de onde vieram.
- **O Control Atlas**: claro ou escuro, alto contraste, o estilo de efeitos (Opaco, Translúcido ou Cristal), a cor de destaque, o fundo, o layout e suas atividades, num só lugar.
- **Widgets**: 21, em seis grupos, sobre uma grade de cada tela. Todos leem de um mesmo canal compartilhado, e só enquanto você os vê: um widget atrás de uma janela, numa tela desligada ou com a sessão bloqueada não lê nada.
- **Visual próprio**: um destaque rosa e os fundos de Cyberpunk City HD por padrão, uma apresentação de fundos opcional e um ponteiro preenchido com a sua cor de destaque.
- **A barra de cada tela (desde a 0.8.9.6)** mostra as janelas da atividade naquela tela, abertas e minimizadas, e um clique devolve uma ao seu lugar. Uma janela que você abre a partir de uma tela vai para essa tela e essa atividade, no seu lugar, mesmo que nesse meio-tempo você tenha trocado. Chrome, Chromium, Brave e Edge abrem no perfil que você usa naquela atividade, e o Salvar como do Chrome usa o diálogo de arquivos do próprio LordOS.

**Para quem é:** quem trabalha com muitas janelas, ou com dois ou três monitores.

[[shot:2]]

## Luna (desde a 0.8.9.6.2)

Desde a 0.8.9.6.2: uma homenagem aos desktops de 2001, com arte desenhada por nós nesse estilo. Barras de título azuis brilhantes com o topo arredondado, um botão iniciar verde numa barra de tarefas azul com inicialização rápida e um botão para cada janela, e o Arquivos como o explorador daquela época: botões grandes de Voltar, Avançar e Acima, uma barra de endereço com Ir, e um painel de tarefas com "Tarefas de arquivo e pasta", "Outros locais" e "Detalhes".

Também é o primeiro desktop que traz um **pacote de estilo** e **aparências de apps**: os próprios ícones, ponteiros brancos, alguns sons curtos e a própria fonte, e a barra de ferramentas, a barra lateral, os itens e a barra de status do Arquivos desenhados do seu jeito. O Arquivos continua fazendo cada ação ele mesmo, com as verificações de sempre. Em **Ajustes → Aparência → Deste estilo** você pode desligar cada parte, por exemplo para ficar com as molduras dele e usar os ícones do próprio LordOS.

## Cube (desde a 0.8.10.1)

*Novo na 0.8.10.1.* O Cube coloca suas áreas de trabalho nas faces de um prisma de vidro com um aquário tropical vivo dentro. Ele não tem papel de parede: o fundo da sua área de trabalho **é** o aquário, visto bem na frente do vidro, com os peixes nadando ao vivo; ❖⇧↑ gira o cubo livremente e ❖⌃← / → o gira para a próxima área de trabalho. Seu próprio shell são três pílulas de vidro flutuantes e um lançador de recife. Os peixes são o Animated Cute Fish Pack da Quaternius (CC0), desenhados pelo próprio código do LordOS na placa de vídeo. O aquário pausa quando não pode ser visto (uma janela maximizada ou em tela cheia, a tela bloqueada), diminui o ritmo na bateria, e sem placa de vídeo aparece uma imagem fixa do aquário. Os estilos da comunidade também podem usar o cubo e trazer seus próprios peixes, que o LordOS lê só num auxiliar isolado.

## Celeste (um estilo da comunidade desde a 0.8.9.6.3)

*Desde a 0.8.9.6.3.* O Celeste foi feito pelo usuário do Reddit u/ExcuseOutside4981, inspirado no Caelestia Shell, e adaptado pela nossa equipe para o LordOS; veio com o LordOS da 0.8.9.5 à 0.8.9.6.2, e por engano aparecia como nosso. Agora está no [LordOS-themes-community](https://github.com/lordbasex/LordOS-themes-community) com o nome do seu autor, e você o instala a partir do seu .zip com **Configurações → Aparência → Instalar de um arquivo…** Como estilo da comunidade ele roda com uma API restrita: mostra Bluetooth, som, brilho, bateria, o que está tocando e as suas notificações, e os seus botões abrem as Configurações para mudá-los; não tem ícone de Wi-Fi. Se você usava o Celeste, a atualização deixa você no Flow com o seu papel de parede e as demais configurações, e uma notificação diz onde o Celeste está.

Desenha uma moldura em volta de cada tela com uma barra no seu lado grosso e gavetas que saem das suas bordas: o painel, o lançador, o menu de sessão e uma barra lateral com as suas notificações, em cinco esquemas de cor e quatro superfícies.

## Nomes próprios, e o seu próprio repositório (desde a 0.8.9.6.2)

Desde a 0.8.9.6.2, os desktops tiraram "Lord" dos nomes: Lord Flow, Lord Classic, Lord Workspaces e Lord Celeste agora são **Flow**, **Classic**, **Workspaces** e **Celeste**, em todos os idiomas. Para você nada muda: o LordOS mantém a sua escolha, porque ela sempre foi guardada por um id que não mudou. Cada desktop agora nomeia o seu autor em Configurações → Aparência (os nossos: Federico Pereira, IPERFEX).

Os desktops oficiais (Flow, Classic, Workspaces e Luna) agora são desenvolvidos no seu próprio repositório, o **LordOS-themes-official** (LordOS-themes até 28 de novembro de 2026), como os papéis de parede: uma pasta por desktop com o seu código, capturas, um README, a sua licença e a sua procedência, e um catálogo com o SHA-256 de cada arquivo. O LordOS é construído a partir de uma cópia verificada de uma versão fixada, então compilar o LordOS continua sem precisar de rede, e cada arquivo tem de conferir com o catálogo antes de ser copiado. Para fazer o seu, comece pelo [lordos-theme-kit](https://github.com/lordbasex/lordos-theme-kit).

## Ícones na área de trabalho (desde a 0.8.10)

Desde a 0.8.10 (GitHub #307). Os arquivos e pastas da sua pasta Área de Trabalho aparecem como ícones na área de trabalho de todos os estilos, e você os usa como no Arquivos: selecionar, arrastar um retângulo de seleção, renomear com Enter ou F2, abrir, copiar e colar, mandar para a Lixeira, e arrastá-los de e para o Arquivos, apps do LordOS e apps do Linux. Início, a Lixeira, seus discos e os locais de rede podem se juntar a eles, cada um com sua chave. É opcional: **Ajustes → Mesa e Dock → Ícones da área de trabalho → Mostrar ícones na área de trabalho** os liga ou desliga para o estilo que você usa. Começam ligados no Flow, no Classic e no Luna, e desligados no Workspaces. Nada da pasta Área de Trabalho é executado: um programa ou script deixado ali só aparece no Arquivos, e um atalho deixado por outro sistema só abre o app instalado com o mesmo nome.

*Em desenvolvimento (GitHub #410):* Início, a Lixeira (vazia ou cheia) e cada tipo de disco ganham seu próprio ícone, desenhado para o LordOS: interno, externo, pendrive, cartão de memória, CD ou DVD e local de rede. Um disco com um sistema que o LordOS reconhece pelas partições leva uma pequena marca e o nome do sistema, como “Main (Windows)”. Discos externos e internos têm uma chave cada.

## Como trocar

Vá em **Ajustes → Aparência → Estilo da área de trabalho** e escolha outro. A troca é imediata, sem sair da sessão: suas janelas abertas voltam, cada uma no seu desktop, e seus ajustes ficam. *Desde a 0.8.10.2:* o trabalho não salvo vem junto, e também quando você troca o idioma. As abas do Editor de texto voltam com o texto que você não tinha salvado, ainda marcadas como não salvas; as anotações e os valores de formulário de um PDF, uma foto em edição, um rascunho do Mail e um contato ou evento em edição voltam como estavam. Se um app tem alterações que não podem ser levadas (uma consulta do Bancos de dados não executada ou alterações à espera de Aplicar), os Ajustes listam esses apps e perguntam antes de trocar. O Visor de PDF e o Fotos também perguntam antes de fechar uma janela com trabalho não salvo.

Algumas coisas são de cada desktop. O Workspaces começa com um destaque rosa; o Flow e o Classic mantêm o azul. Desde a 0.8.9.6.3, cada desktop também tem seu próprio papel de parede enquanto você não escolhe um: Alma Celestial no Flow, Royal Waves no Classic, o panorama de Cyberpunk City HD no Workspaces e Paper hills no Luna (uma imagem do catálogo; o Luna traz uma cópia em 1080p até Ajustes → Papel de parede baixar a do catálogo). Quando você mesmo escolhe um destaque ou um fundo, ele fica seu em todos os desktops. Os widgets da área de trabalho funcionam em todos desde a 0.8.9.

## O primeiro início

Numa instalação nova, a primeira vez que uma conta nova entra, o LordOS pergunta qual desktop você quer:

1. **Escolha seu desktop.** Três cartões iguais, cada um com uma imagem real. Eles aparecem numa ordem aleatória a cada vez, nenhum vem escolhido e nenhum vem marcado como recomendado.
2. **Veja ao vivo.** O desktop escolhido é aplicado de verdade. Uma caixinha deixa você trocar entre os três, ao vivo, até um parecer certo.
3. **Mude quando quiser.** Uma imagem de Ajustes → Aparência mostra onde mudar depois.

Ele nunca aparece no sistema live, na tela de login nem para quem já usou o LordOS.

## Por que podemos ter vários

No LordOS, um desktop é um tema sobre um motor. O servidor gráfico, o compositor e o motor de interface são do LordOS, escritos para ele, e um tema é o desktop inteiro por cima: as barras, os painéis, os menus e cada moldura de janela, escritos em React e desenhados por esse motor. Por isso o Workspaces não precisou de um fork do sistema, de um toolkit novo nem de uma cadeia de plugins, e por isso ele troca ao vivo.

Em outros desktops, como GNOME ou KDE, um desktop que funcione como o Workspaces significaria empilhar extensões: uma para janelas lado a lado, outra para áreas de trabalho por monitor, uma terceira para uma barra de tarefas em cada tela, cada uma com seu próprio calendário de versões. Aqui é o próprio desktop.

É por isso também que virão mais. Se você tem uma ideia para o próximo, [conte para a gente no GitHub](https://github.com/lordbasex/LordOS/issues/new?template=feature_request.yml).

## Limites honestos

- **O Workspaces** foi verificado com testes de cena em três telas e capturas sem tela. Em monitores reais e pela GPU ele só rodou no computador do mantenedor, com versões de teste, e ainda não foi verificado num idioma da direita para a esquerda.
- **Ainda não está no Workspaces:** miniaturas ao vivo das atividades ocultas (a Visão geral mostra molduras com o ícone de cada app), vidro fosco de verdade sobre apps Linux pela GPU, e uma atividade diferente em cada monitor.
- **A apresentação de fundos** foi verificada só em telas de teste, não em monitores reais nem pela GPU.
- **O seletor do primeiro início** tem testes automáticos nos três desktops, mas ainda não foi visto num primeiro início real.
- **Um tema que você mesmo faça** por enquanto só roda numa versão de desenvolvimento do LordOS: uma versão publicada só carrega código que está no manifesto assinado do LordOS.
- **Luna** e as aparências de apps foram verificados com testes automáticos e capturas sem tela, no claro e no escuro; ainda não numa sessão real. Todos os apps nativos que rodam no processo do desktop aceitam aparências; o Mail e o Calendário, que rodam como processos isolados, recebem só as cores.
