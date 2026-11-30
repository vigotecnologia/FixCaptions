# FixCaptions

**Botões de janela no estilo GNOME para o Windows 11: leve, discreto e totalmente gratuito.**

O FixCaptions troca a aparência dos botões de **minimizar**, **maximizar/restaurar** e
**fechar** de todas as janelas do Windows 11 por botões redondos e minimalistas, inspirados no
GNOME 47 / libadwaita. O resultado é um Windows 11 com cara mais profissional e um acabamento
refinado, em todos os programas, sem precisar instalar temas nem mexer em arquivos do sistema.

> 100% gratuito. Sem anúncios, sem coleta de dados, sem conta, sem internet.

> 🤖 **Totalmente criado por I.A.** Todo o código, os ícones e a documentação foram escritos
> com o [Claude Code](https://claude.com/claude-code), a ferramenta de programação com I.A.
> da Anthropic.

---

## O que ele faz

- **Botões redondos e limpos** em todas as janelas: Explorer, Bloco de Notas, navegadores,
  Office, Visual Studio, WhatsApp, Configurações, Microsoft Store e programas Win32 clássicos.
- **Minimizar e maximizar mostram só o símbolo.** Uma bolinha suave aparece ao passar o mouse e
  ao clicar.
- **Fechar em vermelho suave**, com o X branco. Fica destacado sem gritar.
- **Mesma cor da barra de título:** o fundo dos botões acompanha a cor real de cada app,
  inclusive o efeito Mica e os temas claro e escuro.
- **Janela ativa e inativa:** nas janelas em segundo plano os botões ficam esmaecidos, com a
  mesma transição suave que o Windows faz na barra de título.
- **Ícones centralizados** na barra de título de cada programa, mesmo nos apps que têm barras
  mais altas.
- **Escala de tela (DPI):** funciona em 100%, 125%, 150% e outras, inclusive em vários monitores.
- **Botões desabilitados somem**, como no GNOME. Uma janela que não pode ser maximizada fica
  sem o botão de maximizar.
- **Ícone na bandeja** com as opções **Pausar**, **Executar como administrador** e **Sair**.

## Como funciona

O FixCaptions **não altera o Windows**. Ele não injeta código em outros programas, não troca
arquivos do sistema e não instala temas. Ao pausar ou sair, os botões originais voltam na
hora.

1. **Acompanha as janelas** pelos eventos do próprio Windows (abrir, mover, ativar, maximizar,
   fechar), sem ficar consultando a tela o tempo todo.
2. **Localiza os botões originais** de cada janela, perguntando ao Windows e ao gerenciador
   de janelas (DWM) onde eles estão.
3. **Desenha os botões novos por cima**, numa camada transparente posicionada exatamente sobre
   os botões originais, logo acima da janela.
4. **Lê a cor da barra de título** ao lado dos botões, para que o fundo dos ícones fique
   igual ao da barra, e mede a altura da barra para centralizar os ícones.
5. **Repassa os cliques** para a janela como comandos normais do Windows (minimizar, maximizar,
   restaurar, fechar). O programa se comporta como se você tivesse clicado no botão original.

O FixCaptions memoriza a posição dos botões, a altura e as cores da barra de cada programa.
Assim, as próximas janelas do mesmo app já aparecem com os botões no lugar certo, sem ajustes
visíveis.

## Mínimo de recursos

O FixCaptions foi escrito em C++ puro, usando direto a API do Windows. Não tem .NET,
Electron nem serviços em segundo plano.

| | |
|---|---|
| **Tamanho** | um único `.exe` de ~335 KB, sem instalador e sem dependências |
| **Memória** | ~1,7 MB de memória privada (1 a 5 MB em uso) |
| **CPU parado** | 0%. Só trabalha quando algo muda na tela |
| **CPU em uso normal** | ~0,2% com o mouse em movimento e ~0,4% arrastando uma janela (em % de um núcleo) |
| **Disco** | nenhum arquivo gravado: as medidas de cada programa ficam só na memória |
| **Rede** | nenhuma |

Para gastar tão pouco, o FixCaptions:

- Funciona por eventos do Windows e verifica o estado das janelas só a cada 2 s.
- Agrupa as tarefas com hora marcada num único timer, ligado só quando há algo pendente.
- Usa uma única área de desenho, compartilhada por todos os botões, e redesenha só quando
  algo muda.
- Devolve ao Windows a memória que não está usando.

## Download e uso

1. Baixe o `FixCaptions.exe` na página de [Releases](../../releases) (ou compile, veja abaixo).
2. Execute. Um ícone aparece na bandeja do sistema, ao lado do relógio.
3. Pronto: todas as janelas já mostram os botões novos.

Pelo ícone da bandeja você pode **Pausar** (volta aos botões originais na hora) ou **Sair**.

### Janelas de administrador

O Windows não deixa um programa comum interagir com janelas abertas como administrador, como
o Gerenciador de Tarefas, o Editor do Registro e prompts elevados. Para que os botões novos
apareçam também nelas, o FixCaptions precisa rodar como administrador. Use a opção **Executar
como administrador** do menu da bandeja, ou inicie com o Windows pelo `agenda.ps1` (abaixo).

## Iniciar junto com o Windows: `agenda.ps1`

O `agenda.ps1` cria uma **tarefa agendada** no Windows que abre o FixCaptions toda vez que
você entra na sua conta. Ele já roda **como administrador**, sem a janela de confirmação do UAC
a cada inicialização.

O que o script configura:

- **Quando:** ao fazer logon do seu usuário.
- **Como:** com privilégios elevados (`RunLevel Highest`), para cobrir também as janelas de
  administrador.
- **Sem limite de tempo:** o Windows não encerra o FixCaptions depois de algumas horas.
- **Também na bateria:** em notebooks, inicia e continua rodando mesmo fora da tomada.
- **Uma instância só:** se o FixCaptions já estiver aberto, não abre outro.

### Passo a passo

1. **Copie o executável para `C:\Windows`.** O script aponta para
   `C:\Windows\FixCaptions.exe`. Copiar para essa pasta pede permissão de administrador.

   ```powershell
   Copy-Item .\bin\FixCaptions.exe C:\Windows\FixCaptions.exe
   ```

   > Prefere outra pasta? Edite a primeira linha do `agenda.ps1` e troque o caminho em
   > `-Execute "C:\Windows\FixCaptions.exe"`.

2. **Abra o PowerShell como administrador:** clique com o botão direito no menu Iniciar ›
   **Terminal (Administrador)**.

3. **Vá até a pasta do projeto e execute o script:**

   ```powershell
   cd "C:\caminho\para\FixCaptions"
   powershell -ExecutionPolicy Bypass -File .\agenda.ps1
   ```

4. **Confira:** a tarefa **FixCaptions** aparece no **Agendador de Tarefas**
   (`taskschd.msc`). Para testar sem reiniciar:

   ```powershell
   Start-ScheduledTask -TaskName "FixCaptions"
   ```

### Para remover a inicialização automática

```powershell
Unregister-ScheduledTask -TaskName "FixCaptions" -Confirm:$false
```

### Alternativa sem administrador

Se você não precisa dos botões nas janelas de administrador, basta criar um atalho do
`FixCaptions.exe` na pasta de inicialização. Pressione `Win+R`, digite `shell:startup` e cole
o atalho ali.

## Compilar a partir do código

É preciso ter o Visual Studio 2019 ou mais novo, com a carga de trabalho **Desenvolvimento para
desktop com C++**. Na pasta do projeto:

```
build.bat
```

O executável é gerado em `bin\FixCaptions.exe`.

## Bom saber

- O FixCaptions **não altera** os efeitos de transparência nem os efeitos de animação do Windows.
- Ao iniciar, ele desliga a opção **Animar janelas ao minimizar e maximizar**, nas Opções de
  desempenho do Windows. Essa animação mostrava os botões originais por um instante. A mudança
  continua valendo depois que o FixCaptions é encerrado. Para religar, procure por "Ajustar a
  aparência e o desempenho do Windows".
- O menu **Snap Layouts**, que aparece ao parar o mouse sobre maximizar, não abre pelo mouse.
  O atalho `Win+Z` continua funcionando.
- Janelas em tela cheia (jogos, vídeos) não são alteradas.

A documentação técnica completa, com cada decisão de comportamento e as limitações conhecidas,
está no [README principal](../README.md).

---

**FixCaptions é gratuito.** Use, compartilhe e deixe o seu Windows 11 com o acabamento que ele
merece.

<sub>Projeto totalmente criado por I.A. com o [Claude Code](https://claude.com/claude-code).</sub>
