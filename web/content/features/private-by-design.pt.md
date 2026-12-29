## Em poucas palavras

Um app instalável do LordOS (um pacote `.lpk`) não recebe as chaves da sua casa. Ele roda num quarto só dele, com a porta trancada por fora. Quando precisa de algo, pede ao sistema por uma única portinhola, o **broker**. O sistema confere o que você decidiu e, se você ainda não decidiu, pergunta com um aviso desenhado pelo sistema, não pelo app. Por enquanto só os apps `.lpk` do próprio LordOS podem ser instalados; os de outros autores estão previstos para o LordOS 1.0, e este quarto é o que eles vão receber.

[[shot:0]]

Três ideias fazem a maior parte do trabalho:

- **Isolamento.** Cada app `.lpk` é um processo próprio, trancado com recursos do kernel Linux antes que qualquer código dele rode.
- **Mediação.** Tudo o que toca nas suas coisas (arquivos, câmera, microfone, área de transferência, senhas) passa pelo broker no `lord-server`, que confere a permissão a cada pedido.
- **Sua decisão, guardada onde o app não alcança.** As decisões ficam em `~/.config/lordos/permisos.json`, que os apps isolados não conseguem ver nem escrever.

[[diagram:permission]]

## Quais apps são isolados, exatamente?

Esta é a primeira pergunta que um leitor atento deve fazer, então aqui vai a resposta precisa:

| Tipo de app | Processo próprio | Sandbox (Landlock + seccomp) | cgroup por app | Broker e permissões | Firewall por app |
|---|---|---|---|---|---|
| Apps `.lpk` instalados | sim | sim | sim, com limites de memória e CPU | sim | sim |
| Senhas, Mail, Calendário, Contatos e Lembretes (apps incluídos com processo próprio; os quatro últimos desde a 0.8.2) | sim | sim | sim | sim | sim |
| Outros apps incluídos (Arquivos, Ajustes, Terminal…) | não, rodam dentro do `lord-server` | não | não (contam como "LordOS") | o uso de câmera, microfone e tela é conferido em C | sim, como "LordOS" |
| Apps Linux abertos pelo lançador de apps (apt, a Loja) | sim, um processo comum | **não** por padrão; com "sem acesso aos seus arquivos", namespaces próprios e Landlock | sim, `app-lordos-<id>.scope`, sem limites | **não** | **sim**, mais as restrições que você definir (câmera, microfone, USB, Bluetooth, arquivos, notificações) |
| Programas iniciados pelo Terminal | sim | não | dividem o lugar do Terminal na árvore | não | como "Terminal", com suas próprias regras (desde a 0.8.5; antes, como "LordOS") |
| [Apps web](/features/web-apps/) (desde a 0.8.8.8, com o motor web opcional) | sim, um `lord-web` por app e perfil | o sandbox próprio do WebKit (bubblewrap + seccomp) para os processos de conteúdo web e de rede; o próprio `lord-web` tem o isolamento do Landlock e `no_new_privs`, não o seccomp do LordOS | sim, `app-lordos-lordos-web-<app>.scope`, com limites de memória e CPU divididos pelos perfis do app | sem broker; câmera, microfone, tela, localização e notificações são perguntados pelo LordOS uma vez por app e podem ser revogados em Ajustes → Apps web | sim, uma linha por app |

Ou seja: **os apps Linux não ficam em sandbox por padrão.** Eles rodam como o seu usuário, exatamente como em qualquer sistema Debian, e podem ler sua pasta pessoal. O que o LordOS acrescenta para eles é a atribuição (o Monitor sabe qual app fez cada conexão), o firewall por app aplicado pelo kernel e as restrições que você escolher para um app: sem câmera, sem microfone, sem USB, sem sockets Bluetooth, sem notificações e "sem acesso aos seus arquivos", que a partir da próxima abertura inicia o app em namespaces próprios, com uma pasta pessoal vazia que só tem as pastas dele. Os apps do Flathub (desde a 0.8.9.4) são diferentes: rodam em um sandbox ([apps Flatpak](/pt/features/flatpak/)).

Os apps incluídos fazem parte do código do próprio sistema, revisado junto com ele; a maioria não recebe o isolamento por processo que os pacotes de terceiros recebem. As exceções são Senhas, porque guarda seus segredos, e, desde a 0.8.2, Mail, Calendário, Contatos e Lembretes, porque leem o que chega da internet: cada um roda como seu próprio processo isolado e chega ao e-mail e ao seu chaveiro só por pedidos ao broker permitidos para aquele app e nenhum outro.

## Como o sandbox funciona

O sandbox é código próprio do LordOS (`server/src/sec/sandbox.c`), não bubblewrap, Flatpak nem firejail. Ele usa recursos do kernel diretamente e é aplicado **depois** que o app se conecta ao compositor e ao broker, e **antes** de qualquer linha do código do app ser carregada.

[[diagram:sandbox]]

- **Landlock** limita os arquivos que o processo pode tocar: acesso só de leitura ao próprio pacote, ao runtime compartilhado de apps, às fontes e às bibliotecas; leitura e escrita apenas em `~/.local/share/lordos/appdata/<id>`. Nada mais da sua pasta pessoal, e nada de `/dev`.
- **seccomp-bpf** é uma lista de chamadas de sistema permitidas, aplicada a todas as threads. Chamadas como `ptrace`, `mount`, `bpf`, `execve`, `keyctl` e carregamento de módulos simplesmente não estão nela. O app também não consegue abrir novos sockets Unix, então não alcança sozinho o barramento da sessão, o serviço de impressão nem o socket Wayland.
- **Sem privilégios.** `no_new_privs` é ativado e todas as capacidades são removidas.
- **Um cgroup próprio**, `app-lordos-lpk-<id>.scope`, com limite suave de memória de 192 MB, limite rígido de 512 MB e no máximo um núcleo de CPU. O escopo é criado pelo root (`lord-sessiond`) e pertence a ele, então o app não consegue se mudar para outro lugar.
- **Rede só com permissão.** Sem a permissão `network`, o seccomp recusa criar sockets de internet e o Landlock recusa connect e bind TCP. Com ela (declarada no manifesto **e** permitida por você), eles são liberados, e o firewall por app continua valendo.

**São usados namespaces?** Não para os apps `.lpk`. O `lord-server` roda sem root, e criar um namespace de rede exige privilégios que ele não tem. O projeto usa Landlock, seccomp e cgroups no lugar disso, e deixa o app no namespace de rede da máquina, sob as regras acima. O único lugar em que o LordOS usa namespaces é um app Linux restrito com "sem acesso aos seus arquivos": ele inicia em namespaces próprios de usuário, montagem e PID, sem privilégios, montados por código próprio do LordOS no lançador, então não alcança os sockets da sessão.

O projeto mantém um app de teste propositalmente malicioso (`tests/lpk-evil`). Ele não declara nenhuma permissão e tenta de tudo ao abrir: ler `~/.ssh/id_rsa` e `settings.json`, escrever fora da própria pasta, ler a área de transferência escondido, abrir `/etc/shadow`, abrir um socket, executar `/bin/sh`, `ptrace`, abrir a placa de vídeo. Todas as tentativas são bloqueadas. A suíte de testes do sandbox passa em 14 de 14 verificações para apps, 14 de 14 com rede e 17 de 17 para os ajudantes.

[[shot:1]]

## O que você vê e decide

- **O aviso.** Na primeira vez que um app pede algo, o sistema mostra: *"App" quer usar o microfone — Permitir / Não permitir*. A resposta fica salva para aquele app.
- **Ajustes → Privacidade** lista cada permissão com os apps que a pediram, e os apps integrados que a declaram, com um controle Permitir / Perguntar / Negar.
- **Uma permissão começa permitida** (desde a 0.8.9.5): a tela para o app Capturas integrado, porque apertar Print Screen já é pedir a captura. Se você a puser em Negar em Ajustes → Privacidade, fica assim. As janelas protegidas, como Senhas, continuam ocultas em toda captura, e Capturas se recusa a capturar uma sozinha. Cada campo e aviso de senha é protegido do mesmo jeito, então uma senha nunca é capturada.
- **Indicadores.** Um ponto verde na barra de menus enquanto a câmera está em uso, e um laranja para o microfone. Ao tocar nele, aparece qual app está usando. Desde a 0.8.9.5, uma só pílula verde ao lado do relógio substitui os pontos e a pílula de compartilhamento de tela. Seu ícone diz o que está sendo capturado neste momento (a tela, a câmera, o microfone ou dois deles), não pode ser escondida, e ao tocá-la mostra cada app com Parar de compartilhar e Desativar para este app.
- **Um histórico que você pode apagar e desligar (desde a 0.8.10.5).** Ajustes → Privacidade → **Histórico** cobre o que você abre pela busca e a lista de apps recentes. Ajustes → Bateria apaga o histórico da bateria. Tudo isso fica no seu computador. (#638)

Permissões que um app pode declarar: arquivos, área de transferência, notificações, rede, câmera, microfone, tela, escuta de portas, USB, Bluetooth e apps. Um app não consegue uma permissão que não declarou.

[[shot:4]]

**Em desenvolvimento, para a próxima versão:** cada app que usa o microfone ou a câmera tem a escolha na própria janela de Ajustes, com o nome do que está em uso e um nível ao vivo. O nível só ouve enquanto essa janela está aberta e com a permissão desse app; nada é gravado. Um agente de IA não pode mudar qual é usado, nem ligar a gravação com o microfone.

## As perguntas do leitor cético

**Dá para contornar o aviso?** Não pelo app isolado. O aviso é desenhado pela sessão, fora da janela do app. A resposta chega diretamente ao `lord-server`, e o broker lê a decisão salva, em C, a cada pedido. O arquivo de decisões fica fora do que o Landlock deixa o app ver, e o `lord.fs` se recusa a escrevê-lo. Um app até poderia desenhar um diálogo falso dentro da própria janela, mas clicar nele não muda nada. A brecha, sendo honesto: um app Linux, que por padrão não tem sandbox e roda como você, poderia editar o `permisos.json` como qualquer outro arquivo da sua pasta pessoal, a menos que esteja restrito com "sem acesso aos seus arquivos".

**Existe "Permitir uma vez" ou "Permitir sempre"?** Hoje o aviso oferece Permitir e Não permitir, e a decisão fica lembrada até você mudá-la em Ajustes. Ainda não há "permitir uma vez" para as permissões dos apps.

**O app recebe só o arquivo que eu escolho?** Sim. Para abrir ou salvar, um app isolado chama o diálogo de arquivos do sistema. O `lord-server` o desenha (o "powerbox"), abre o arquivo que você escolheu com as suas permissões e passa ao app **só aquele descritor de arquivo**. O app nunca vê a pasta nem o resto do disco. Nenhuma permissão extra é necessária, porque escolher o arquivo já é o consentimento.

[[shot:2]]

**Como a câmera e o microfone são mediados?** O app nunca abre o dispositivo.
- *Microfone:* o `lord-server` abre o fluxo de captura do PipeWire e escreve o áudio num anel compartilhado; o app recebe uma cópia **somente leitura** dele.
- *Câmera:* o `lord-server` abre `/dev/videoN` e o entrega só ao ajudante de mídia em sandbox, o `lord-media`, que decodifica os quadros num anel compartilhado e selado. O app recebe um mapeamento somente leitura e precisa confirmar cada quadro; o `lord-server` valida cada confirmação (geração, posição, ritmo). Fotos e vídeos vão para um arquivo que você escolhe no diálogo de salvar do sistema.

[[diagram:camera]]

**Dá para revogar permissões com o app aberto?** Sim, para a câmera e o microfone: colocar qualquer um deles em Perguntar ou Negar em Ajustes corta na hora. No caso da câmera, o `lord-server` encerra o processo `lord-media` do app (testado: some em até 0,5 s); no do microfone, fecha o fluxo do PipeWire. Verificações como a da área de transferência valem a partir do próximo pedido. A permissão `network` é decidida quando o app inicia, então uma mudança vale no próximo lançamento; para tirar da rede um app que já está rodando na hora, use o botão do firewall no Monitor.

[[shot:3]]

**Posso garantir que um app nunca receba a câmera, peça o que pedir?** Sim: restrinja-o em Ajustes → Privacidade → Rede dos apps. Uma restrição do firewall vence as permissões: o app é recusado sem aviso mesmo que você o tenha permitido antes, e restringir um app em execução tira dele a câmera e o microfone na hora. Para os apps isolados, o broker aplica as oito restrições (câmera, microfone, tela, USB, arquivos, área de transferência, Bluetooth, notificações).

**E os apps que precisam de mais privilégios?** Não há como um app `.lpk` obter root ou capacidades extras. Tudo no LordOS que precisa de root passa por uma lista fechada de ações validadas (`server/src/admin.c`), e o JavaScript não consegue executar comandos arbitrários. Os apps Linux se comportam como em qualquer sistema Debian: se um programa precisa de `sudo`, você mesmo o executa no Terminal.

## O LordOS verifica o próprio código antes de executá-lo

Desde a 0.8.2, cada pacote de código que o LordOS executa como próprio (os temas com o shell e cada app nativo, a tela de login, o hospedeiro dos apps isolados e os apps do sistema que rodam como processo próprio) está listado com seu SHA-256 num manifesto assinado com a chave de versões do LordOS (Ed25519). O `lord-server` confere a assinatura com a chave pública compilada nele, e o hash de cada pacote a partir da mesma leitura com que o carrega, então não há um intervalo para trocar o arquivo. Um pacote que não confere não é executado: o desktop passa para outro tema e avisa, ou mostra uma tela de recuperação que explica como repará-lo, nunca uma tela em branco. Sobre o LordOS mostra "Verificado", ou "Compilação de desenvolvimento" para uma árvore de desenvolvimento sem assinatura. Isso protege contra alterações feitas por processos que não são root e contra modificação offline; o root ainda pode substituir o próprio `lord-server`, o que uma fase posterior (fs-verity, imagens A/B) deve cobrir.

## Confira no seu próprio computador (desde a 0.8.5)

Desde a 0.8.5, **Informações do sistema** (Sobre o LordOS → Relatório do sistema…) tem uma aba Verificações que testa estas afirmações no computador à sua frente: o servidor gráfico sem root, o Landlock, o firewall por app, o código verificado, a área de trabalho remota fechada quando está desligada, os escopos dos apps nas mãos do sistema. Cada verificação diz se o mecanismo só foi encontrado *configurado* ou se foi de fato *testado*. **Testar** inicia o Teste do isolamento, um app de teste oculto que começa exatamente como qualquer app isolado e tenta, dentro do mesmo sandbox, o que não deve conseguir fazer: os seus arquivos e os do sistema, sockets, `ptrace`, um namespace de usuário, `mount`, `exec`, sair do seu escopo. Ele também tenta o que o sandbox dos decodificadores deve recusar, e pede ao broker coisas que ele deve negar. O teste nunca recebe uma permissão nem acesso à rede, e nada é enviado a lugar nenhum.

[[shot:6]]

## Os ajudantes que leem dados não confiáveis

Arquivos vindos de fora são a porta de entrada clássica. O LordOS os abre em pequenos processos separados, trancados com ainda mais rigor que os apps: `lord-doc` (PDFs, arquivos compactados, fontes), `lord-media` (vídeo, música, fotos, câmera), `lord-maild` (e-mail, calendários, contatos) e `lord-vault` (senhas). Eles não têm rede, não conseguem criar sockets, não conseguem executar programas e só podem criar threads, não processos. Eles não abrem caminhos: o `lord-server` abre os arquivos e os passa como descritores. Se o seccomp não puder ser aplicado, o ajudante encerra em vez de rodar sem confinamento. Um PDF malicioso pode derrubar o `lord-doc`, mas não o desktop. Desde a 0.8.5 o `lord-fetch` (as listas de bloqueio do firewall) e o `lord-tls` (o HTTPS da Loja) são trancados da mesma forma e também não conseguem criar sockets: só recebem uma conexão que o `lord-server` ou a Loja abriu para eles. Desde a 0.8.7 o `lord-lan` lê da mesma forma o que volta da rede local para Arquivos → Rede, sem sockets nem arquivos, e o `lord-rdesk`, a conexão do Remote Desk, fica isolado assim que conecta: sem sockets novos e sem programas. O `lord-bench` do LordBench (desde a 0.8.6) roda seus testes sob o mesmo confinamento. Desde a 0.8.8.7 o `lord-sftp` fala SFTP para o modo Arquivos do Terminal por um canal da própria conexão ssh da aba, e o `lord-sql` fala o protocolo do MySQL para cada conexão do Bancos de dados; os dois são trancados da mesma forma, sem sockets próprios e sem caminhos. O scanner do Limpeza, `lord-clean` (desde a 0.8.7), e o ajudante de tela do Machines, `lord-vmdisplay` (desde a 0.8.8.5), são trancados da mesma forma, e desde a 0.8.8.8 o `lord-screencast` envia a um app Linux a tela ou a janela que você escolheu compartilhar: ele recebe as conexões do PipeWire já abertas pelo `lord-server` e só acrescenta temporizadores ao confinamento dos ajudantes. Na 0.8.9 entram mais dois: o `lord-stream`, o player de câmeras, transmissões e TV, é o único ajudante com rede, e só sockets de internet (sem sockets locais, sem programas, sem arquivos seus), numa linha própria do firewall, e verifica o certificado do servidor nas transmissões e listas https (não no rtsps, que a biblioteca de mídia não consegue verificar); e o `lord-hidpp` lê a bateria de mouses e teclados Logitech: abre só esses dispositivos, abre mão do único grupo que permite abri-los e se tranca antes de perguntar qualquer coisa a eles, e só pela bateria.

## Janelas protegidas

Uma janela pode ser marcada como protegida. A de Senhas é. Nas capturas de tela do LordOS, nas gravações de tela, nas miniaturas, na área de trabalho remota e no compartilhamento de tela ela sai como um quadro cinza opaco com um cadeado e as palavras "Janela protegida", exatamente onde a janela está, enquanto o monitor de verdade a mostra normalmente (até a 0.8.9.5 saía preta). Desde a 0.8.9.6, um app pode abrir uma janela protegida desde o primeiro quadro, e Máquinas protege as janelas de uma máquina com o perfil de anonimato e não guarda nenhuma imagem dela no disco. Os apps Linux não conseguem copiar a tela por conta própria: o compositor não oferece a eles nenhum protocolo de captura. Desde a 0.8.8.8 um app pode pedir pelo portal ScreenCast do LordOS, e só é compartilhada a tela ou a janela que você escolher no seletor do LordOS, enquanto um indicador com Parar fica na tela; as janelas protegidas continuam ocultas e um app com a captura de tela restrita é recusado sem pergunta. Os apps X11 (pelo Xwayland desde a 0.8.3) só veem uns aos outros, nunca os apps Wayland, a tela do LordOS ou Senhas, e um app restrito também tem o dispositivo de framebuffer negado.

[[shot:5]]

## Um agente de IA no seu desktop, com a sua permissão (desde a 0.8.9.6.2)

Desde a 0.8.9.6.2: **Mãos** deixa um agente de IA como o Claude Code usar o desktop do LordOS como o Claude in Chrome usa um navegador. Ele se conecta pelo `lordos-mcp` (`claude mcp add -s user lordos-mcp -- lordos-mcp`), que fala com o `org.lordos.Hands1` do `lord-server` no barramento de sessão. Em vez de adivinhar pelos pixels, o agente lê a árvore da interface do próprio LordOS: cada botão, campo, menu e linha com o seu papel, nome, estado e uma `ref` estável. Ele pode listar as janelas, abrir apps e arquivos, clicar, digitar, rolar, tirar capturas, definir o valor de um campo, ler o log de um app e gravar um GIF. Nenhuma ferramenta executa código, e os seus cliques e teclas passam pelo próprio caminho de entrada do `lord-server`, nunca pelo `/dev/uinput`.

- **Desligado até você ligar**, em Ajustes → Inteligência artificial → Mãos, só para esta sessão.
- **Cada programa pergunta antes.** Um aviso do sistema mostra o nome e o caminho do programa que ele informa, marcados como não verificados, com Esta sessão ou Negar. Só o seu mouse e o seu teclado reais o respondem.
- **Você vê e para.** Enquanto um agente trabalha, cada tela mostra "Claude Code está usando o seu computador" com Parar; **Ctrl+Alt+Esc** para todos os agentes e desliga o Mãos. Bloquear a tela também o para, e quando você mexe no mouse ou no teclado o agente espera 3 segundos.
- **Você o vê trabalhar.** O agente tem o próprio cursor violeta, com o nome que ele dá ("informado", sem verificação). No modo *humano*, o padrão, ele desliza até cada botão, para e só então clica, e digita no ritmo de uma pessoa; o modo *máquina* age na hora e só pisca onde cai (Ajustes → Inteligência artificial → Mãos → Movimento do agente). O seu ponteiro nunca se move por ele. Desde a 0.8.9.6.3, o cursor do agente fica na tela onde agiu por último enquanto o agente está no controle, mais apagado enquanto espera, e só sai quando a sessão termina.
- **Lista opcional** ("Só estes apps"), limites de ritmo e um log do que ele fez em palavras fechadas, nunca o seu texto.
- **Nunca ao seu alcance:** os avisos de permissão, do chaveiro, de senha e de administrador, os campos de senha, as janelas protegidas, Ajustes → Inteligência artificial → Mãos, as confirmações destrutivas, a Loja, as páginas de Atualizações, Compartilhamento e Sessão, a tela de bloqueio e a de login. As capturas as mostram em preto. Privacidade, Usuários, Rede, Nuvem, Apps web, Cópias e Discos também ficam fora do seu alcance, a menos que você empreste essa única janela (abaixo).
- **Ele passa a vez para você** (desde a 0.8.9.6.3). Quando um passo é só seu (entrar numa página web, uma senha, uma página só da pessoa como Cópias ou Ajustes → Rede), o agente faz tudo até ali, mostra um cartão "Sua vez" com passos curtos e uma marca no controle que você deve tocar, e continua sozinho quando você toca em Pronto ou ele vê o passo feito. Você também pode **emprestar uma janela** a ele ("Deixar o Claude preparar esta janela"): ele preenche os campos ali, mas nunca vê senhas nem toca no botão final, que fica marcado para você; a janela volta a ser sua quando muda de página, fecha ou o tempo acaba.
- **O e-mail só sai quando você o envia** (desde a 0.8.10.2). Em todos os níveis, Controle total incluído, um agente não pode enviar uma mensagem, agendá-la, tirá-la da caixa de saída nem responder um convite: ele pode escrever a mensagem e guardá-la como rascunho, e quem toca em Enviar é você. Também não pode salvar, mudar nem apagar um evento do calendário que tem convidados, porque o servidor dele escreveria para todos; os eventos sem convidados continuam como antes.
- **O que ele não pode prometer:** os programas que rodam como você são uma só fronteira de confiança em qualquer desktop; o LordOS não diz distinguir um Claude Code real de um programa que diz ser um, e por isso mostra o nome como informado e pergunta a você.
- **Teste um app sem tocar no seu desktop:** `lordos-mcp --headless notes` inicia um desktop privado que ninguém vê, com arquivos de exemplo, apagado ao terminar.

**Desde a 0.8.10**, parte do que está acima muda. O Mãos pode ficar ligado até você desligá-lo; ligar, desligar e mudar o que um agente pode fazer pedem a sua senha de login, digitada num campo cujo texto nunca chega ao JavaScript. Cada agente tem um nível que você define: Somente leitura, Seguro, Perguntar (tudo o que é arriscado, como digitar num terminal, espera o seu sim) ou Controle total. Em nenhum nível um agente alcança campos de senha, o app Senhas, os avisos, a tela de bloqueio, Ajustes → Privacidade e Compartilhamento (que não são mais emprestados), os ajustes do próprio Mãos, a câmera ou o microfone; a Câmera, o LordOS Studio e o Gravador são só seus, e um desktop de testes não tem câmera nem microfone. Em vez de um registro curto, cada ação vai para uma trilha de auditoria que você lê, filtra e exporta em **Registros → “Alma - Mãos”**, com o motivo que o agente deu, marcado como não verificado; o que um agente digita só é guardado se você ligar “Registrar o que os agentes digitam”. Depois de 20 segundos de silêncio a faixa do agente encolhe para uma pílula; depois de Parar, o Mãos fica em pausa até você tocar em **Retomar**. Um agente fica sabendo do que aconteceu por eventos fechados (uma janela abriu, o e-mail sincronizou, uma nota foi salva), nunca um título ou um texto, e pode ler e usar os apps isolados do próprio LordOS, como E-mail e Calendário. A Alma também pode agir pelo Mãos, perguntando antes de cada passo, e Ajustes → Inteligência artificial → Mãos agora é uma coluna com uma página por agente, as habilidades dos apps (mostradas como Markdown) e a trilha de auditoria.

**Desde a 0.8.10.2:** enquanto está aberto um menu que tem algo que só você pode escolher (Esvaziar Lixo, Apagar definitivamente, e Parar o Android, se você ativou os apps Android), o `lord-server` recusa toda tecla que um agente manda, e um menu ou painel que não diz o que é também as recusa, então nada depende de um tema marcá-lo. O campo de busca do lançador e da Busca é a única exceção, e ali o Enter de um agente é recusado quando o resultado destacado é um que só você pode executar. Um agente não pode encerrar a sessão, reiniciar nem desligar o computador em nenhum nível, Bloquear tela na Busca é final para ele, e também todo resultado da Busca que abre uma página ou um app que só você usa (a Loja, Senhas, Cópias de segurança, Ajustes → Rede…); se a digitação de um agente destacou um resultado assim, o seu próprio Enter espera até você fazer outra coisa. Os temas oficiais, incluindo o skin do Arquivos do Luna, trazem essas marcas, e a trilha de auditoria guarda qual modo de tecla foi usado e para qual superfície do shell foi uma tecla.

Ele é verificado pelo `build/hands-test` (608 verificações), pelo `hands_model_test.mjs` (95) e por um teste de ponta a ponta com 153 verificações num desktop sem tela (importar um arquivo no Notas, um aviso de permissão recusado, o Parar do aviso, o diálogo de confiança de um tema recusado).

## Limites honestos

- **Os apps Linux não têm sandbox por padrão.** Para eles valem as regras de rede, a atribuição e as restrições que você definir; as restrições não cobrem a área de transferência, o Bluetooth através do BlueZ no barramento do sistema, o barramento do sistema em geral nem programas iniciados fora do lançador de apps.
- **Até a 0.8.10.4, qualquer som reproduzido também abria o microfone,** e a pílula verde não mostrava: o que ele captava ia só para o filtro de ruído do LordOS Studio, neste computador. Desde a 0.8.10.5 ele só abre enquanto algo grava. Depois de atualizar, reinicie o computador: até lá fica como antes. A pílula mostra o que os apps Linux capturam desde a 0.8.9.5, também quando abrem diretamente a câmera (desde a 0.8.9.6.2) ou a placa de som (desde a 0.8.10.5).
- **O broker ainda não cobre tudo.** Permissões como Bluetooth ou abrir outros apps podem ser declaradas, mas não há chamada do broker para elas, então um app isolado simplesmente não consegue fazer essas coisas.
- **A falta de um recurso do kernel enfraquece o sandbox dos apps sem alarde.** Se faltar o Landlock ou um controlador de cgroup, os apps iniciam mesmo assim, com um aviso no log. Já os ajudantes se recusam a rodar sem seccomp.

## Leia o código

- [server/src/sec/sandbox.c](https://github.com/lordbasex/LordOS/blob/main/server/src/sec/sandbox.c): Landlock, seccomp, capacidades, regras de rede
- [server/src/sec/brokersrv.c](https://github.com/lordbasex/LordOS/blob/main/server/src/sec/brokersrv.c): o broker, lado do servidor
- [server/src/sec/perms.c](https://github.com/lordbasex/LordOS/blob/main/server/src/sec/perms.c): permissões por app
- [server/src/sec/brokercam.c](https://github.com/lordbasex/LordOS/blob/main/server/src/sec/brokercam.c): a câmera para apps isolados
- [server/src/sec/restrict.c](https://github.com/lordbasex/LordOS/blob/main/server/src/sec/restrict.c): as restrições do firewall no broker
- [server/src/sec/cgroup.c](https://github.com/lordbasex/LordOS/blob/main/server/src/sec/cgroup.c) e [server/src/remote/cgsup.c](https://github.com/lordbasex/LordOS/blob/main/server/src/remote/cgsup.c): escopos dos apps que pertencem ao root
- [server/src/app/appclient.c](https://github.com/lordbasex/LordOS/blob/main/server/src/app/appclient.c): o processo do app isolado
- [sdk/privacy.js](https://github.com/lordbasex/LordOS/blob/main/sdk/privacy.js) e [sdk/powerbox.jsx](https://github.com/lordbasex/LordOS/blob/main/sdk/powerbox.jsx): avisos e o diálogo de arquivos
- [server/tests/sandbox_test.c](https://github.com/lordbasex/LordOS/blob/main/server/tests/sandbox_test.c) e [tests/lpk-evil](https://github.com/lordbasex/LordOS/tree/main/tests/lpk-evil): os testes
- [docs/PRIVACY.md](https://github.com/lordbasex/LordOS/blob/main/docs/PRIVACY.md)
- [docs/HANDS.md](https://github.com/lordbasex/LordOS/blob/main/docs/HANDS.md): o projeto do Mãos (um agente de IA no desktop, desde a 0.8.9.6.2)
