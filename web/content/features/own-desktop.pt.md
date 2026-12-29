## Em poucas palavras

O LordOS é uma distribuição GNU/Linux baseada no Debian 13. O que o torna diferente é o desktop: em vez de trazer o GNOME ou o KDE, o LordOS tem um ambiente de desktop próprio, construído a partir dos seus componentes fundamentais sobre o Debian e o Wayland.

Pense numa casa. O Debian e o kernel Linux são a fundação, o encanamento e a fiação: são reaproveitados, bem testados e mantidos por uma grande comunidade. O LordOS constrói os cômodos onde você de fato vive: a tela que você vê, as janelas que você move, os apps que você abre e os guardas nas portas.

[[shot:0]]

[[diagram:layers]]

## O que é nosso e o que é reaproveitado

Aqui a precisão importa, porque é fácil exagerar no "próprio".

**Escrito para o LordOS (neste repositório):**

- **O servidor gráfico e compositor Wayland** (`lord-server`, em C). Ele define os modos de tela usando diretamente a interface DRM/KMS do kernel, sem libdrm; lê teclados, mouses, touchpads e telas sensíveis ao toque pelo evdev, sem libinput; compõe todas as janelas; e fala o protocolo Wayland com os apps Linux.
- **O motor de interface.** O desktop e os apps nativos são escritos em JavaScript com React. Eles rodam no QuickJS (um motor JavaScript pequeno, incluído como código-fonte) dentro do `lord-server`, com uma árvore de nós nativa, um motor de layout flexbox, um rasterizador 2D e um motor de texto escritos em C. Não há nenhum motor de navegador web por trás da interface.
- **Os apps nativos:** Arquivos, Ajustes, Terminal, Loja, E-mail, Calendário, Contatos, Lembretes, Senhas, Monitor, Fotos, Player, Visualizador de PDF, Discos, Backups e os demais, todos apps React no mesmo motor.
- **Os serviços de segurança:** o lançador de sandbox dos apps, o broker de permissões, o armazenamento de permissões por app, o serviço de firewall (`lord-netperm`), a assinatura de pacotes e o cofre de senhas (`lord-vault`).
- **Serviços do sistema** como o gerenciador de sessões e a tela de login (`lord-sessiond`), o serviço de rede (`lord-netd`) e o serviço de ventoinhas (`lord-fand`).

**Reaproveitado do Debian e do mundo do software livre:**

- o kernel Linux e os pacotes do Debian (o `dpkg` continua desempacotando e configurando cada pacote);
- o Mesa, para a composição opcional na GPU;
- o PipeWire, para o som;
- o próprio protocolo Wayland, via `libwayland-server` e `libwayland-client`;
- a `libxkbcommon`, para os layouts de teclado;
- bibliotecas usadas só dentro de processos ajudantes em sandbox: FFmpeg (mídia), Poppler e libarchive (documentos), OpenSSL (TLS para e-mail e área de trabalho remota), o núcleo do FreeRDP (RDP no Remote Desk), Monocypher (a criptografia do cofre; o `lord-server` também a vincula, só para os backups criptografados), libpipewire (compartilhar a tela, `lord-screencast`), Tesseract (reconhecimento de texto), audio.cpp (leitura em voz alta), nanosvg (ícones SVG);
- WPE WebKit, só no `lord-web`, o LordOS Web Runtime opcional, com o sandbox do próprio WebKit em volta dos seus processos web e de rede.

A regra que o projeto segue está escrita em `docs/ARCHITECTURE.md`: X11, wlroots, libdrm, libinput, WebKit, GTK e Qt não são usados dentro do próprio LordOS; a única exceção é o runtime opcional de apps web, `lord-web`. Apps GTK e Qt continuam rodando, como clientes Wayland.

## Como um quadro chega à tela

Veja o que acontece, passo a passo, quando você passa o mouse sobre o Dock:

1. O kernel entrega um evento de entrada pelo evdev. O `lord-server` o lê e descobre qual nó da interface está sob o ponteiro.
2. Ele chama o tratador de eventos em JavaScript. O React atualiza seu estado e informa ao motor quais nós mudaram: um estilo, um filho, um texto.
3. O motor recalcula o layout e determina a região alterada: só a parte da tela que realmente mudou.
4. Ele repinta só essa região, copia para o buffer traseiro, desenha o cursor e troca a página no próximo retraço vertical.

Se houver uma GPU com aceleração 3D, a composição passa pelo Mesa (GBM, EGL e GLES2). Se não houver, ou se o único renderizador for por software, o caminho da CPU faz o trabalho. O caminho da CPU precisa continuar funcionando sempre: é uma regra rígida no código (`LORD_GPU=0` o força), e a opção "modo seguro" do grub usa esse caminho.

[[diagram:frame]]

## Onde os apps Linux se encaixam

Há quatro tipos de janela num desktop LordOS, e elas se conectam em camadas diferentes:

- **Os apps incluídos e o tema** (barra de menus, Dock, Arquivos, Ajustes…) rodam dentro do próprio contexto JavaScript do `lord-server`, no motor de interface. As exceções são Senhas e, desde a 0.8.2, Mail, Calendário, Contatos e Lembretes, que rodam como processos isolados, como os apps `.lpk`.
- **Os apps `.lpk` instalados** rodam cada um como um processo separado (`lord-server --app <id>`, o mesmo binário em "modo app"). Esse processo tem sua própria cópia do motor de interface, se tranca num sandbox e desenha num buffer de memória compartilhada, que entrega ao compositor como um cliente Wayland comum.
- **Os apps Linux** (GTK, Qt, Chromium, Firefox…) se conectam ao socket Wayland do compositor. Eles se desenham sozinhos; o tema coloca sua moldura de janela em volta deles.
- **Os apps web** (0.8.8.8, o pacote opcional `lordos-web`) rodam cada um num processo `lord-web` próprio por app e perfil, sobre o WPE WebKit, como cliente Wayland do compositor (veja [LordOS Web Runtime](/pt/features/web-apps/)).

Ou seja, o compositor é o ponto de encontro. O motor de interface é usado pela interface e pelos apps do próprio LordOS, não pelos apps Linux.

[[shot:3]]

## Leve por projeto

O LordOS mira máquinas modestas. Algumas medições reais dos registros de teste do projeto:

- A ISO do teste final, ociosa um minuto após o login numa VM com 4 GB e 4 núcleos: **465 MB de RAM em uso** para o sistema inteiro na sessão live e **487 MB** no sistema instalado, com a CPU **99 % ociosa**. O boot levou 16,3 s (`docs/ISO.md`, "Final ISO test").
- Num Raspberry Pi 5 (16 GB), na tela de login e sem monitor: `lord-server` com **36 MB de RSS** e 0,6 % de CPU (`docs/RASPBERRY.md`).
- Quando a máquina não tem placa com 3D, o `lord-server` nem carrega o Mesa e fica em torno de 32 MB de RSS (`docs/GPU.md`).
- **A 0.8.9.1, medido num PC real:** uma sessão com três monitores 1080p, Workspaces, 7 widgets e um Terminal com o Claude Code passou de **269 para 183 MB** de memória do `lord-server` em repouso (−32 %). O método e os dados, para qualquer um repetir: `docs/perf/MEMORY-HEAPTRACK.md`.
- **A 0.8.9 no mesmo PC, e o Raspberry Pi 5:** com a apresentação de papéis de parede do Workspaces ligada, o `lord-server` usou **19 % de um núcleo** durante duas horas; desligada, **2 %**. Num Raspberry Pi 5 sem monitor, uma hora em repouso: o `lord-server` em cerca de **113 MB** e **6,1 %** de um núcleo, contra 116 MB e 3,4 % na 0.8.8.9; com o Workspaces, **99 MB** e **0,06 %** (0.8.9.1). Cada medição e os seus dados: `docs/PERFORMANCE-0.8.9.md`.
- Desde a 0.8.5 a tela de login não fica mais na memória atrás da sua sessão: ela fecha 10 segundos depois que uma sessão assume a tela e volta a iniciar em poucos milissegundos quando você bloqueia ou troca de usuário. Numa VM do VMware o sistema inteiro passou de **603 para 548 MB** em uso, e bloquear a tela passou de 903 ms para **141 ms**.
- Em placas de vídeo virtuais que concluem cada troca de quadro na hora (`vmwgfx`, do VMware), a 0.8.5 ajusta os quadros à frequência da tela em vez de desenhar 500–580 por segundo: **59,8 quadros por segundo** a 60 Hz, percentil 99 de 18,4 ms. O tempo de cada boot aparece em Sobre o LordOS → Tempo de inicialização e fica guardado para comparar versões (`docs/RESULTS.md`).
- **Da senha à área de trabalho (#500; desde a 0.8.10.3):** a 0.8.10.1 levava **8,1–8,6 s** numa VM de teste de 4 núcleos que desenha com o processador, contra 2,2–2,4 s na 0.8.8.7: o QuickJS procurava as dezenas de milhares de variáveis da área de trabalho percorrendo uma lista a cada vez. Com dois índices no QuickJS leva **1,9–2,1 s** na mesma VM, e uma troca de tema **2,6 s** em vez de 8,7 s. Ajustes → Sessão mostra quanto a área de trabalho da sua própria sessão levou e o que abre ao iniciar sessão.
- **Na 0.8.6, medido em builds anteriores ao lançamento:** num Raspberry Pi 5 com um monitor de 1920×1080, o teste de desktop do LordBench move uma janela com um quadrado que gira dentro a **59,8–60 quadros por segundo** (53–58 antes do trabalho no quadro de uma janela arrastada, que deixa cada pixel igual), e a cerca de 31 (30,5–31,1) enquanto todos os núcleos estão ocupados com uma carga de baixa prioridade (24–25 antes; `docs/BENCHMARK.md`). Desenhar a janela arrastada no chip gráfico e pintar o quadro seguinte enquanto o anterior espera a tela também foram medidos ali e estavam desligados por padrão na 0.8.6: o primeiro era exato mas não deu ganho mensurável, o segundo deu 33–36 quadros por segundo com carga mas o ponteiro chegou à tela 17–29 ms mais tarde. Na 0.8.7 o primeiro cobre todo o arrasto e está ligado por padrão (veja os limites abaixo).

[[chart:memory-0891]]

Esses números vêm de máquinas virtuais, de uma placa e do PC do mantenedor. Os relatórios de 48 máquinas reais, alguns com medições do LordBench, estão nos [relatórios de hardware](https://github.com/lordbasex/LordOS/blob/main/docs/HARDWARE-REPORT.md). São um ponto de partida, não uma promessa para toda máquina.

[[shot:2]]

## Áreas de trabalho

Na 0.8.7: várias áreas de trabalho no Flow e no Classic, com uma visão geral das janelas ao vivo, uma faixa de áreas de trabalho e arrastar uma janela de uma para outra. Cada janela volta à sua área de trabalho depois de reiniciar, e uma janela de uma área de trabalho oculta nunca tem o teclado, nem se pedir tela cheia de lá. Testado em uma sessão isolada em uma máquina virtual, com apps X11 numa sessão completa em outra, e a visão geral no monitor de um Raspberry Pi 5; falta conferir um idioma da direita para a esquerda na tela e gestos reais de trackpad.

Na 0.8.9: um terceiro estilo de desktop, o **Workspaces**. Cada atividade é uma área de trabalho com nome, ícone, cor, apps fixados e um layout por monitor, com até três grupos dentro; uma coluna de contexto ao lado abre Atividades, Apps, Arquivos e o Atlas de controle, a Central de controle com seções para o mosaico, as atividades, as telas e a segurança; as janelas ficam lado a lado por tela, e Salvar layout lembra qual app vai em qual lugar de qual monitor. As superfícies usam um de três estilos de efeitos, Opaco, Translúcido ou Cristal, e um modo de alto contraste deixa cada superfície sólida. Tem seu próprio ponteiro na cor de destaque, rosa por padrão, o panorama do Cyberpunk City HD como fundo e, se você quiser, uma apresentação com uma imagem diferente em cada monitor. O Flow e o Classic não mudam. Verificado em sessões de teste sem monitor e no próprio computador do mantenedor com versões de teste; ainda não em idiomas da direita para a esquerda.

## Arquivos, servidores e outros discos

Tudo na 0.8.7.

- **Conectar a um servidor.** Rede lista cada computador como uma pasta, e seus compartilhamentos se abrem ali mesmo; você entra com usuário e senha ou como convidado, o que passou contra uma pasta compartilhada real e um servidor de teste. Desde a 0.8.10.3: como convidado, um computador que recusa sessões anônimas (Windows com o compartilhamento protegido por senha desligado) é acessado pela sua conta Guest, e as pastas de um compartilhamento lento já não aparecem como somente leitura. Ir → Conectar ao servidor aceita endereços smb, nfs, sftp, ftp, ftps e WebDAV, e todos abrem como pastas no Arquivos, com chaves SSH e certificados verificados antes.
- **Compartilhe pastas com outros computadores (desde a 0.8.10.5).** Ajustes → Compartilhar → Compartilhamento de pastas oferece pastas da sua pasta pessoal à rede local, com um nome de usuário e uma senha própria de compartilhamento. A conexão é criptografada, só as pastas que você escolhe aparecem, e o compartilhamento pausa sozinho em qualquer rede onde você não o ativou. Testado até agora com computadores Linux, ainda não com Windows, macOS, celulares nem televisores.
- **Várias tarefas de backup, em vários discos (em desenvolvimento, não está na 0.8.10.5-beta).** O Backups vai ter uma tarefa para cada coisa que você quiser copiar (toda a sua pasta pessoal, o seu trabalho, as suas fotos), e cada uma é guardada em um ou mais discos, inteira ou em parte, com um horário para cada disco. As cópias que você já tem passam a ser a primeira tarefa, e nada é copiado de novo. Se você remover uma tarefa ou trocar de computador, ele encontra as cópias que há no disco e pode continuar com elas. Os discos são copiados um de cada vez. Ainda não foi testado durante dias em discos reais.
- **Backups criptografados que abrem com uma chave de segurança (em desenvolvimento, não está na 0.8.10.5-beta).** Uma senha, uma chave de segurança, as duas juntas ou uma chave de recuperação em papel vão abri-los. Os backups continuam sendo feitos sozinhos, sem a chave nem a senha; elas só são pedidas para ver o que há dentro e para restaurar. Os que você já tem ficam como estão, com a senha deles. Num computador novo, *Restaurar de um disco…* traz tudo de volta e não grava nada nesse disco. Se você perder uma chave, remove-a pelo nome, e as outras continuam servindo sem estar ali. Ainda não foi testado com uma chave de segurança de verdade.
- **Telas remotas.** Remote Desk, um só app para RDP e VNC, vem com o sistema e desenha com o motor do LordOS: sem janela de cliente, sem sessão X11, sem toolkit. Os dois protocolos foram testados contra uma máquina de teste descartável; RDP para uma sessão de desktop real e as pastas compartilhadas do RDP ainda não foram verificados.
- **Discos de outros sistemas.** Disk Formats, um único item da Loja, abre NTFS, exFAT e FAT em leitura e escrita, HFS+ com journal somente leitura e, em amd64 como parte opcional, APFS somente leitura. São formatos comerciais; os drivers são software livre e sem custo. Desde a 0.8.8.9: com dois sistemas no mesmo disco, um administrador pode montar a partição do outro sistema pelo Arquivos ou pelo Discos, e um volume NTFS que ficou hibernado abre somente leitura.
- **Do seu jeito.** Escolha, reordene e ajuste as colunas da lista, aumente ou diminua os ícones e a lista (o controle deslizante da barra de status, Ctrl e + ou −, ou Ctrl e a roda) com cada pasta lembrando o próprio tamanho, use os Ajustes próprios do Arquivos e abra o Terminal na pasta onde você está.
- **Sua barra lateral, desde a 0.8.10 (GitHub #303).** A Pasta pessoal fica entre os Favoritos; com o clique direito num Favorito você o remove (as Configurações do Arquivos o trazem de volta) e os arrasta para a sua ordem. Locais vêm antes das suas contas na nuvem, com o Lixo por último, e o menu do clique direito do Lixo o esvazia, restaura tudo ou diz quanto ele ocupa. Pasta pessoal, Área de Trabalho, Documentos, Downloads, Música, Imagens, Vídeos e as pastas próprias do LordOS mostram um pequeno desenho do que guardam, em todas as visualizações.

## Teclas, teclado na tela e voltar para onde você estava

Tudo na 0.8.7, menos os dois itens marcados 0.8.8.

- **Atalhos por tema.** Um único despachante roda antes de qualquer ouvinte de teclas, então uma tecla que ele toma não chega a mais ninguém, e os dois temas têm um alternador de apps com ícones grandes. Sobre um app Linux a área de trabalho guarda só uma lista fixa de teclas, escolhida por nome. Ajustes → Teclado lista os atalhos do tema em uso.
- **Captura do ponteiro.** Uma captura vale só com o ponteiro sobre a janela e o teclado no seu app, e ❖Esc sempre a libera, então uma janela de fundo não pode esconder o ponteiro quando ele passa por cima.
- **Fundos em movimento.** Laços curtos para a área de trabalho e a tela de login, por seção, baixados quando você escolhe, com créditos de cada clipe. Você pode adicionar seu próprio vídeo de até 10 segundos. Precisam de uma GPU compatível e pausam quando ninguém os vê.
- **Sua própria imagem de fundo (0.8.8).** Ajustes → Papel de parede aceita um PNG ou JPEG seu para a área de trabalho e a tela de login, em todos os temas. Um processo que roda como você o converte, e a tela de login recebe uma cópia própria numa pasta do sistema, então nunca lê a sua pasta pessoal.
- **Um novo alternador de apps (0.8.8).** De 1 a 9 você vai direto a um app, as janelas do app selecionado aparecem ao vivo numa fileira, e Z ou a tecla abaixo do Esc passa por elas; Ajustes → Teclado escolhe as teclas, quais apps aparecem, o tamanho e a aparência.
- **Teclado na tela.** Abre-se manualmente pelo botão ao lado do relógio, para um computador sem teclado físico, em campos do LordOS, apps Linux, apps isolados e nas telas de entrada e de bloqueio. Recebe uma lista fechada de teclas, então não pode ser um atalho, nada guarda o que é digitado, e seu painel sai preto em capturas e gravações. Não há registro de teste numa tela de toque real.
- **As janelas abrem onde estavam.** Tamanho, posição, maximizada e tela, por app, nos dois temas, para apps do LordOS e Linux; se uma tela sumiu ou o lugar ficou fora da tela, a janela abre num lugar visível. Sem teste entre duas telas.
- **Desligar (#500; desde a 0.8.10.3).** Da confirmação ao desligamento, com seis apps abertos numa VM de teste de 4 núcleos: **0,96 s**, contra 1,28 s na 0.8.10.2 e 0,95 s na 0.8.8. Com 1,2 GB no swap comprimido: **1,03 s** em vez de 1,85 s.
- **Restauração da sessão.** Os apps abertos ao sair, reiniciar ou desligar voltam com suas janelas e sua área de trabalho, e depois de uma queda de energia ou de uma falha o LordOS pergunta antes. Só identificadores de apps são salvos, nunca caminhos de documentos. Testado numa máquina virtual, com reinicializações, um desligamento real e um desligamento forçado.

## Novo na 0.8.9

Lançado na 0.8.9 Beta, em 18 de novembro de 2026; o último lançamento é a 0.8.10.5 Beta (28 de dezembro de 2026).

- **Escolha seu desktop.** Na primeira vez que uma conta nova entra num sistema instalado, o LordOS mostra o Flow, o Classic e o Workspaces lado a lado, numa ordem aleatória e sem nenhum escolhido por você, deixa você experimentar ao vivo o que escolher e mostra onde mudar depois.
- **Widgets de área de trabalho em todos os temas.** "Adicionar widget" no menu do fundo: um relógio (com ponteiro de segundos, se quiser), o clima da cidade que você escolhe numa lista que nunca sai do computador, um calendário, as baterias dos seus dispositivos, uma onda de som que segue a música, uma câmera ou um canal de TV, os limites do Claude Code e mais. Eles leem seus dados só enquanto você pode vê-los.
- **Baterias.** Ajustes → Bateria para qualquer notebook, com o histórico guardado no computador e uma carga otimizada que um administrador pode ativar; as abas Bateria e Dispositivos do Monitor; e a carga exata de muitos mouses e teclados Logitech. Ainda não testado em hardware de notebook.
- **Câmeras, transmissões e TV.** As Transmissões do Player e o widget de Vídeo reproduzem endereços RTSP, HLS, SRT e outros, e listas M3U, num ajudante em sandbox com sua própria linha no firewall.
- **Consoles de texto.** Ctrl+Alt+F1…F12 passam para um console de texto e antes bloqueiam o desktop; uma entrada de boot em "modo texto" e o `startlordos` iniciam o desktop à mão, como o `startx`.
- **Um fundo por tela, em todos os temas,** e o Cyberpunk City HD, dezessete imagens feitas para o LordOS.
- **Encaixar janelas nas bordas também no Flow,** com um botão para todos os temas, e escalas de tela de 75 % e 80 % para ter mais espaço em telas pequenas.
- **Correções a partir dos seus relatos no GitHub,** entre elas arrastar e soltar em apps Linux, menus do GTK 4 que travavam, a tela cheia com vários monitores, um notebook que acordava logo depois de dormir com a tampa aberta e reiniciar o LordOS com sessões abertas em systemd mais novo.

O Workspaces, os ajustes de bateria, as escalas de 75 % e 80 % e a correção da tampa ainda não foram verificados em monitores nem notebooks reais.

## Novo na 0.8.8.8

Lançada em 12 de novembro de 2026.

- **O Terminal trabalha pelo `ssh` da aba.** Redirecionamentos de porta a partir de um perfil (um selo na aba, Abrir no navegador, Copiar, Fechar), arquivos arrastados do Arquivos para um painel com `ssh` enviados à pasta do shell remoto, ❖ + clique num nome da saída do `ls` para baixá-lo, e Abrir, Abrir com e Editar para um arquivo do servidor no modo Arquivos, onde cada salvamento volta ao servidor. Tudo pela mesma conexão, sem um segundo login e sem executar programa nenhum.
- **Os campos de texto selecionam como em qualquer desktop,** em todos os apps do LordOS: Ctrl/⌘+A, Shift com as setas, um arraste com o mouse, um duplo clique numa palavra, digitar sobre a seleção, copiar e recortar (nunca de um campo de senha).
- **Arrastar arquivos.** O que você arrasta do Arquivos segue o ponteiro acima de todas as janelas e mostra um + sobre uma que aceita arquivos; o Editor de texto abre um arquivo solto numa aba e uma pasta solta como seu projeto.
- **Cores.** Uma pasta etiquetada é desenhada com a cor da sua etiqueta no Arquivos, e um grupo de favoritos do Bancos de dados tem uma cor própria.
- **Listas de nomes em ordem.** A grade de Apps e todas as outras listas de nomes são ordenadas do mesmo jeito, então um app cujo nome começa com minúscula não fica mais depois da última linha.
- **O teclado chega a tudo.** Tab e Shift+Tab passam de um controle a outro em todos os apps do LordOS, com um anel de foco que só aparece quando você usa o teclado; Espaço e Enter pressionam, as setas movem controles deslizantes e seletores, e os menus dos dois temas funcionam com as setas, letras digitadas e Escape. F10, ou o ⌥ esquerdo sozinho, abre a barra de menus.
- **Os campos de senha** têm um olho para ver o que você digitou, que volta a ficar oculto quando você sai do campo, e avisam quando o Caps Lock está ativado.
- **O clique do meio cola** o que você selecionou, nos campos de texto do próprio LordOS e no Terminal assim como nos apps Linux; Ajustes → Mouse e trackpad desliga isso.
- **Os apps Linux se integram.** Arrastar e soltar e arquivos copiados entre o Arquivos e os apps Linux, os métodos de entrada do LordOS dentro deles, os ícones de bandeja e os players na Central de Controle (veja *Seus apps Linux também*). Também compartilhar uma tela ou uma janela, ícones SVG, apps que tomam os atalhos, atalhos globais, arrastar com apps X11 e apps X11 nítidos em HiDPI.
- **Listas, tabelas e escolhas pelo teclado.** As listas e tabelas do SDK selecionam com as setas, Shift e Ctrl e acham uma linha enquanto você digita; menus suspensos, abas, botões de opção, caixas de seleção, popovers, dicas e barras de progresso também funcionam pelo teclado, e a roda move os controles deslizantes.
- **O cursor segue o texto como ele é desenhado.** Em hebraico ou árabe misturados com números a seleção é desenhada por trechos, as setas andam na tela, e nunca se parte um emoji, uma bandeira ou uma letra com seus acentos.
- **Apps web.** Instale apps web pela Loja, cada um numa janela e num processo próprios, com várias contas e permissões perguntadas uma vez (Ajustes → Apps web). Eles precisam do pacote opcional `lordos-web`; um app fechado pode continuar rodando atrás do ícone da bandeja. Eles seguem o modo claro ou escuro do desktop, ao vivo, exceto as páginas cujas cores vêm só de media queries de CSS. Testado na nossa máquina de testes. O catálogo da Loja tem 37 apps web; por enquanto um está marcado como testado no LordOS.
- **Os registros num só lugar.** Todos os registros do LordOS ficam em `/var/log/lordos`, um arquivo por app, rotacionados, e o registro da sessão anterior é mantido; o app Registros mostra a hora e o nível de cada linha.
- **Dos seus relatos no GitHub.** Recolher uma conta inteira do Mail, Arquivo → Abrir recentes no Editor de texto, remover pela Loja → Instalados qualquer app Linux que um pacote Debian trouxe e desativar os apps incluídos que você não usa, desligar uma conta da Nuvem sem perder o login, um Dock menor, e uns vinte consertos, dos apps X11 rodando como root a voltar a entrar numa rede Wi-Fi salva.
- **Bloqueio pelo logind.** `loginctl lock-sessions` e outras ferramentas de administração bloqueiam a tela; só a sua senha a desbloqueia.

Os widgets com teclado, o cursor, os atalhos globais e o bloqueio do logind estão construídos e testados, mas ainda não foram verificados na nossa máquina de testes.

## Novo na 0.8.8.7

Lançada em 9 de novembro de 2026.

- **O Terminal mostra os arquivos de um servidor.** Numa aba conectada com `ssh`, o modo Arquivos põe este computador à esquerda e o servidor à direita, pela mesma conexão, sem um segundo login. O protocolo SFTP é falado pelo `lord-sftp`, um ajudante em sandbox que recebe descritores abertos e nunca um caminho, e o LordOS não executa nenhum programa para isso. Os Ajustes do Terminal e uma nova janela de Perfis abrem em janelas próprias, e o rodapé do Claude Code agora funciona dentro do `screen`, do `tmux` e do `ssh`.
- **Duplicar conexão (desde a 0.8.10).** Clique direito numa aba `ssh`, ou ❖⇧T: uma aba nova (ou um painel dividido) no mesmo servidor, com o título da aba numerado, a sua cor e o seu perfil. Usa a própria conexão da aba, então abre na hora sem pedir de novo senha, código ou chave do host; sem conexão compartilhada diz "novo login". Numa aba local, Duplicar aba abre um shell na mesma pasta.
- **Bancos de dados.** Um app novo para MySQL e MariaDB, com cada conexão no seu próprio ajudante em sandbox, `lord-sql`, e uma linha própria no firewall e no Monitor.
- **Botões da janela em qualquer lado.** Ajustes → Mesa e Dock → Botões da janela os coloca à esquerda ou à direita nos dois temas, e os apps Linux que desenham a própria barra de título acompanham.
- **Opções de janela (desde a 0.8.9.5; #151, #219).** Ajustes → Aparência → Opções de janela: botões da janela Normal, Grande ou Muito grande, com prévia ao vivo; mover e redimensionar uma janela de qualquer parte com ❖ + arrastar ou Alt + arrastar (desligado por padrão; os apps Linux também); e as opções lado a lado do menu da janela à vista ou ocultas.
- **As telas continuam acesas ao bloquear, sair e entrar.** Cada tela acesa recebe um quadro preto próprio antes que a próxima sessão assuma o monitor, em vez de os buffers da sessão serem tirados de baixo da tela, o que algumas placas recusavam e deixava as telas apagadas.
- **O lituano está completo,** CDs e DVDs são montados só para leitura no Arquivos, e as pastas da Nuvem e de rede não congelam mais o desktop.

## Novo na 0.8.8.6

Lançada em 8 de novembro de 2026.

- **Ler em voz alta.** Fala em todo app com texto, ❖Esc para a seleção, um pequeno reprodutor com a onda da voz, Fala ao vivo e uma Voz pessoal, tudo no computador e sem internet (veja *Ler em voz alta* nos recursos).
- **Capturas em todas as telas.** ❖⇧3 salva um arquivo por tela e ❖⇧4 seleciona em todas ao mesmo tempo, com lupa e seletor de cor; T copia o texto da área, lido por um ajudante em sandbox. Toda captura também fica na área de transferência. Desde a 0.8.9.5, as Opções escolhem o que Print Screen faz: a tela inteira, uma área, uma janela, a barra ou nada.
- **Sacudir o ponteiro para achá-lo.** Alguns movimentos rápidos aumentam o cursor por um momento; vem ativado em Ajustes → Mouse e trackpad.
- **Teclado.** As luzes de Caps Lock, Num Lock e Scroll Lock acompanham o teclado, e um usuário que nunca escolheu um layout digita com o do computador em vez de um latino-americano padrão.

## Várias telas, texto nítido

O compositor controla várias telas ao mesmo tempo, estendidas ou espelhadas, e desenha cada uma na sua própria escala: de 100 a 200 % em passos de 25 %, e desde a 0.8.8.6 até 300 % para painéis 4K de notebook, desde que o desktop mantenha pelo menos 1024 × 600 (um painel de 3840 × 2160 a 300 % é um desktop de 1280 × 720); desde a 0.8.9 também oferece 75 % e 80 % para ter mais espaço em telas pequenas. Texto, vetores e imagens são rasterizados na resolução real de cada tela, então um painel 4K a 150 % ao lado de um 1080p a 100 % fica nítido nos dois. Os apps Linux recebem um `wl_output` por tela e o protocolo de escala fracionária, então GTK 4, Qt 6 e Chromium também renderizam com nitidez. Desde a 0.8.5, Ajustes → Telas numera cada tela, Identificar mostra esse número grande no próprio monitor, e uma tela arrastada se encaixa borda com borda sem sobrepor. O menu Janela pode mover uma janela para outra tela, e o Dock pode atribuir um app a uma delas.

**Desligar uma tela (desde a 0.8.10.5).** Ajustes → Telas → **Usar esta tela**: ela fica apagada e as suas janelas vão para outra, como se você a tivesse desconectado. O LordOS a liga de novo depois de 15 segundos se você não confirmar a mudança, e o botão para trazê-la de volta está na mesma página. A última tela ligada não pode ser desligada, e as de login e de bloqueio continuam usando todas. Ainda não foi testado com monitores reais. (#406)

[[shot:1]]

## Limites honestos

- **Placas NVIDIA foram verificadas em apenas sete máquinas.** A composição pela GPU funciona em gráficos Intel reais de 2008 (uma G41) e de 2010 (Ironlake) a 2019 (Whiskey Lake), Skylake, Tiger Lake, Raptor Lake de 2023, Cherry Trail, Braswell e Gemini Lake, e em oito gerações da AMD, do TeraScale 1 (uma Radeon HD 4200) ao RDNA 4, duas delas integradas no processador (um Ryzen 5 5500U e uma Radeon 890M), entre as 48 máquinas dos [relatórios de hardware](https://github.com/lordbasex/LordOS/blob/main/docs/HARDWARE-REPORT.md). Sete placas NVIDIA foram relatadas desenhando a área de trabalho: quatro com o driver livre nouveau do Mesa (uma GT 730 e uma GTX 650 compostas na GPU e fluidas, uma GeForce 210 fluida, e os gráficos de chipset de uma GeForce 8300 compostos na GPU), e três com o driver da NVIDIA: numa RTX 3060 com o driver proprietário o desktop funciona e foi desenhado com a CPU (0.8.8.9), numa GTX 1070 com o driver proprietário 580 foi composto na GPU e roda de forma fluida, e numa RTX 5070 Ti com os módulos de kernel abertos roda de forma fluida. O nouveau do Mesa foi relatado só nessas quatro e o NVK em nenhuma, e ninguém relatou ainda gráficos Intel Ice Lake, Alder Lake ou mais novos que o Raptor Lake (`docs/GPU.md`).
- **O GPU drag, ligado por padrão na 0.8.7, está verificado só em V3D e SVGA3D.** Num Raspberry Pi 5, em arrastos reais, reduz pela metade a CPU da sessão sem carga e leva uma carga de memória de 29 para 35 quadros por segundo. Em qualquer outra GPU só o autoteste o protege, e `LORD_GPU_DRAG=0` o desliga (`docs/GPU.md`).
- **Várias telas foram testadas com duas saídas virtuais e num PC com uma Radeon RX 580 e três monitores** (`docs/DISPLAYS.md`), a máquina em que o autor usa o LordOS todos os dias, instalado direto no computador desde novembro de 2026. Esse PC trouxe o tamanho do cursor por hardware e a tela de login na tela principal escolhida na 0.8.8.6, e na 0.8.8.7 a passagem que mantém os monitores DisplayPort acesos ao bloquear, sair e entrar na sessão. Além dele, [mais 21 máquinas da comunidade](https://github.com/lordbasex/LordOS/blob/main/docs/HARDWARE-REPORT.md) (9 relatórios de hardware e 12 máquinas citadas em outros issues) cobrem gráficos Intel (14) e AMD (mais 3: uma FirePro W6150M, uma RX 7800 XT com dois monitores de 120 Hz e uma RX 9060 XT), de notebooks a tablets x86; ninguém relatou uma placa NVIDIA ainda, e hubs DisplayPort não foram testados.
- **O Raspberry Pi 5 só foi testado com um monitor HDMI.** Desde a 0.8.4.1 a imagem mostra a tela de login e o desktop num monitor HDMI desde o primeiro boot, e o LordBench o mediu assim; dois monitores e 4K ainda não foram testados na placa (`docs/RASPBERRY.md`).
- **No Raspberry Pi 5 um app ocupado ainda reduz pela metade os quadros por segundo do desktop:** cerca de 31 em vez de 60 no teste de desktop do LordBench enquanto todos os núcleos estão ocupados. Com essa carga o chip gráfico leva 14–16 ms por quadro em vez de 1,5, sem reduzir a frequência nem por temperatura; na 0.8.7, uma medição apontou a causa na memória: 28 ms por quadro com quatro núcleos lendo memória, 1,4 ms com quatro núcleos só girando. Quanto disso o compositor pode evitar continua em aberto (`docs/GPU.md`).
- **Os fundos em movimento copiam cada quadro no caminho até a tela.** No Raspberry Pi 5, na tela de login, em 1080p e 60 quadros por segundo, o `lord-media` usou 41 % de um núcleo e o `lord-server` 147 %; um caminho sem essa cópia está planejado para uma versão futura. O decodificador por hardware do Pi 5 lida só com HEVC, então clipes H.264, VP9 e AV1 não tocam ali.
- **Trocar de tema fecha e reabre as janelas do LordOS.** Desde a 0.8.10.2 o que estava sem salvar nelas volta; antes se perdia, sem aviso.
- **Os apps X11 rodam pelo Xwayland desde a 0.8.3** e podem ver uns aos outros, como em qualquer desktop X11. Desde a 0.8.8.8 eles se escalam sozinhos em HiDPI (antes eram nítidos só em 100 %) e aceitam arrastes por XDND, as duas coisas já construídas mas ainda não verificadas na nossa máquina de testes. Os métodos de entrada do LordOS compõem nos apps Wayland, não nos X11 (`docs/WAYLAND.md`).
- **A acessibilidade ainda está quase toda pela frente:** hoje existe um ajuste para "reduzir movimento", um teclado na tela e, desde a 0.8.8.6, ler em voz alta e a Fala ao vivo, e desde a 0.8.8.8 a navegação pelo teclado com um anel de foco; leitor de tela e zoom estão no roadmap, e o alto contraste existe só no Workspaces, desde a 0.8.9.

## Leia o código

- [docs/ARCHITECTURE.md](https://github.com/lordbasex/LordOS/blob/main/docs/ARCHITECTURE.md): as camadas e a política de dependências
- [server/src/kms.c](https://github.com/lordbasex/LordOS/blob/main/server/src/kms.c): modos de tela com ioctls DRM, sem libdrm
- [server/src/input.c](https://github.com/lordbasex/LordOS/blob/main/server/src/input.c): entrada via evdev
- [server/src/gpu/gpu.c](https://github.com/lordbasex/LordOS/blob/main/server/src/gpu/gpu.c): composição opcional na GPU com Mesa
- [server/src/ui/layout.c](https://github.com/lordbasex/LordOS/blob/main/server/src/ui/layout.c) e [server/src/ui/paint.c](https://github.com/lordbasex/LordOS/blob/main/server/src/ui/paint.c): layout e pintura
- [runtime/index.js](https://github.com/lordbasex/LordOS/blob/main/runtime/index.js): o renderizador React para o motor nativo
- [server/src/wl/wl.c](https://github.com/lordbasex/LordOS/blob/main/server/src/wl/wl.c): o compositor Wayland
- [docs/GPU.md](https://github.com/lordbasex/LordOS/blob/main/docs/GPU.md), [docs/DISPLAYS.md](https://github.com/lordbasex/LordOS/blob/main/docs/DISPLAYS.md), [docs/ISO.md](https://github.com/lordbasex/LordOS/blob/main/docs/ISO.md)
