## Em poucas palavras

O LordOS traz quatro apps nativos para suas informações pessoais: **E-mail**, **Calendário**, **Contatos** e **Lembretes**. São apps comuns do LordOS, desenhados pelo mesmo motor que o resto do desktop. O incomum é onde acontece o trabalho arriscado: todo protocolo de rede e todo leitor de dados vindos de fora roda num único processo ajudante trancado, o **`lord-maild`**, que nem tem permissão para abrir uma conexão de rede sozinho.

[[shot:0]]

O e-mail é o caminho mais comum para atacar um computador. Uma mensagem é um documento de um desconhecido: HTML, imagens, anexos, convites. Por isso o LordOS a trata como um pacote aberto numa sala lacrada. Se algo nele for malicioso e tomar conta da sala, ainda assim não consegue chamar ninguém lá fora, não consegue executar nada e não alcança seus arquivos.

[[diagram:mail]]

## O que você ganha

- **E-mail:** três painéis, caixa de entrada unificada, conversas, sinalizadores e seis categorias coloridas que outros clientes também enxergam, assinaturas, rascunhos salvos no servidor, "enviar mais tarde", anexos abertos com seus apps padrão e notificações de e-mails novos. Escreva em texto formatado, markdown ou texto simples.
- **Uma nova janela do E-mail, desde a 0.8.10** (etapa 1 do roteiro do E-mail): um layout de desktop clássico com a aparência própria do LordOS. Busca na faixa de título, barra de comandos, pastas de Todas as contas, cada conta com seu nome e sua cor, Destaques e Outros na caixa de entrada, seções por data, conversas fixadas, sinalizações com data de vencimento, o painel de leitura ao lado, embaixo ou desligado, **Meu dia** com os eventos e tarefas de hoje e de amanhã, Calendário, Contatos e Tarefas dentro da janela do E-mail, **perfis** de contas com seus próprios avisos e uma janela de Ajustes.
- **Pequenas correções do E-mail na 0.8.10.3 (GitHub #449):** Configurações → Aparência → Campo de busca pode levar a busca para a barra de ferramentas, uma linha a menos; *Pergunte à Alma* não aparece mais com a Alma desligada; e *Senha, login e remoção…* em Configurações → Contas volta a abrir o painel de contas, na própria janela de Configurações.
- **Escrever e enviar, desde a 0.8.10** (etapa 2 do roteiro do E-mail): texto formatado editado no lugar e sem marcas (fontes, tamanhos, cores, listas, links, imagens), "De" com o rótulo e a cor de cada conta, várias assinaturas por conta com logo e cartão de contato, modelos, correção automática com suas próprias substituições, **desfazer envio**, **agendar o envio** com fuso horário e uma pasta Agendados (sai na próxima inicialização se o computador estava desligado) e **acompanhamentos** que avisam ou reenviam quando ninguém responde, também com o E-mail fechado.
- **Avisos de golpe, desde a 0.8.10** (etapa 3 do roteiro do E-mail): cada mensagem é verificada por regras fixas no seu computador: o nome de uma marca vindo de um domínio que não é dela, domínios parecidos, SPF, DKIM ou DMARC com falha segundo o seu próprio provedor, respostas que vão para uma caixa gratuita, anexos arriscados, urgência com pedido de dados ou dinheiro. Um aviso diz por quê; links e anexos ficam bloqueados até você escolher *Mostrar mesmo assim*, ou você move para o lixo eletrônico e bloqueia o remetente. Remetentes que passam em todas as verificações ganham o selo *Verificado*.
- **Alma no E-mail, desde a 0.8.10** (etapa 4 do roteiro do E-mail): só no seu computador, a Alma resume uma mensagem, uma conversa ou a caixa de hoje, mostra no seu idioma um e-mail escrito em outro, sugere respostas e responde cada pergunta, e deixa você responder no idioma do remetente depois de ver a tradução e como ela fica de volta. Pergunte à Alma responde perguntas sobre seus e-mails pelo índice local (“quanto paguei de luz este ano?”) e recebe ordens como “arquive as newsletters com mais de 7 dias”: sempre pergunta antes, nunca envia nem apaga nada para sempre, e tudo pode ser desfeito.
- **Contas Microsoft completas, desde a 0.8.10** (etapa 5 do roteiro do E-mail): uma conta Outlook.com ou Microsoft 365 sincroniza nos dois sentidos seus calendários, contatos e listas do To Do, configura no E-mail as respostas automáticas e as regras do servidor, e entrega ao servidor o “enviar depois”, então a mensagem sai na hora com o computador desligado.
- **Regras, respostas automáticas e cancelar inscrição com um clique, desde a 0.8.10** (etapa 6 do roteiro do E-mail): as regras organizam o e-mail novo quando chega (ou quando você toca em Executar agora), e dá para testar uma com os últimos 30 dias ou escrevê-la com palavras (“e-mails de contas@luz.com vão para a pasta Contas”). As contas IMAP enviam suas próprias respostas automáticas enquanto você está fora, nunca para listas de e-mail nem endereços no-reply. Cancele a inscrição de uma lista com um clique e veja em Cuidado da caixa as listas que você nunca abre. O modo foco deixa avisar só o e-mail Prioritário, sempre ou com horário.
- **Ditar, desde a 0.8.10**: numa mensagem nova, você toca Ditar, fala e toca Parar; o que disse fica escrito onde está o cursor, com o Whisper no seu computador, sem internet. O E-mail recebe o texto, nunca o áudio. Precisa de um modelo Whisper de Ajustes → Inteligência artificial → Ouvido, e eles ainda não foram publicados: até lá não dá para ditar. Ler em voz alta lê uma mensagem com a voz do LordOS.
- **Uma faixa de redação, marcadores e painéis, desde a 0.8.10**: uma barra de uma linha ou uma faixa clássica com tabelas, subscrito e sobrescrito, pincel de formatação, emoji, partes rápidas, imagens com texto alternativo, uma tela de desenho, Verificar acessibilidade, mala direta e opções de importância e de confirmação de leitura ou de entrega (o E-mail nunca responde sozinho a uma confirmação de leitura). Fixe mensagens e dê a elas até 38 marcadores com cor e ícone; a Alma pode marcar o e-mail novo se você ligar, e Golpe vem só das verificações do próprio E-mail, nunca do modelo. O painel de pastas e a lista mudam de tamanho e se escondem, e um segundo layout mostra a lista em colunas. Os rascunhos nunca perdem texto: uma cópia selada no seu computador um momento depois que você para de digitar, depois a do servidor, e um salvamento que falha diz por quê. Uma resposta mantém a aparência do original, refeita a partir da cópia segura que o E-mail faz. O E-mail tem a sua própria aparência Clara, Escura ou do Sistema.
- **Calendário:** visões de dia, semana e mês, vários calendários coloridos, locais ou sincronizados por CalDAV, eventos que se repetem e alarmes.
- **Convites** que chegam por e-mail: Aceitar, Talvez ou Recusar. O evento entra no Calendário e a resposta vai para o organizador.
- **Lembretes:** listas, prazos, prioridades, sinalizadores e as visões Hoje / Agendados / Todos / Sinalizados / Concluídos, sincronizados por CalDAV.
- **Contatos:** locais ou sincronizados por CardDAV, com grupos e fotos. O E-mail completa os endereços a partir deles.
- **Contas de calendários e contatos pelos próprios apps** (desde a 0.8.8.4): *Adicionar conta…* no Calendário e nos Contatos adiciona qualquer servidor CalDAV/CardDAV (os contatos podem ter endereço próprio), ou usa um ajuste embutido para um grande provedor cujos calendários e contatos pedem uma senha específica de app. Se o mesmo evento ou contato também mudou em outro dispositivo, a versão do servidor vence e a sua fica guardada neste computador, com uma notificação dizendo onde.
- **Os alarmes tocam com os apps fechados,** porque o ajudante continua rodando durante a sessão.
- **Qualquer conta IMAP e SMTP** funciona. Para alguns provedores muito usados, as configurações do servidor são preenchidas a partir de uma tabela embutida, sem consultar nada online.

[[shot:7]]

[[shot:5]]

[[shot:6]]

## Como funciona

1. **O ajudante já começa trancado.** O `lord-server` inicia o `lord-maild` a partir de um caminho fixo, sem argumentos e com um ambiente mínimo. Antes de ler qualquer coisa da rede, ele carrega as autoridades certificadoras do sistema e se tranca com o mesmo sandbox de ajudante dos outros decodificadores do LordOS: escrita só na sua pasta de cache, sem `socket`, `connect`, `bind`, `execve` nem `fork`, só threads, sem capacidades, com cgroup próprio.
2. **Ele pede cada conexão.** Para alcançar um servidor, ele manda ao `lord-server` um pedido: host e porta. O `lord-server` confere esse destino no seu arquivo de contas e só então conecta e devolve o socket já conectado. Os destinos permitidos são exatamente os servidores IMAP, SMTP e de calendário/contatos das suas contas, mais outros hosts do mesmo domínio na porta 443 quando um servidor de calendário redireciona durante a descoberta.
3. **O TLS é conferido direito.** Toda conexão é verificada contra o repositório de certificados do sistema e o nome do servidor. Um certificado que não passa na verificação nunca é aceito em silêncio: o E-mail mostra o problema e a impressão digital, e só se você apertar *Confiar neste certificado* aquele certificado exato fica lembrado para aquela conta.
4. **O HTML é traduzido, não executado.** O E-mail não usa nenhum motor web (o WebKit roda só no `lord-web`, o processo separado dos apps web opcionais), e não precisa de um. O sanitizador próprio do LordOS transforma o HTML de uma mensagem numa pequena árvore de blocos, tabelas, trechos de texto, imagens e links, e o E-mail a desenha com views nativas. Scripts, estilos, frames, formulários, SVG, mídia, tratadores de eventos e truques de "preheader" escondido são descartados.

## O que você vê e decide

- **As imagens remotas ficam bloqueadas** até você apertar *Carregar imagens* para aquela mensagem ou *Sempre deste remetente*. Mesmo assim, o `lord-server` libera só aqueles hosts de imagem, nas portas 80 e 443, por dez minutos, e recusa qualquer endereço que não seja público (rede local, loopback, metadados de nuvem e similares), conferido no endereço com que ele de fato se conecta. Pixels de rastreamento são contados e nunca exibidos.
- **Links enganosos são marcados** em vermelho com um aviso quando o texto visível parece um endereço mas aponta para outro lugar, ou usa truques como um endereço IP, `user@` ou caracteres parecidos. Clicar mostra o destino real. O E-mail nunca abre um navegador sozinho; você pode copiar o endereço.
- **Rastreamento removido dos links** (desde a 0.8.10): `utm_` e outros parâmetros de rastreamento são retirados e redirecionadores conhecidos são desembrulhados, então o endereço que você copia é para onde o link vai de verdade. Nada é baixado para isso.
- **Os próprios apps são isolados.** Desde a 0.8.2, E-mail, Calendário, Contatos e Lembretes rodam cada um como seu próprio processo isolado, como um app `.lpk` instalado, e chegam ao e-mail e ao chaveiro só por pedidos ao broker permitidos para esses quatro apps e nenhum outro. Desde a 0.8.5, as conexões com os seus servidores de e-mail também saem de um processo próprio, então têm sua própria linha e suas próprias regras em Monitor → Rede.
- **As senhas nunca tocam um arquivo.** O E-mail guarda as senhas das contas no chaveiro do sistema (veja Senhas) e as entrega ao `lord-maild` só em memória. Desde a 0.8.8.6, quando o chaveiro ainda está trancado no boot (com login automático, ou depois que a senha de login foi trocada fora do LordOS), as contas esperam, o aviso do chaveiro aparece uma vez, e cada conta em espera recebe sua senha assim que o chaveiro abre, em vez de o E-mail pedir de novo a cada boot; quando uma senha não pode ser guardada, o E-mail diz por quê. O arquivo de contas guarda servidores, nomes de usuário, assinaturas e impressões digitais de certificados confiáveis, e o código se recusa a gravar uma senha nele.
- **Um agente de IA nunca envia por você** (desde a 0.8.10.2). Com o Mãos, um agente pode escrever uma mensagem e guardá-la como rascunho, mas enviar, agendar, Enviar agora na caixa de saída e a resposta a um convite são recusados à entrada dele em todos os níveis, verificado no `lord-server` sobre o próprio pedido, então um botão, um atalho ou uma linha de menu encontram a mesma regra. Os eventos do calendário com convidados também são seus: um agente não pode salvar, mudar, mover nem apagar um, porque o servidor escreveria para todos os convidados.

[[shot:1]]

[[shot:2]]

## As perguntas do leitor cético

**E se uma mensagem explorar um bug no leitor?** É exatamente o que o projeto supõe que um dia vai acontecer. O leitor roda no `lord-maild`, que não consegue criar sockets, não consegue executar programas e só pode escrever no próprio cache. Os leitores são testados a fundo: 47.467 verificações no `mail-test`, incluindo fuzzing por mutação de MIME, conjuntos de caracteres, o sanitizador de HTML, iCalendar, vCard, XML e as rotinas de sincronização de calendários, além de suítes separadas para a camada de rede e para o conector.

**Um ajudante sequestrado poderia falar com a minha rede local?** Só com os servidores do seu arquivo de contas. As liberações de imagens se limitam a endereços públicos, e a verificação é feita no endereço realmente conectado, então um truque de DNS não consegue redirecioná-lo para o seu roteador.

**O desktop trava enquanto o e-mail sincroniza?** Não. Os pedidos são assíncronos; dentro do ajudante, o trabalho de rede roda numa thread por conta. Medido numa VM de teste: uma pasta com 10.000 mensagens sincroniza em cerca de 2 s e abre a partir do cache local em cerca de 20 ms.

**O login por OAuth é suportado?** Com a Microsoft, sim, desde a 0.8.9.6.3: contas Outlook.com, Hotmail e Live, e contas de trabalho ou escola do Microsoft 365 depois que o administrador da organização aprovar o "LordOS Mail", podem **Entrar com Microsoft** no seu próprio navegador padrão, então o Mail nunca vê sua senha. A resposta do login volta para um pequeno auxiliar em sandbox, `lord-oauthcb`, que escuta só em 127.0.0.1 por no máximo 5 minutos; os tokens ficam na memória do auxiliar de e-mail e no chaveiro do sistema, nunca no JavaScript do desktop, e o Mail os usa para IMAP e SMTP (XOAUTH2). Se a sua organização desativou IMAP ou SMTP para a sua caixa, o Mail avisa. Testado em 29 de novembro de 2026 com duas contas pessoais da Microsoft; uma conta de trabalho ou escola não foi testada. O Gmail ainda precisa de um client ID registrado, então usa senhas de app. Desde a 0.8.9.6.3, Adicionar conta mostra os passos para criá-la no Gmail, no Yahoo e nos outros provedores incluídos assim que você digita o endereço, com um botão **Abrir página** para cada página, e remove os espaços de uma senha de app do Gmail colada. Um grande provedor só permite seus calendários e contatos com OAuth: Adicionar conta mostra esse caso como "ainda não disponível" em vez de pedir uma senha.

[[shot:3]]

[[shot:4]]

## Limites honestos

- **Nenhuma conta de provedor real foi testada.** A VM de teste usou servidores IMAP, SMTP e CalDAV/CardDAV locais, com uma autoridade certificadora de teste. As configurações de provedores embutidas vêm dos valores publicados pelos próprios provedores; o ajuste de calendários e contatos foi testado com um servidor Radicale local e com respostas de teste no formato das do provedor.
- **Ainda não:** editar uma única ocorrência de um evento que se repete, criar calendários ou catálogos de endereços no servidor, conjuntos de caracteres CJK multibyte e IMAP QRESYNC.
- **Entrar com Microsoft** (desde a 0.8.9.6.3) foi testado só com contas pessoais, não com uma de trabalho ou escola; o login por OAuth do Gmail espera um client ID registrado.

## Leia o código

- [server/src/mail/maild.c](https://github.com/lordbasex/LordOS/blob/main/server/src/mail/maild.c): o ajudante `lord-maild` e seu sandbox
- [server/src/mail/mailc.c](https://github.com/lordbasex/LordOS/blob/main/server/src/mail/mailc.c): o conector no `lord-server` que decide quais destinos são permitidos
- [server/src/mail/html.c](https://github.com/lordbasex/LordOS/blob/main/server/src/mail/html.c): o sanitizador de HTML
- [server/src/ui/js_mail.c](https://github.com/lordbasex/LordOS/blob/main/server/src/ui/js_mail.c): `lord.mail`, a API da sessão
- [apps/mail](https://github.com/lordbasex/LordOS/tree/main/apps/mail), [apps/calendar](https://github.com/lordbasex/LordOS/tree/main/apps/calendar), [apps/contacts](https://github.com/lordbasex/LordOS/tree/main/apps/contacts), [apps/reminders](https://github.com/lordbasex/LordOS/tree/main/apps/reminders)
- [server/tests/mail_test.c](https://github.com/lordbasex/LordOS/blob/main/server/tests/mail_test.c): os testes dos leitores e do sanitizador
- [docs/MAIL.md](https://github.com/lordbasex/LordOS/blob/main/docs/MAIL.md)
- **Assinar e criptografar (desde a 0.8.10):** OpenPGP e S/MIME. Suas chaves ficam em Senhas → Sistema → Chaves de e-mail e só um auxiliar isolado as usa (da 0.8.10 à 0.8.10.3 as chaves privadas se perdiam quando o Senhas era bloqueado; são salvas desde a 0.8.10.4); ao escrever você vê Assinado e Criptografado, um cadeado em cada destinatário com chave, e o e-mail criptografado leva a linha do LordOS por dentro e esconde o assunto por fora.
