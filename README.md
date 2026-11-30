# FixCaptions

Substitui visualmente os botões de minimizar, maximizar/restaurar e fechar de todas as
janelas do Windows 11 por botões no estilo do GNOME 47 / libadwaita 1.6, o ambiente
gráfico padrão do Rocky Linux 10.

Projeto totalmente criado por I.A., com o [Claude Code](https://claude.com/claude-code).

![image](https://github.com/vigotecnologia/FixCaptions/Captura de tela 2026-11-30 084746.png)
![image](https://github.com/vigotecnologia/FixCaptions/Captura de tela 2026-11-30 084813.png)
![image](https://github.com/vigotecnologia/FixCaptions/Captura de tela 2026-11-30 084954.png)

## Compilar

```
build.bat
```

É preciso ter o Visual Studio com a carga de trabalho "Desenvolvimento para desktop com C++".
O executável é gerado em `bin\FixCaptions.exe`.

O ícone (`res\app.ico`) é desenhado por `tools\make_icon.ps1`: uma janela com barra de título e os
três botões GNOME, ou só as três bolinhas nos tamanhos pequenos. Para mudar o desenho, edite o
script e rode `powershell -File tools\make_icon.ps1` antes de compilar.

## Usar

Execute `bin\FixCaptions.exe`. Um ícone aparece na bandeja do sistema, com as opções
**Pausar** e **Sair**. Para iniciar junto com o Windows, coloque um atalho do executável
em `shell:startup`.

Para que os botões também apareçam em janelas de programas executados como administrador
(Gerenciador de Tarefas, Editor do Registro, prompts elevados etc.), o FixCaptions precisa rodar
como administrador. O Windows (UIPI) bloqueia mensagens de um programa comum para essas janelas.
Use o menu da bandeja **Executar como administrador**, que reinicia o app elevado após confirmar
no UAC. Para iniciar elevado com o Windows sem a confirmação do UAC, crie uma tarefa agendada
num prompt de administrador:

```
schtasks /Create /TN "FixCaptions" /SC ONLOGON /RL HIGHEST /TR "\"C:\Trabalho\Claude\FixCaptions\bin\FixCaptions.exe\""
```

O app não altera os **Efeitos de transparência** (Configurações › Personalização › Cores)
nem os **Efeitos de animação** (Configurações › Acessibilidade › Efeitos visuais) do Windows.
Eles ficam como o usuário configurou.

Ao iniciar, o app desliga a opção **Animar janelas ao minimizar e maximizar** (Opções de
desempenho › Efeitos visuais, em `SystemPropertiesPerformance.exe`). A mudança é gravada no
perfil do usuário e continua valendo depois que o app é encerrado.

## Fidelidade ao GNOME

- Ícones: transcritos dos SVGs `window-*-symbolic` do adwaita-icon-theme 47, em uma grade de 16×16.
- Círculos flat de 20 px: só preenchimento sólido, sem contorno nem relevo.
- Distância de 37 px entre os botões. Em janelas inativas tudo fica com opacidade 0,5, como no
  estado *backdrop*.
- Personalizações em relação ao GNOME padrão:
  - Botão de fechar vermelho suavizado: `#d95c5c` normal, `#e06e6e` com o mouse em cima e
    `#c44e4e` pressionado. O X é branco.
  - Apps Win32 clássicos (barra de título desenhada pelo Windows, com o conteúdo começando
    abaixo dela): o fechar fica como os outros botões, só o X em repouso, e o fundo vermelho
    aparece com o mouse em cima ou ao clicar. Nesses apps o X é 25% maior
    (`kClassicCloseScale`). Os ícones ficam alinhados à direita: a distância do círculo até a
    borda direita é a mesma do topo da janela até o círculo, mais 3 px
    (`kClassicExtraRight`). Nos apps modernos (conteúdo sob a barra de título), o fechar
    continua sempre vermelho.
  - Minimizar, maximizar e restaurar sem fundo em repouso, só o símbolo. A bolinha cinza aparece
    com o mouse em cima (31% da cor do texto) e ao clicar (42%). O libadwaita usa 10%, 15% e 30%. As constantes `kAlpha*` e `kClose*` no
    topo de `src\main.cpp` ajustam essas cores.
  - Símbolos com traço de 1,4 px a 100% de escala (`kGlyphStroke`). O Adwaita usa 2 px. O X do
    fechar tem duas diagonais com +20% de espessura, para o mesmo peso visual.
  - Restaurar com duas "páginas" sobrepostas, em vez do quadrado menor do Adwaita.
- Diagnóstico: se a variável de ambiente `FIXCAPTIONS_LOG` apontar para um arquivo, o app
  registra nele como e quando foi encerrado.
- Botões desabilitados no Windows são omitidos, como o GNOME faz.

## Como funciona

O programa não injeta DLLs e não altera arquivos do sistema. Ele acompanha as janelas com
`SetWinEventHook` e localiza os botões originais via `WM_NCHITTEST`, usando
`DWMWA_CAPTION_BUTTON_BOUNDS` como alternativa. Sobre cada área de botões coloca uma janela
em camadas, com alfa por pixel, logo acima da janela alvo. Os cliques viram `WM_SYSCOMMAND`.

- **Centralização vertical:** a altura real da barra de título é medida pela cor da barra logo
  à esquerda dos botões. Isso vale para apps cujo conteúdo se estende sob o título, como Explorer,
  Bloco de Notas, apps UWP e Chrome. Nas janelas clássicas, a altura usada é a dos botões do DWM.
- **Animações do Windows desligadas nas janelas cobertas** (`kDisableWindowAnimations`):
  maximizar, restaurar, minimizar e fechar ficam instantâneos. As animações mostravam uma
  "foto" da janela com os botões originais, e os botões GNOME apareciam na posição final antes
  de a janela chegar lá. Elas são religadas quando o app é pausado ou encerrado pelo menu
  **Sair**. Se o processo for encerrado à força (ex.: Gerenciador de Tarefas), as janelas
  já abertas ficam sem animação até serem fechadas.
- **Posição dos botões por estado:** o app guarda onde ficam os botões com a janela normal e
  maximizada, e ao trocar de estado usa a posição já conhecida na hora.
- **Gerenciador de Tarefas** (classe `TaskManagerWindow`): a barra de título dele é bem mais alta
  que a dos outros apps. Em vez de centralizar, os ícones ficam a 19,5 px do topo (na escala de
  100%), a mesma altura em que aparecem centralizados nos apps WinUI comuns, como o WhatsApp
  (`kTaskManagerIconCenter`). Os demais apps continuam centralizados.
- **Abertura de apps:** a animação de abertura é desligada no instante em que a janela é criada
  (`EVENT_OBJECT_CREATE`), antes de ela aparecer. Nos apps Win32 clássicos, logo depois de
  aparecer a janela é ativada e sobe na ordem Z, passando por cima do overlay. Por um quadro,
  os botões originais apareciam. Por isso, quando um app clássico abre, o overlay fica "sempre
  no topo" por 400 ms (`kShowPromoteMs`) e depois volta à posição normal, logo acima da janela. A posição dos botões, a altura real da barra
  de título (usada para centralizar os ícones) e as cores da barra ficam guardadas por programa, então as próximas janelas do mesmo app já surgem com os botões GNOME
  no lugar e na cor certa. Na primeira janela de um programa desconhecido, o app usa na hora a
  área informada pelo Windows e só faz a medição precisa ~250 ms depois. A medição testa a cada
  3 px e refina só nas transições.
- **Leitura da cor sem sombras:** a cor (e a altura) da barra não é lida quando o ponto de
  leitura está perto de uma janela que fica à frente: a menos de 48 px dos lados e de baixo
  (`kShadowMargin`) ou 36 px de cima (`kShadowMarginUp`). A sombra dessa janela escurece a
  barra, e o fundo dos ícones ficava mais escuro que a barra, por exemplo no Explorer inativo
  atrás de outra janela. Nesse caso a cor é lida em outro ponto livre da barra, mais à
  esquerda e perto do topo. Enquanto uma janela não tem leitura própria, usa a cor lida em
  outra janela do mesmo programa.
- **Leitura da cor sem ícones do app:** alguns apps desenham ícones colados aos botões, como o
  Visual Studio Installer (tema e feedback). Um pixel só, ao lado dos botões, caía na borda
  suavizada de um ícone, e o fundo saía cinza numa barra branca. Por isso a cor é lida numa faixa
  de 40 px à esquerda dos botões (`kSampleSpan`): vale a cor predominante, tirada da coluna mais
  próxima dos botões que não tem ícone nem texto na altura deles. A altura da barra é medida
  nessa mesma coluna. Se o mouse estiver perto dessa faixa, a leitura é adiada, para não pegar
  o hover de um botão do app.
- **Botões desenhados pelo app** (WPF com `WindowChrome`, como o Visual Studio Installer): o
  hit-test devolve `HTCLIENT` nos botões, e a área informada pelo DWM é a dos botões nativos
  ocultos, mais baixa e mais larga que a dos visíveis. Os ícones ficavam acima do centro, e o
  overlay cortava o hover dos ícones do app vizinhos aos botões (tema e feedback), deixando uma
  faixa dele à mostra embaixo. Nesses apps a altura real vem do hit-test (os botões são área
  cliente e logo abaixo a barra volta a ser `HTCAPTION`), e a largura é a dos botões padrão do
  Windows 11, 46 px cada (`ClientDrawnButtons`).
- **Office maximizado** (Word, Excel, PowerPoint...): esses apps desenham os próprios botões (o
  hit-test devolve `HTCAPTION`), e com a janela maximizada a área dos botões informada pelo DWM
  começa na borda escondida, 8 px acima da tela, ficando com só 22 px visíveis. A barra deles
  tem 48 px, e a medição da altura procurava a base só até 24 px abaixo dos botões (46 px). Os
  ícones ficavam acima do centro e o hover dos botões originais aparecia embaixo do overlay.
  Agora a leitura da barra usa só a parte visível da área dos botões, e o limite de busca da base
  compensa o trecho escondido.
- **Apps UWP** (Configurações, Microsoft Store, Calculadora...): todos ficam dentro de janelas
  do mesmo processo (`ApplicationFrameHost.exe`, classe `ApplicationFrameWindow`). Para as
  alturas e cores guardadas, o programa é o app hospedado (dono da `CoreWindow` filha). Assim a
  altura da Store não vai para as Configurações e vice-versa. Como o app hospedado só aparece
  alguns instantes depois de a janela ser criada, a altura também é gravada pelo título da
  janela. A janela nova já encontra a altura certa e os ícones não se movem. A altura guardada
  vale mesmo enquanto a área dos botões ainda é a provisória do Windows. Uma janela UWP sem
  título nem app identificado não lê nem grava nada nos caches e usa a linha de título padrão
  de 48 px. Quando a barra não tem borda visível
  (conteúdo da mesma cor, como nas Configurações), a linha de título UWP padrão de 48 px é usada
  para centralizar (`kUwpCaption`). Assim os ícones ficam alinhados com a caixa de pesquisa.
- **Cor na abertura:** muitos apps abrem com uma cor (as Configurações abrem brancas) e só
  alguns centésimos de segundo depois passam ao Mica, com uma transição. Nos primeiros 2,5 s de
  uma janela nova (`kFollowMs`), o fundo dos ícones acompanha a cor atual da barra a cada
  ~16 ms (um pixel ao lado dos botões, livre de outras janelas e sombras). Depois, até 10 s
  (`kFollowSlowMs`), a cada 200 ms: o WhatsApp passa por preto e cinza-escuro e só chega à
  cor final ~3 s depois de abrir. No fim, uma leitura normal grava a cor final nos caches.
- **Altura da barra durante a abertura:** enquanto carrega, o WhatsApp não mostra a linha
  abaixo do título. Uma medição sem borda é inconclusiva: se a altura do programa já é
  conhecida, ela é mantida (`KnownCaption`). Nos primeiros 10 s de uma janela nova, uma medição
  diferente da conhecida também não move os ícones nem vai para o cache.
- **Apps de pacote (Microsoft Store):** os caches por programa ignoram a versão na pasta
  `WindowsApps` (`StripPackageVersion`), e as medidas continuam valendo após atualizações.
- **Área dos ícones sem frestas:** a área dos ícones vai do topo da janela até a borda direita,
  sem espaço acima dos ícones. Nos apps UWP, a área dos botões informada pelo Windows começa 5 px
  abaixo do topo, onde fica a zona de redimensionar, e o mouse nessa faixa acendia o botão
  original (o fundo vermelho do fechar antigo). A borda de 1 px do Windows 11 e o canto fora do
  contorno arredondado ficam sob pixels quase invisíveis (opacidade 1/255). Eles não alteram a
  borda nem o contorno, mas recebem o mouse no lugar da janela. O fundo dos ícones fica por
  dentro da borda, recortado pelo contorno. Nessas bordas o overlay pergunta à janela o que há
  ali (`WM_NCHITTEST`). Se for uma zona de redimensionar, mostra o cursor correspondente e
  repassa o arraste para a janela (`SC_SIZE`), e o redimensionamento continua funcionando.
- **Ícones já na posição final:** a altura real da barra de título medida em cada programa
  (por escala e por estado normal/maximizado) fica guardada só na memória, enquanto o app roda.
  Nada é gravado em disco. Toda janela ainda não medida, como uma janela nova, usa essa
  altura. Assim os ícones aparecem já centralizados, sem descer alguns pixels depois. Só a
  primeira janela de cada programa após iniciar o app, ou o primeiro maximizar dela, ainda se
  ajusta uma vez.
- **Ícones só depois do alinhamento:** os ícones só aparecem quando o alinhamento vertical está
  calculado, para não se moverem depois de exibidos. Para isso, a área dos botões precisa ter
  sido medida (não vale a provisória do Windows), e a altura real da barra precisa ter sido
  medida nesta janela ou já ser conhecida do programa. Até lá, o overlay mostra só o fundo,
  cobrindo os botões originais, por exemplo no primeiro maximizar de um programa (~150 a
  350 ms). Uma vez exibidos num estado (normal ou maximizado), os ícones continuam visíveis.
  Se a barra não puder ser medida (coberta por outra janela), eles aparecem após 1,5 s
  (`kAlignWaitMs`).
- **Altura da barra sempre conferida:** a cada nova leitura da cor da barra (após ativar, mover,
  maximizar...), a altura real da barra é medida de novo e corrigida se mudou. Medições feitas
  logo que a janela abre (até ~850 ms) valem só para ela e não vão para o cache do programa: o
  Explorer recém-aberto, por exemplo, ainda não desenhou a barra de ferramentas, e a barra
  parecia mais alta do que é, fazendo a área dos ícones invadir a linha de endereço/pesquisa.
- **Maximizar/restaurar:** depois de cada mudança de estado, a área dos botões é medida de novo
  após 150 ms e 600 ms. Apps como Chrome, Edge e VS Code só reorganizam a barra de título alguns
  instantes depois, e uma medição feita no meio da transição deixava os botões fora do lugar.
- **Ativação sem ícones antigos:** um hook de mouse de baixo nível (`WH_MOUSE_LL`, que roda no
  próprio processo, sem injeção) eleva o overlay antes de o clique chegar à janela. O overlay
  fica elevado enquanto o botão estiver pressionado e até 150 ms depois de soltar. Isso vale
  inclusive para cliques e arrastes na barra de título de uma janela já ativa, que o Windows
  também traz para o topo. Assim os botões originais não aparecem. O hook roda numa thread
  própria: o Windows espera a resposta dele a cada movimento do mouse, e na thread principal
  qualquer trabalho demorado (como a varredura de todas as janelas ao iniciar) travava o cursor.
  Movimentos passam direto. Um clique espera a thread principal elevar o overlay, o que é
  imediato quando ela está livre, por no máximo 30 ms (`kHookClickWaitMs`).
- **Troca ativo/inativo:** com os efeitos de transparência ligados, o Windows esmaece a barra
  de título (Mica) de uma cor para a outra. Isso vale nos apps modernos e também nos Win32
  clássicos. Durante o fade, a cada ~15 ms o overlay lê a cor real da barra ao lado dos botões:
  o fundo dos ícones usa essa cor e a opacidade segue o mesmo progresso (`FadeLiveSample`).
  Assim os dois começam e terminam juntos. Se a leitura não for possível (faixa coberta ou
  mouse em cima), o fade segue o tempo (`kMicaFadeMs`), contado a partir do horário do evento
  de primeiro plano. A cor da barra só é gravada depois do fim do fade, para não guardar um tom
  intermediário. Com a
  transparência desligada, a troca é imediata (`kTransitionMs` = 0).

## Desempenho

- Orientado a eventos do Windows. Uma verificação de segurança roda a cada 2 s, e as tarefas com
  hora marcada (remedições, releitura de cor, novas tentativas) usam um timer único, armado só
  quando há algo pendente.
- O overlay só é reposicionado quando a posição, o tamanho ou a ordem de empilhamento mudam.
  Quando só a posição muda (ex.: arrastando a janela), ele é movido pelo `UpdateLayeredWindow`,
  bem mais barato que `SetWindowPos`: ~0,06 ms contra ~2,4 ms por movimento.
- Uma única área de desenho (bitmap e DC) é compartilhada por todos os overlays e reaproveitada
  entre os quadros. Ela só cresce quando aparece um overlay maior.
- O recorte pelo contorno arredondado só é aplicado aos ícones quando algum deles chega ao canto.
- Na verificação de cada janela, os testes baratos vêm primeiro e a consulta ao DWM por último.
  A reconciliação não verifica de novo uma janela que acabou de verificar.
- Nas janelas ainda não medidas, a consulta da altura conhecida do programa fica guardada na
  janela, em vez de remontar a chave do cache a cada movimento. Nos apps UWP, o app hospedado
  não é procurado de novo depois de identificado.
- Janelas sem botões detectados são testadas de novo com intervalo crescente: 3 s, 6 s, 12 s...
  até 60 s.
- O GDI+ roda sem a thread de fundo, e a memória ociosa é devolvida ao Windows 10 s após iniciar
  e depois a cada 5 minutos.
- Compilação com `/GL /Gy` e `/LTCG /OPT:REF /OPT:ICF`.
- Medido nesta máquina (CPU em % de um núcleo): 0% parado; ~0,2% com o mouse em movimento
  contínuo; ~0,4% arrastando uma janela (antes ~4% a 17%); ~1,5% a 2% com o mouse sobre os
  ícones; ~9% a 10% alternando a janela ativa a cada 150 ms sem parar. Neste último caso, o custo
  vem das transições de cor e da reordenação das janelas. Memória: 1 a 3 MB em uso e ~1,7 MB de
  memória privada.

## Limitações

- O menu *Snap Layouts*, que aparece ao passar o mouse sobre maximizar, deixa de abrir pelo
  mouse. `Win+Z` continua funcionando.
- Ao arrastar uma janela, o overlay pode ficar alguns milissegundos atrasado.
- Ao fechar pelo botão GNOME, a animação de fechamento do Windows é desligada só para aquela
  janela (`DWMWA_TRANSITIONS_FORCEDISABLED`), porque ela mostraria os botões originais. A janela
  some de uma vez. Se ela não fechar (por exemplo, "Deseja salvar?" cancelado), a animação é
  religada. Nos apps UWP (Configurações, Microsoft Store...), a animação de fechar é feita pelo
  processo hospedeiro e não obedece esse atributo. Neles, a janela recebe uma região vazia
  (`SetWindowRgn`) no clique, e a animação mostra só a janela vazia, sem os botões originais. A
  região normal volta assim que a janela fecha ou é escondida. Se ela continuar visível por
  400 ms (`kRgnRestoreMs`), o fechamento foi cancelado e a região também volta. Fechar por
  Alt+F4, pelo menu do app ou pela barra de tarefas ainda mostra a animação, com os botões
  originais.
- Bloco de Notas do Windows 11: de vez em quando, ao voltar da minimização, a barra de menu fica
  encolhida ("Arquivo Editar Exibir ..."). Isso acontece mesmo sem o FixCaptions. Como
  contorno, depois de restaurar uma janela do Bloco de Notas o app muda a largura dela em +1 px
  e volta, o que força o layout a ser refeito.
- Quando a ativação não vem de um clique (Alt+Tab ou clique na barra de tarefas), o overlay é
  reposicionado pelo evento de primeiro plano. Os ícones originais podem aparecer por 1 quadro.
- A cor de fundo é lida da própria barra de título. Em fundos Mica com degradê muito forte,
  pode haver uma leve diferença de tom.
- Janelas em tela cheia e janelas de ferramenta (`WS_EX_TOOLWINDOW`) não são alteradas.
