// FixCaptions - sobrepõe os botões de minimizar/maximizar/restaurar/fechar
// de todas as janelas do Windows 11 com botões no estilo GNOME 47 / libadwaita 1.6
// (o ambiente gráfico padrão do Rocky Linux 10).
//
// Técnica: para cada janela de nível superior que possua botões de legenda,
// o programa cria uma janela "overlay" em camadas (WS_EX_LAYERED), posicionada
// exatamente sobre a área dos botões originais e imediatamente acima da janela
// alvo na ordem Z. O overlay desenha os botões GNOME e converte os cliques em
// WM_SYSCOMMAND enviados à janela alvo. Nenhuma DLL é injetada e nenhum arquivo
// do sistema é modificado.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <string>
#include <vector>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")

namespace gp = Gdiplus;

// ---------------------------------------------------------------------------
// Métricas do libadwaita 1.6 (src/stylesheet/widgets/_header-bar.scss e
// _buttons.scss), em pixels lógicos (96 DPI):
//   windowcontrols { border-spacing: 3px }
//   windowcontrols > button { min-width: 24px; padding: 5px }
//   windowcontrols > button > image { padding: 2px; border-radius: 100% }
//   ícone simbólico de 16px  -> círculo de 20px
//   $button_color        = currentColor 10%
//   $button_hover_color  = currentColor 15%
//   $button_active_color = currentColor 30%
//   headerbar:backdrop > windowhandle { filter: opacity(0.5) }
//   headerbar_fg_color: claro rgba(0,0,0,.8) / escuro #ffffff
// ---------------------------------------------------------------------------
constexpr float kCircle      = 20.0f;              // diâmetro do círculo
constexpr float kPitch       = 24.0f + 10.0f + 3.0f; // distância entre centros (37)
constexpr float kRightMargin = 7.0f + 5.0f + 2.0f - 1.0f; // borda direita -> círculo
// Opacidade das bolinhas cinza (minimizar/maximizar/restaurar). Em repouso a
// bolinha é transparente (só o símbolo aparece); com o mouse em cima e ao clicar
// ela aparece, como retorno visual.
constexpr float kAlphaNormal = 0.0f;
constexpr float kAlphaHover  = 0.31f;
constexpr float kAlphaActive = 0.42f;
constexpr float kBackdrop    = 0.50f;
constexpr float kGlyphStroke = 1.4f;               // espessura dos símbolos (px a 100%)
// Espera máxima (ms) pelo cálculo do alinhamento vertical antes de mostrar os
// ícones mesmo assim (ex.: barra coberta por outra janela, sem como medir).
constexpr ULONGLONG kAlignWaitMs = 1500;

// Gerenciador de Tarefas: distância do topo da janela até o centro dos ícones
// (px a 100%), igual à posição centralizada nos apps WinUI comuns (WhatsApp).
constexpr float kTaskManagerIconCenter = 19.5f;

// Desliga as animações do Windows (maximizar/restaurar/minimizar/fechar) nas
// janelas cobertas, enquanto o programa roda. Elas mostram os botões originais
// e não deixam o overlay acompanhar a janela. São religadas ao pausar ou sair.
constexpr bool kDisableWindowAnimations = true;
constexpr float kCornerRadius = 8.0f;              // cantos arredondados do Windows 11

// Botão fechar vermelho (tom suavizado, menos saturado). O ícone fica branco.
constexpr COLORREF kCloseNormal = RGB(0xD9, 0x5C, 0x5C);
constexpr COLORREF kCloseHover  = RGB(0xE0, 0x6E, 0x6E);
constexpr COLORREF kCloseActive = RGB(0xC4, 0x4E, 0x4E);
// Tamanho do X do fechar nos apps Win32 clássicos, em relação aos apps modernos.
// 1.0 = mesma largura do quadrado de maximizar (4..12 na grade 16x16).
constexpr float kClassicCloseScale = 1.0f;
// Apps Win32 clássicos: distância extra (px a 100%) entre o círculo do fechar e a
// borda direita, além da distância igual à do topo.
constexpr float kClassicExtraRight = 3.0f;

// Duração da transição ativo/inativo dos botões com os efeitos de transparência
// desligados. 0 = troca imediata. O app não altera os efeitos de transparência nem as
// animações do Windows.
constexpr float kTransitionMs = 0.0f;
// Apps modernos com Mica: ao ativar/desativar, o Windows esmaece a barra de
// título de uma cor para a outra, de forma quase linear. Os botões GNOME (fundo e
// opacidade) acompanham esse fade. O início é contado a partir do horário do
// evento de primeiro plano (não de quando ele chega aqui), e a duração compensa
// o atraso entre o cálculo de um quadro e ele aparecer na tela, para que a área
// dos ícones não termine depois da barra.
constexpr ULONGLONG kMicaFadeDelayMs = 0;
constexpr float     kMicaFadeMs      = 200.0f;
// Alcance da sombra das janelas do Windows 11 (px a 100%). A cor da barra não é
// lida a menos dessa distância de uma janela que esteja à frente.
constexpr float     kShadowMargin    = 48.0f;    // para os lados e para baixo
constexpr float     kShadowMarginUp  = 36.0f;    // para cima (medido: ~31 px)
// Altura padrão da linha de título dos apps UWP (px a 100%), usada quando a barra
// não tem borda visível (conteúdo da mesma cor, como nas Configurações).
constexpr float     kUwpCaption      = 48.0f;
// App Fotos novo (janela "OneDrive Host"): desenha os próprios botões, sem hit-test
// (tudo é área cliente), numa barra de 56 px (px a 100%; símbolos de 10 px nas
// linhas 23 a 32). A área informada pelo Windows tem só 32 px: os ícones ficavam
// acima do centro e partes dos botões originais apareciam por baixo do overlay.
constexpr float     kOneDriveHostCaption = 56.0f;

constexpr UINT_PTR kTimerReconcile = 1;
constexpr UINT_PTR kTimerAnim      = 2;
constexpr UINT_PTR kTimerUnpromote = 3;
constexpr UINT_PTR kTimerNudge     = 4;
constexpr UINT_PTR kTimerNoAnim    = 5;
constexpr ULONGLONG kNudgeDelayMs  = 400;          // espera a animação de restaurar
constexpr ULONGLONG kPromoteTailMs = 150;          // overlay elevado após soltar o botão
constexpr ULONGLONG kShowPromoteMs = 400;         // overlay elevado ao abrir app clássico
// Verificação de segurança periódica. As atualizações reais vêm dos eventos do
// Windows e do timer de tarefas com hora marcada (kTimerWake).
constexpr UINT     kReconcileMs    = 2000;
constexpr UINT_PTR kTimerWake      = 6;
constexpr UINT_PTR kTimerTrim      = 7;    // devolve memória ociosa ao Windows
constexpr UINT_PTR kTimerFollow    = 10;   // fundo acompanha a barra de janelas recém-abertas
// Janela recém-aberta: por quanto tempo o fundo dos ícones acompanha a cor da barra
// (apps como as Configurações abrem brancos e só depois passam ao Mica). Primeiro
// a cada ~16 ms (kFollowMs); depois, até kFollowSlowMs, a cada kFollowSlowStep ms,
// para apps que demoram a carregar (o WhatsApp passa por preto e cinza-escuro e só
// chega à cor final ~3 s depois de a janela aparecer).
constexpr ULONGLONG kFollowMs      = 2500;
constexpr ULONGLONG kFollowSlowMs  = 10000;
constexpr UINT      kFollowSlowStep = 200;
constexpr UINT     WM_TRAY         = WM_APP + 1;
constexpr UINT     WM_RECONCILE    = WM_APP + 2;
constexpr UINT     WM_HOOK_DOWN    = WM_APP + 3;   // clique visto pelo hook de mouse (x, y)
constexpr UINT     WM_HOOK_UP      = WM_APP + 4;   // botão solto
constexpr UINT     kTrayExit       = 1001;
constexpr UINT     kTrayPause      = 1002;
constexpr UINT     kTrayElevate    = 1003;
static const wchar_t* kMutexName   = L"Local\\FixCaptions.SingleInstance";

enum class Kind { Min, Max, Close };

struct Seg { Kind kind; int l, r; };   // relativo à borda direita do frame (valores <= 0)

struct Geometry {
    bool valid = false;
    bool hasButtons = false;
    bool ncReliable = false;
    int  relLeft = 0, relTop = 0, relBottom = 0;
    std::vector<Kind> kinds;
    bool capValid = false;            // altura real da barra de título já medida
    int  capRel = 0;
};

struct Tracked {
    HWND target = nullptr;
    HWND wnd = nullptr;           // overlay (pode ser nulo se a janela não tem botões)

    // Cache da detecção de botões
    bool   scanned = false;
    bool   hasButtons = false;
    UINT   keyDpi = 0;
    bool   keyMax = false;
    LONG   keyStyle = 0;
    ULONGLONG retryAt = 0;
    ULONGLONG retryDelay = 3000;
    int    relTop = 0, relBottom = 0; // relativos ao topo do frame
    int    relLeft = 0;               // relativo à borda direita (<= 0)
    std::vector<Kind> kinds;          // botões GNOME, da esquerda para a direita

    // Estado atual
    RECT   rc{};                  // retângulo do overlay na tela
    RECT   frame{};
    UINT   dpi = 96;
    bool   maximized = false;
    bool   active = false;
    bool   rounded = false;
    RECT   placedRc{};                // último retângulo aplicado com SetWindowPos
    bool   classic = false;           // app Win32 clássico: barra de título desenhada pelo Windows
    bool   visible = false;
    int    hover = -1;
    int    pressed = -1;
    bool   tracking = false;

    bool   ncReliable = false;        // a janela responde WM_NCHITTEST com códigos de botão

    // Novas medições depois de maximizar/restaurar: muitos apps (Chrome, Edge,
    // VS Code...) só reorganizam a barra de título alguns instantes depois.
    ULONGLONG rescanAt = 0;
    int       rescansLeft = 0;

    // Posição dos botões já medida para cada estado: [0] normal, [1] maximizada.
    Geometry  geo[2];

    // Altura real da barra de título (pode ser maior que a dos botões, ex.: Explorer,
    // Bloco de Notas e Chrome com abas). Índice: [0] restaurada, [1] maximizada.
    int    capRel[2] = { 0, 0 };      // base da barra, relativa ao topo do frame
    bool   capValid[2] = { false, false };
    float  cy = 0;                    // centro vertical dos ícones (coords. do overlay)
    // Ícones só aparecem com o alinhamento vertical já calculado (ver IconsAligned).
    // Antes disso, o overlay mostra só o fundo, cobrindo os botões originais.
    bool   geoProvisional = false;    // área dos botões ainda é a provisória do DWM
    bool   iconsShown[2] = { false, false }; // [0] normal, [1] maximizada: já exibidos
    ULONGLONG alignDeadline = 0;      // limite de espera pelo alinhamento (segurança)

    // Cor de fundo da barra de título (amostrada da tela), guardada separadamente
    // para o estado inativo [0] e ativo [1]: a troca de estado é instantânea.
    COLORREF bgSlot[2] = { 0, 0 };
    bool     bgSlotValid[2] = { false, false };
    ULONGLONG bgSampleAt = 0;
    int       bgExtraSamples = 0;     // releituras extras logo após a janela aparecer
    std::wstring appKey;              // programa (exe|classe), para o cache de cores
    bool      taskManager = false;    // janela do Gerenciador de Tarefas
    bool      oneDriveHost = false;   // janela do app Fotos novo ("OneDrive Host")
    bool      uwp = false;            // janela de app UWP (ApplicationFrameWindow)
    bool      uwpHosted = false;      // app hospedado já identificado (appKey definitivo)
    // Altura da barra conhecida do programa, para janela ainda não medida (cache da
    // consulta: evita montar a chave a cada movimento da janela).
    bool      fbValid = false, fbMax = false;
    UINT      fbDpi = 0;
    LONG      fbStyle = 0;
    unsigned  fbGen = 0;
    int       fbCap = -1;             // -1: nenhuma; -2: UWP sem app identificado

    // Overlay promovido temporariamente a "topmost" antes de um clique que vai
    // ativar a janela alvo (evita que os botões originais apareçam por um instante).
    ULONGLONG promotedUntil = 0;
    bool      promoteHold = false;    // botão do mouse ainda pressionado

    // Transição animada ativo <-> inativo (acompanha o esmaecimento do DWM e a
    // transição de backdrop do GNOME).
    ULONGLONG transStart = 0;
    float     transMs = 0;            // duração da transição em andamento
    bool      transLinear = false;    // linear (fade do DWM) ou smoothstep
    COLORREF  fromBg = 0;
    float     fromDim = 1.0f;
    ULONGLONG fadeUntil = 0;          // fim do fade da barra (não amostra a cor antes)
    // Durante o fade do DWM: cor da barra lida na tela a cada quadro (ver FadeLiveSample).
    bool      liveValid = false;
    COLORREF  liveBg = 0;
    float     liveE = 0;              // progresso já exibido (não volta atrás)
    ULONGLONG followUntil = 0;        // janela recém-aberta: fundo acompanha a barra (ver FollowBars)
    ULONGLONG followFastUntil = 0;    // até aqui a cada ~16 ms; depois, a cada kFollowSlowStep

    // Última renderização
    bool   rendered = false;
    float  rCy = -1, rDim = -1;
    int    rW = 0, rH = 0, rHover = -2, rPressed = -2;
    bool   rActive = false, rRounded = false, rMax = false, rClassic = false, rIcons = false;
    COLORREF rBg = 0;
    std::vector<Kind> rKinds;

    bool   seen = false;
};

static HINSTANCE g_inst;
static HWND      g_main;
static DWORD     g_pid;
static bool      g_selfElevated = false;
static bool      g_paused = false;
static HANDLE    g_mutex = nullptr;
static bool      g_reconcilePending = false;
static UINT      g_msgTaskbarCreated;
static std::unordered_map<HWND, Tracked*> g_tracked;
static std::unordered_map<DWORD, bool>    g_elevCache;
static const wchar_t* kOverlayClass = L"FixCaptionsOverlay";
static const wchar_t* kMainClass    = L"FixCaptionsMain";

// ---------------------------------------------------------------------------
// Utilidades
// ---------------------------------------------------------------------------
// Log de diagnóstico (só grava se a variável FIXCAPTIONS_LOG apontar um arquivo).
static void DbgLog(const wchar_t* text) {
    wchar_t path[MAX_PATH];
    if (!GetEnvironmentVariableW(L"FIXCAPTIONS_LOG", path, MAX_PATH)) return;
    FILE* f = nullptr;
    if (_wfopen_s(&f, path, L"a, ccs=UTF-8") == 0 && f) {
        fwprintf(f, L"[%llu] %s\n", GetTickCount64(), text);
        fclose(f);
    }
}

// Estatísticas de diagnóstico (só gravadas com FIXCAPTIONS_LOG)
static struct { unsigned long long reconcile, events, locEvents, render, sample, place; ULONGLONG since; } g_stat{};
static void DumpStats() {
    const ULONGLONG now = GetTickCount64();
    if (!g_stat.since) { g_stat.since = now; return; }
    if (now - g_stat.since < 30000) return;
    wchar_t b[256];
    swprintf_s(b, L"30s: reconcile=%llu eventos=%llu (locationchange=%llu) render=%llu amostras=%llu placeoverlay=%llu",
               g_stat.reconcile, g_stat.events, g_stat.locEvents, g_stat.render, g_stat.sample, g_stat.place);
    DbgLog(b);
    g_stat = {}; g_stat.since = now;
}

static bool IsProcessElevated(HANDLE proc) {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(proc, TOKEN_QUERY, &tok)) return true; // sem acesso => tratar como elevado
    TOKEN_ELEVATION e{}; DWORD len = 0;
    bool el = GetTokenInformation(tok, TokenElevation, &e, sizeof e, &len) ? e.TokenIsElevated != 0 : true;
    CloseHandle(tok);
    return el;
}

static bool CannotControl(DWORD pid) {
    if (g_selfElevated) return false;
    auto it = g_elevCache.find(pid);
    if (it != g_elevCache.end()) return it->second;
    bool blocked = true;
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        blocked = IsProcessElevated(p);
        CloseHandle(p);
    }
    g_elevCache[pid] = blocked;
    return blocked;
}

static bool IsCloaked(HWND h) {
    DWORD c = 0;
    return SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &c, sizeof c)) && c != 0;
}

static RECT VisibleFrame(HWND h) {
    RECT r{};
    if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r)))
        GetWindowRect(h, &r);
    return r;
}

static bool IsFullscreen(HWND h, const RECT& frame) {
    HMONITOR mon = MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{ sizeof mi };
    if (!GetMonitorInfoW(mon, &mi)) return false;
    return frame.left <= mi.rcMonitor.left && frame.top <= mi.rcMonitor.top &&
           frame.right >= mi.rcMonitor.right && frame.bottom >= mi.rcMonitor.bottom;
}

static bool SystemUsesLightTheme() {
    DWORD v = 1, sz = sizeof v;
    RegGetValueW(HKEY_CURRENT_USER,
                 L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &sz);
    return v != 0;
}

// "Efeitos de transparência" do Windows ligados? Só com eles as barras com Mica
// fazem fade entre ativa e inativa. Relido a cada WM_SETTINGCHANGE.
static bool g_transparency = true;
// Horário (GetTickCount64) do último EVENT_SYSTEM_FOREGROUND.
static ULONGLONG g_fgEventTick = 0;
static void ReadTransparency() {
    DWORD v = 1, sz = sizeof v;
    RegGetValueW(HKEY_CURRENT_USER,
                 L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"EnableTransparency", RRF_RT_REG_DWORD, nullptr, &v, &sz);
    g_transparency = v != 0;
}

static int HitTest(HWND h, int x, int y, bool& ok) {
    // Mensagens entre processos não são convertidas pelo Windows: em apps que não
    // reconhecem DPI (escalados por bitmap) é preciso enviar coordenadas lógicas.
    POINT p{ x, y };
    PhysicalToLogicalPointForPerMonitorDPI(h, &p);
    x = p.x; y = p.y;
    DWORD_PTR r = 0;
    if (!SendMessageTimeoutW(h, WM_NCHITTEST, 0, MAKELPARAM((short)x, (short)y),
                             SMTO_ABORTIFHUNG | SMTO_BLOCK, 40, &r)) {
        ok = false;
        return HTNOWHERE;
    }
    return (int)(LRESULT)r;
}

static bool IsCaptionCode(int c) { return c == HTMINBUTTON || c == HTMAXBUTTON || c == HTCLOSE; }

static Kind KindFromCode(int c) {
    return c == HTMINBUTTON ? Kind::Min : c == HTMAXBUTTON ? Kind::Max : Kind::Close;
}

// ---------------------------------------------------------------------------
// Detecção dos botões da janela alvo.
// 1º: varre WM_NCHITTEST da direita para a esquerda (funciona também com apps
//     que desenham a própria barra de título, como Chrome, Edge, VS Code...).
// 2º: se falhar, usa DWMWA_CAPTION_BUTTON_BOUNDS + estilos da janela.
// ---------------------------------------------------------------------------
static void FilterKinds(HWND h, std::vector<Kind>& kinds) {
    LONG style = GetWindowLongW(h, GWL_STYLE);
    bool standard = (style & WS_CAPTION) == WS_CAPTION;
    bool noClose = (GetClassLongPtrW(h, GCL_STYLE) & CS_NOCLOSE) != 0;
    std::vector<Kind> out;
    for (Kind k : kinds) {
        if (standard && k == Kind::Min && !(style & WS_MINIMIZEBOX)) continue; // desabilitado
        if (standard && k == Kind::Max && !(style & WS_MAXIMIZEBOX)) continue; // desabilitado
        if (k == Kind::Close && noClose) continue;
        if (!out.empty() && out.back() == k) continue;
        out.push_back(k);
    }
    kinds.swap(out);
}

// Área dos botões informada pelo próprio Windows (DWM) + estilos da janela.
// Instantânea (não consulta o app); usada como fallback e como posição
// provisória enquanto a medição precisa não é feita.
static bool GeometryFromDwm(Tracked& t, const RECT& frame) {
    HWND h = t.target;
    RECT wr{}; GetWindowRect(h, &wr);
    RECT dwmB{};
    if (FAILED(DwmGetWindowAttribute(h, DWMWA_CAPTION_BUTTON_BOUNDS, &dwmB, sizeof dwmB)) ||
        dwmB.right <= dwmB.left || dwmB.bottom <= dwmB.top)
        return false;
    OffsetRect(&dwmB, wr.left, wr.top);
    LONG style = GetWindowLongW(h, GWL_STYLE);
    if (!(style & WS_SYSMENU)) return false;
    t.kinds.clear();
    t.ncReliable = false;
    if (style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) { t.kinds.push_back(Kind::Min); t.kinds.push_back(Kind::Max); }
    t.kinds.push_back(Kind::Close);
    FilterKinds(h, t.kinds);
    t.relLeft = dwmB.left - frame.right;
    t.relTop = dwmB.top - frame.top;
    t.relBottom = dwmB.bottom - frame.top;
    return !t.kinds.empty();
}

// Apps com barra de título própria e botões desenhados na área cliente (ex.: WPF
// com WindowChrome, como o Visual Studio Installer): o hit-test devolve HTCLIENT
// nos botões, e a área do DWM é a dos botões nativos ocultos, mais baixa e mais
// larga que a dos botões visíveis. Com isso os ícones ficavam acima do centro da
// barra e o overlay cortava o hover de ícones do app vizinhos aos botões (ex.:
// tema e feedback), deixando uma faixa dele à mostra embaixo. A altura real vem
// do hit-test: os botões são área cliente e, logo abaixo deles, a barra volta a
// ser HTCAPTION. A largura é a dos botões padrão do Windows 11 (46 px cada).
static void ClientDrawnButtons(Tracked& t, const RECT& frame) {
    HWND h = t.target;
    const float s = t.dpi / 96.0f;
    POINT c0{ 0, 0 };
    ClientToScreen(h, &c0);
    const int mid = frame.top + (t.relTop + t.relBottom) / 2;
    if (c0.y >= mid) return; // título desenhado pelo Windows
    const int bx = frame.right - (int)std::lround(23 * s); // centro do botão fechar
    bool ok = true;
    if (HitTest(h, bx, mid, ok) != HTCLIENT || !ok) return;
    // Abaixo da barra: precisa voltar a ser HTCAPTION para a medida valer
    const int maxDown = frame.top + (int)std::lround(60 * s);
    int bottom = mid + 1;
    int c = HTCLIENT;
    for (; bottom < maxDown; ++bottom) {
        c = HitTest(h, bx, bottom, ok);
        if (!ok || c != HTCLIENT) break;
    }
    if (!ok || c != HTCAPTION || bottom - frame.top < t.relBottom) return;
    const int border = IsZoomed(h) ? 0 : 1;
    const int width = (int)std::lround(46 * s) * (int)t.kinds.size() + border;
    t.relBottom = bottom - frame.top;
    t.relTop = 0;
    t.relLeft = -width;
}

static bool DetectButtons(Tracked& t, const RECT& frame) {
    HWND h = t.target;
    const float s = t.dpi / 96.0f;
    RECT wr{}; GetWindowRect(h, &wr);

    RECT dwmB{};
    bool haveDwm = SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CAPTION_BUTTON_BOUNDS, &dwmB, sizeof dwmB)) &&
                   dwmB.right > dwmB.left && dwmB.bottom > dwmB.top;
    if (haveDwm) OffsetRect(&dwmB, wr.left, wr.top);

    int yProbe = haveDwm ? (dwmB.top + dwmB.bottom) / 2 : frame.top + (int)std::lround(15 * s);

    // ---- Varredura horizontal ----
    // Testa a cada 3 px e só refina pixel a pixel onde o código muda: cerca de
    // um terço das consultas (apps ainda inicializando respondem devagar).
    std::vector<std::pair<int, int>> codes; // (x, code), x decrescente
    bool ok = true;
    const int xEnd = std::max<int>(frame.left, frame.right - (int)(320 * s));
    constexpr int kStep = 3;
    int lastBtnX = INT_MIN;
    int prevX = INT_MIN, prevC = 0;
    for (int x = frame.right - 1; x >= xEnd; x -= kStep) {
        int c = HitTest(h, x, yProbe, ok);
        if (!ok) break;
        if (prevX != INT_MIN) {
            // pixels entre a amostra anterior e esta
            if (c == prevC) {
                for (int xi = prevX - 1; xi > x; --xi) codes.push_back({ xi, c });
            } else {
                for (int xi = prevX - 1; xi > x; --xi) {
                    int ci = HitTest(h, xi, yProbe, ok);
                    if (!ok) break;
                    codes.push_back({ xi, ci });
                }
                if (!ok) break;
            }
        }
        codes.push_back({ x, c });
        prevX = x; prevC = c;
        if (IsCaptionCode(c)) lastBtnX = x;
        else if (lastBtnX != INT_MIN && lastBtnX - x > (int)(60 * s)) break;
    }

    struct AbsSeg { int code, l, r; };
    std::vector<AbsSeg> segs;
    if (ok) {
        for (auto& [x, c] : codes) {
            if (!IsCaptionCode(c)) continue;
            if (!segs.empty() && segs.back().code == c && segs.back().l == x + 1) segs.back().l = x;
            else segs.push_back({ c, x, x + 1 });
        }
    }

    if (!segs.empty()) {
        std::reverse(segs.begin(), segs.end()); // esquerda -> direita
        // Extensão vertical medida no botão mais à direita
        const AbsSeg& ref = segs.back();
        int cx = (ref.l + ref.r) / 2;
        int top = yProbe, bottom = yProbe + 1;
        while (top - 1 >= frame.top) {
            bool ok2 = true;
            if (HitTest(h, cx, top - 1, ok2) != ref.code || !ok2) break;
            --top;
        }
        const int maxDown = yProbe + (int)(100 * s);
        while (bottom < maxDown) {
            bool ok2 = true;
            if (HitTest(h, cx, bottom, ok2) != ref.code || !ok2) break;
            ++bottom;
        }
        t.kinds.clear();
        for (auto& sg : segs) t.kinds.push_back(KindFromCode(sg.code));
        FilterKinds(h, t.kinds);
        t.ncReliable = true;
        t.relLeft = segs.front().l - frame.right;
        t.relTop = top - frame.top;
        t.relBottom = bottom - frame.top;
        // Título padrão desenhado pelo DWM (área cliente começa abaixo dos botões):
        // os botões visíveis são os do DWM, cujo tamanho pode diferir do que o
        // DefWindowProc informa no hit-test (métricas clássicas). Usa a área do DWM.
        if (haveDwm) {
            POINT c0{ 0, 0 };
            ClientToScreen(h, &c0);
            if (c0.y >= dwmB.bottom - 1) {
                t.relLeft = std::min<int>(t.relLeft, dwmB.left - frame.right);
                t.relTop = dwmB.top - frame.top;
                t.relBottom = dwmB.bottom - frame.top;
            }
        }
        return !t.kinds.empty();
    }

    // ---- Fallback: limites informados pelo DWM ----
    if (!GeometryFromDwm(t, frame)) return false;
    ClientDrawnButtons(t, frame);
    return true;
}

// ---------------------------------------------------------------------------
// Layout dos botões GNOME dentro do overlay
// ---------------------------------------------------------------------------
struct BtnGeom { float cx, cy, d; RECT hit; };

static std::vector<BtnGeom> Layout(const Tracked& t, int w, int h) {
    std::vector<BtnGeom> g;
    const float s = t.dpi / 96.0f;
    const size_t n = t.kinds.size();
    if (!n) return g;
    float d = std::min(kCircle * s, (float)h - 2.0f * s);
    float pitch = kPitch * s, margin = kRightMargin * s;
    // O overlay vai até a borda da janela, sobre a borda de 1 px (não maximizada):
    // a margem do GNOME é contada a partir de dentro dessa borda.
    margin += (float)(t.rc.right - (t.maximized ? t.frame.right : t.frame.right - 1));
    float cy = t.cy > 0 ? t.cy : h / 2.0f;
    // Apps Win32 clássicos: os ícones ficam alinhados à direita com a mesma
    // distância do topo da janela até o círculo e do círculo até a borda direita,
    // mais kClassicExtraRight.
    if (t.classic) {
        // Topo do círculo em pixel inteiro: as duas distâncias ficam exatas.
        const float off = (float)(t.rc.top - t.frame.top);
        cy = std::round(off + cy - d / 2) + d / 2 - off;
        const float topGap = off + cy - d / 2;
        margin = std::max(0.0f, topGap - (float)(t.frame.right - t.rc.right)) + kClassicExtraRight * s;
    }
    // Se não couber, comprime
    float needed = margin + d + pitch * (n - 1);
    if (needed > w) {
        float k = w / needed;
        pitch *= k; margin *= k;
    }
    for (size_t i = 0; i < n; ++i) {
        float cx = w - margin - d / 2 - pitch * (float)(n - 1 - i);
        BtnGeom b{ cx, cy, d, {} };
        b.hit.top = 0; b.hit.bottom = h;
        b.hit.left = (i == 0) ? (LONG)std::floor(cx - pitch / 2) : 0;
        b.hit.right = (i == n - 1) ? w : 0;
        g.push_back(b);
    }
    for (size_t i = 0; i + 1 < n; ++i) {
        LONG mid = (LONG)std::lround((g[i].cx + g[i + 1].cx) / 2);
        g[i].hit.right = mid;
        g[i + 1].hit.left = mid;
    }
    if (g[0].hit.left < 0) g[0].hit.left = 0;
    return g;
}

static int HitButton(const Tracked& t, int x, int y) {
    auto g = Layout(t, t.rc.right - t.rc.left, t.rc.bottom - t.rc.top);
    POINT p{ x, y };
    for (size_t i = 0; i < g.size(); ++i)
        if (PtInRect(&g[i].hit, p)) return (int)i;
    return -1;
}

// ---------------------------------------------------------------------------
// Ícones simbólicos baseados no Adwaita 47 (adwaita-icon-theme, Adwaita/symbolic/ui),
// na mesma grade 16x16, desenhados como traços de espessura kGlyphStroke.
// ---------------------------------------------------------------------------
static void DrawIcon(gp::Graphics& g, Kind k, bool maximized, float cx, float cy, float u, gp::Color fg,
                     bool crisp = false, float closeScale = 1.0f) {
    // Origem da grade 16x16 alinhada a pixel inteiro; os traços ficam centrados
    // em meios-pixels (x.5), o que mantém as linhas nítidas.
    const float ox = std::round(cx - 8 * u), oy = std::round(cy - 8 * u);
    auto X = [&](float gx) { return ox + gx * u; };
    auto Y = [&](float gy) { return oy + gy * u; };

    gp::Pen pen(fg, kGlyphStroke * u);
    pen.SetStartCap(gp::LineCapFlat);
    pen.SetEndCap(gp::LineCapFlat);
    pen.SetLineJoin(gp::LineJoinMiter);

    switch (k) {
    case Kind::Min:   // linha horizontal centralizada na vertical (4..12); y = 8,5 assenta
                      // o traço numa linha de pixels (em y = 8 ele ficaria dividido e borrado)
        g.DrawLine(&pen, X(4.0f), Y(8.5f), X(12.0f), Y(8.5f));
        break;
    case Kind::Max:
        if (!maximized) {
            // maximizar: um quadrado (4..12)
            g.DrawRectangle(&pen, X(4.5f), Y(4.5f), 7.0f * u, 7.0f * u);
        } else {
            // restaurar: duas "páginas" sobrepostas, a da frente embaixo à
            // esquerda e a de trás deslocada para cima e para a direita (só a
            // parte que aparece por trás da da frente é desenhada)
            g.DrawRectangle(&pen, X(4.5f), Y(6.5f), 5.0f * u, 5.0f * u);
            gp::PointF back[] = {
                { X(6.5f),  Y(6.5f) },
                { X(6.5f),  Y(4.5f) },
                { X(11.5f), Y(4.5f) },
                { X(11.5f), Y(9.5f) },
                { X(9.5f),  Y(9.5f) },
            };
            g.DrawLines(&pen, back, 5);
        }
        break;
    case Kind::Close: {
        if (crisp) {
            // X nítido (sem fundo vermelho): diagonais pixel a pixel, sem suavização.
            // Cada degrau tem 2 px na horizontal (por unidade de escala): uma
            // diagonal assim tem ~1,4 px de espessura perpendicular, igual ao traço
            // do quadrado de maximizar (com 1 px ela teria só ~0,7 px e pareceria fina).
            const int ww = std::max(2, (int)std::lround(2.0f * u)); // largura do degrau
            const int cols = (int)std::lround(8.0f * u * closeScale); // largura do X (4..12 sem escala)
            const int rows = cols - ww + 1;                          // altura (diagonal a 45°)
            const int x0 = (int)std::lround(X(8.0f) - cols / 2.0f);  // centralizado em x = 8
            const int y0 = (int)std::lround(Y(8.0f)) - rows / 2;     // centralizado em y = 8
            gp::SolidBrush br(fg);
            for (int i = 0; i < rows; ++i) {
                const int dx = rows > 1 ? (int)std::lround(i * float(cols - ww) / (rows - 1)) : 0;
                g.FillRectangle(&br, x0 + dx, y0 + i, ww, 1);                // diagonal "\"
                g.FillRectangle(&br, x0 + cols - ww - dx, y0 + i, ww, 1);    // diagonal "/"
            }
            break;
        }
        // X sobre o vermelho: duas diagonais suavizadas (4.5..11.5). Diagonais
        // suavizadas parecem mais leves que linhas retas; +20% iguala o peso visual.
        gp::Pen xpen(fg, kGlyphStroke * u * 1.2f);
        xpen.SetStartCap(gp::LineCapFlat);
        xpen.SetEndCap(gp::LineCapFlat);
        const float lo = 8.0f - 3.5f * closeScale, hi = 8.0f + 3.5f * closeScale;
        g.DrawLine(&xpen, X(lo), Y(lo), X(hi), Y(hi));
        g.DrawLine(&xpen, X(hi), Y(lo), X(lo), Y(hi));
        break;
    }
    }
}

// ---------------------------------------------------------------------------
// Renderização do overlay (UpdateLayeredWindow, alfa por pixel)
// ---------------------------------------------------------------------------
static COLORREF FallbackBg(bool active) {
    bool light = SystemUsesLightTheme();
    if (light) return active ? RGB(243, 243, 243) : RGB(249, 249, 249);
    return active ? RGB(32, 32, 32) : RGB(43, 43, 43);
}

// Cores da barra de título por programa (exe|classe): [0] inativa, [1] ativa.
struct AppColors { COLORREF bg[2] = { 0, 0 }; bool valid[2] = { false, false }; };
static std::unordered_map<std::wstring, AppColors> g_appColors;

static void Render(Tracked& t) {
    ++g_stat.render;
    const int w = t.rc.right - t.rc.left, h = t.rc.bottom - t.rc.top;
    if (w <= 0 || h <= 0) return;

    const int slot = t.active ? 1 : 0;
    COLORREF bg = FallbackBg(t.active);
    bool known = true;
    if (t.bgSlotValid[slot]) bg = t.bgSlot[slot];
    else if (auto ac = g_appColors.find(t.appKey); ac != g_appColors.end() && ac->second.valid[slot])
        bg = ac->second.bg[slot]; // ainda sem leitura própria: cor lida em outra janela do programa
    else known = false;
    // Fade do Mica para uma cor ainda não conhecida (1ª vez neste programa): em vez
    // de ir para uma cor estimada, mantém a atual até a leitura no fim do fade.
    if (!known && t.fadeUntil && GetTickCount64() < t.fadeUntil + 200) bg = t.fromBg;
    float dim = t.active ? 1.0f : kBackdrop;
    if (t.transStart && t.transLinear && t.liveValid) {
        // Fade do DWM acompanhado pela cor real da barra: o fundo é a cor lida e a
        // opacidade dos ícones segue o mesmo progresso (projeção da cor lida no
        // segmento cor inicial -> cor final). Sem cor final conhecida (ou igual à
        // inicial), o progresso da opacidade é o do tempo.
        const float elapsed = (float)((long long)GetTickCount64() - (long long)t.transStart);
        const float pTime = std::clamp(t.transMs > 0 ? elapsed / t.transMs : 1.0f, 0.0f, 1.0f);
        const float dr = (float)GetRValue(bg) - GetRValue(t.fromBg), dg = (float)GetGValue(bg) - GetGValue(t.fromBg),
                    db = (float)GetBValue(bg) - GetBValue(t.fromBg);
        const float len2 = dr * dr + dg * dg + db * db;
        float e = pTime;
        if (known && len2 >= 9.0f) {
            const float lr = (float)GetRValue(t.liveBg) - GetRValue(t.fromBg), lg = (float)GetGValue(t.liveBg) - GetGValue(t.fromBg),
                        lb = (float)GetBValue(t.liveBg) - GetBValue(t.fromBg);
            e = std::clamp((lr * dr + lg * dg + lb * db) / len2, 0.0f, 1.0f);
        }
        e = std::max(e, t.liveE);
        t.liveE = e;
        // Fim: a barra chegou à cor final, ou passou bem do tempo previsto.
        if ((known && len2 >= 9.0f && e >= 0.98f) || elapsed >= t.transMs * 2 + 100) {
            t.transStart = 0;
            t.liveValid = false;
        } else {
            bg = t.liveBg;
            dim = t.fromDim + (dim - t.fromDim) * e;
        }
    } else if (t.transStart) {
        const float elapsed = (float)((long long)GetTickCount64() - (long long)t.transStart);
        float p = t.transMs > 0 ? std::max(0.0f, elapsed / t.transMs) : 1.0f;
        if (p >= 1.0f) {
            t.transStart = 0;
        } else {
            float e = t.transLinear ? std::max(p, t.liveE) : p * p * (3 - 2 * p); // linear ou suavização (smoothstep)
            if (t.transLinear) t.liveE = e;
            auto mix = [e](int a, int b) { return (BYTE)std::lround(a + (b - a) * e); };
            bg = RGB(mix(GetRValue(t.fromBg), GetRValue(bg)), mix(GetGValue(t.fromBg), GetGValue(bg)),
                     mix(GetBValue(t.fromBg), GetBValue(bg)));
            dim = t.fromDim + (dim - t.fromDim) * e;
        }
    }
    const bool icons = t.iconsShown[t.maximized ? 1 : 0];
    if (t.rendered && t.rW == w && t.rH == h && t.rCy == t.cy && t.rDim == dim && t.rHover == t.hover && t.rPressed == t.pressed &&
        t.rActive == t.active && t.rRounded == t.rounded && t.rMax == t.maximized && t.rClassic == t.classic &&
        t.rBg == bg && t.rKinds == t.kinds && t.rIcons == icons)
        return;

    // Área de desenho única, compartilhada por todos os overlays e reaproveitada
    // entre os quadros (cresce só quando um overlay maior aparece): evita criar e
    // destruir um bitmap a cada quadro, sem guardar um bitmap por overlay.
    static HDC s_dc = nullptr;
    static HBITMAP s_dib = nullptr;
    static void* s_bits = nullptr;
    static int s_w = 0, s_h = 0;
    if (!s_dc) s_dc = CreateCompatibleDC(nullptr);
    if (!s_dc) return;
    if (w > s_w || h > s_h) {
        const int nw = std::max(w, s_w), nh = std::max(h, s_h);
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof bi.bmiHeader;
        bi.bmiHeader.biWidth = nw;
        bi.bmiHeader.biHeight = -nh;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void* nbits = nullptr;
        HBITMAP ndib = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &nbits, nullptr, 0);
        if (!ndib) return;
        SelectObject(s_dc, ndib);
        if (s_dib) DeleteObject(s_dib);
        s_dib = ndib; s_bits = nbits; s_w = nw; s_h = nh;
    }
    HDC mem = s_dc;

    {
        gp::Bitmap bmp(w, h, s_w * 4, PixelFormat32bppPARGB, (BYTE*)s_bits);

        gp::Graphics g(&bmp);
        g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(gp::PixelOffsetModeHalf);
        g.SetCompositingQuality(gp::CompositingQualityHighQuality);
        // O overlay cobre até a borda superior e a direita da janela, inclusive a
        // borda de 1 px e o canto fora do contorno arredondado. Ali os pixels ficam
        // quase invisíveis (alfa 1/255): não alteram a borda nem o contorno, mas
        // recebem o mouse no lugar da janela, cujos botões originais acenderiam
        // (ex.: o fundo vermelho do fechar). Pixels com alfa 0 deixariam o mouse
        // passar para a janela.
        g.Clear(gp::Color(1, 0, 0, 0));

        const float s = t.dpi / 96.0f;
        const BYTE br = GetRValue(bg), bgG = GetGValue(bg), bb = GetBValue(bg);

        // Fundo opaco que esconde os botões originais, por dentro da borda de 1 px.
        // Quando a janela tem cantos arredondados, é recortado pelo contorno real.
        gp::SolidBrush bgBrush(gp::Color(255, br, bgG, bb));
        const auto geom = Layout(t, w, h);
        if (t.rounded) {
            // Contorno da janela em coordenadas do overlay (só o canto superior
            // direito importa: os demais ficam muito longe do overlay).
            const float left = (float)(t.frame.left + 1 - t.rc.left);
            const float top = (float)(t.frame.top + 1 - t.rc.top);
            const float right = (float)(t.frame.right - 1 - t.rc.left);
            const float bottom = (float)(t.frame.bottom - t.rc.top);
            const float r = kCornerRadius * s - 1.0f; // raio interno da borda
            gp::GraphicsPath shape;
            shape.AddLine(left, top, right - r, top);
            shape.AddArc(right - 2 * r, top, 2 * r, 2 * r, 270.0f, 90.0f);
            shape.AddLine(right, top + r, right, bottom);
            shape.AddLine(right, bottom, left, bottom);
            shape.CloseFigure();
            g.FillPath(&bgBrush, &shape);
            // Recorta os ícones pelo contorno só se algum círculo chegar ao canto
            // arredondado (o recorte é caro e, fora do canto, não muda nenhum pixel).
            bool nearCorner = false;
            for (const BtnGeom& b : geom)
                if (b.cx + b.d / 2 + 1 > right - r && b.cy - b.d / 2 - 1 < top + r) nearCorner = true;
            if (nearCorner) g.SetClip(&shape);
        } else {
            const float top = t.maximized ? 0.0f : (float)(t.frame.top + 1 - t.rc.top);
            const float right = t.maximized ? (float)w : (float)(t.frame.right - 1 - t.rc.left);
            g.FillRectangle(&bgBrush, 0.0f, top, right, (float)h - top);
        }

        // Cor do texto da headerbar conforme o fundo (claro/escuro)
        double lum = 0.2126 * br + 0.7152 * bgG + 0.0722 * bb;
        bool dark = lum < 128;
        BYTE fr = dark ? 255 : 0, fgc = dark ? 255 : 0, fb = dark ? 255 : 0;
        float fgA = dark ? 1.0f : 0.8f;

        // Alinhamento vertical ainda não calculado: só o fundo (ver IconsAligned)
        for (size_t i = 0; icons && i < geom.size(); ++i) {
            const BtnGeom& b = geom[i];
            const bool isClose = t.kinds[i] == Kind::Close;
            const bool pressed = (int)i == t.pressed && (int)i == t.hover;
            const bool hover = (int)i == t.hover || (int)i == t.pressed;
            auto A = [dim](float v) { return (BYTE)std::lround(255 * std::clamp(v, 0.0f, 1.0f) * dim); };
            const float x0 = b.cx - b.d / 2, y0 = b.cy - b.d / 2;

            // Fechar vermelho: sempre nos apps modernos. Nos apps Win32 clássicos ele
            // fica como os outros botões, só o símbolo em repouso, e o fundo vermelho
            // aparece com o mouse em cima ou ao clicar.
            const bool redClose = isClose && (!t.classic || hover || pressed);

            // Círculo flat: só o preenchimento sólido, sem contorno nem relevo
            if (redClose) {
                COLORREF red = pressed ? kCloseActive : hover ? kCloseHover : kCloseNormal;
                gp::SolidBrush circle(gp::Color(A(1.0f), GetRValue(red), GetGValue(red), GetBValue(red)));
                g.FillEllipse(&circle, x0, y0, b.d, b.d);
            } else {
                float a = pressed ? kAlphaActive : hover ? kAlphaHover : kAlphaNormal;
                gp::SolidBrush circle(gp::Color(A(a * fgA), fr, fgc, fb));
                g.FillEllipse(&circle, x0, y0, b.d, b.d);
            }

            float u = s * (b.d / (kCircle * s));
            gp::Color fg = redClose ? gp::Color(A(1.0f), 255, 255, 255)
                                    : gp::Color(A(fgA), fr, fgc, fb);
            DrawIcon(g, t.kinds[i], t.maximized, b.cx, b.cy, u, fg, /*crisp*/ !redClose,
                     t.classic ? kClassicCloseScale : 1.0f);
        }
    }

    POINT dst{ t.rc.left, t.rc.top }, src{ 0, 0 };
    SIZE sz{ w, h };
    BLENDFUNCTION bf{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    GdiFlush();
    UpdateLayeredWindow(t.wnd, nullptr, &dst, &sz, mem, &src, 0, &bf, ULW_ALPHA);
    if (t.visible) t.placedRc = t.rc; // UpdateLayeredWindow já levou o overlay à posição

    t.rendered = true;
    t.rW = w; t.rH = h; t.rCy = t.cy; t.rDim = dim; t.rHover = t.hover; t.rPressed = t.pressed;
    t.rActive = t.active; t.rRounded = t.rounded; t.rMax = t.maximized; t.rClassic = t.classic;
    t.rBg = bg; t.rKinds = t.kinds; t.rIcons = icons;
}

static bool PointShowsTarget(const Tracked& t, POINT p) {
    HWND at = WindowFromPoint(p);
    return at && GetAncestor(at, GA_ROOT) == t.target;
}

static bool SimilarColor(COLORREF a, COLORREF b) {
    return std::abs(GetRValue(a) - GetRValue(b)) <= 6 &&
           std::abs(GetGValue(a) - GetGValue(b)) <= 6 &&
           std::abs(GetBValue(a) - GetBValue(b)) <= 6;
}

// Lê um retângulo de pixels da tela em uma única cópia (BitBlt), linha a linha
// (índice = linha * largura + coluna).
static std::vector<COLORREF> CaptureRect(int x0, int y0, int w, int n) {
    std::vector<COLORREF> out;
    if (n <= 0 || w <= 0) return out;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -n;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    HBITMAP dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (dib) {
        HGDIOBJ old = SelectObject(mem, dib);
        if (BitBlt(mem, 0, 0, w, n, screen, x0, y0, SRCCOPY)) {
            GdiFlush();
            const DWORD* px = (const DWORD*)bits;
            out.reserve((size_t)w * n);
            for (int i = 0; i < w * n; ++i)
                out.push_back(RGB((px[i] >> 16) & 0xFF, (px[i] >> 8) & 0xFF, px[i] & 0xFF));
        }
        SelectObject(mem, old);
        DeleteObject(dib);
    }
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return out;
}

static std::vector<COLORREF> CaptureColumn(int x, int y0, int y1) { return CaptureRect(x, y0, 1, y1 - y0); }

// Cor predominante de uma sequência de pixels (agrupando tons parecidos). Muitos
// apps desenham ícones colados aos botões (ex.: o Visual Studio Installer, com os
// ícones de tema e feedback): um único pixel ao lado dos botões pode cair na borda
// suavizada de um ícone, e o fundo sairia cinza numa barra branca.
static COLORREF DominantColor(const COLORREF* px, int n) {
    int best = 0, bestCount = -1;
    for (int i = 0; i < n; ++i) {
        int c = 0;
        for (int j = 0; j < n; ++j) c += SimilarColor(px[i], px[j]);
        if (c > bestCount) { bestCount = c; best = i; }
    }
    return px[best];
}

// Largura (px a 100%) da faixa à esquerda dos botões usada para ler a cor da barra.
static constexpr int kSampleSpan = 40;

// Coluna da faixa (sw colunas, linha a linha) mais próxima dos botões que tem uma
// cor só de y0 até y1 (exclusive): é o fundo puro da barra, sem botões, ícones nem
// texto do app. A cor predominante da faixa não basta: um botão do app largo ao
// lado dos botões (ex.: "Abrir com" do Fotos) ocupa quase toda a faixa, e o fundo
// dos ícones saía com a cor dele. Botões e ícones do app são mais baixos que os
// botões da janela, então a coluna deles nunca tem uma cor só. -1 se não houver.
static int UniformColumn(const std::vector<COLORREF>& rect, int sw, int y0, int y1) {
    if (y1 - y0 < 2) return -1;
    for (int i = sw - 1; i >= 0; --i) {
        const COLORREF ref = rect[(size_t)y0 * sw + i];
        bool ok = true;
        for (int y = y0 + 1; y < y1 && ok; ++y) ok = SimilarColor(rect[(size_t)y * sw + i], ref);
        if (ok) return i;
    }
    return -1;
}

// Amostra a cor da barra de título logo à esquerda dos botões e, se ainda não
// for conhecida, mede a altura real da barra (onde a cor de fundo termina).
// Só age se a coluna estiver visível (não coberta por outra janela).

// O ponto está perto de alguma janela que fica à frente da janela alvo? A sombra
// dela (que não é uma janela e não é detectada por WindowFromPoint) escurece a
// barra de título ali, e a cor lida sairia errada. Só olha as janelas visíveis
// acima da alvo na ordem Z, com a área de sombra (margin) ao redor.
static bool NearWindowAbove(HWND target, POINT p, int margin, int marginUp) {
    for (HWND w = GetWindow(target, GW_HWNDPREV); w; w = GetWindow(w, GW_HWNDPREV)) {
        if (!IsWindowVisible(w) || IsIconic(w) || IsCloaked(w)) continue;
        if (GetWindowLongW(w, GWL_EXSTYLE) & WS_EX_TRANSPARENT) continue; // camadas "clique passa"
        DWORD pid = 0;
        GetWindowThreadProcessId(w, &pid);
        if (pid == g_pid) continue; // overlays deste programa não têm sombra
        RECT r = VisibleFrame(w);
        if (r.right - r.left <= 0 || r.bottom - r.top <= 0) continue;
        // A sombra das janelas do Windows 11 é menor para cima do que para os lados/baixo.
        r.left -= margin; r.right += margin; r.bottom += margin; r.top -= marginUp;
        if (PtInRect(&r, p)) return true;
    }
    return false;
}

static int KnownCaption(const Tracked& t);

static void SampleTitleBar(Tracked& t) {
    ++g_stat.sample;
    const float s = t.dpi / 96.0f;
    const int x = t.frame.right + t.relLeft - (int)std::lround(4 * s);
    if (x < t.frame.left) return;
    // Janela maximizada com barra própria (Word, Excel, PowerPoint...): a área dos
    // botões informada pelo DWM começa na borda escondida fora da tela (8 px acima
    // do topo visível), e só uma parte dela aparece. A leitura usa só a parte
    // visível, e o limite de busca da base da barra compensa o trecho escondido.
    // Sem isso, a barra de 48 px do Office não era encontrada (limite em 46 px), os
    // ícones ficavam acima do centro e o hover dos botões originais aparecia embaixo.
    const int rawTop = t.frame.top + t.relTop;
    const int btnTop = std::max<int>(rawTop, t.frame.top);
    const int btnBottom = t.frame.top + t.relBottom;
    if (btnBottom - btnTop < 2) return;
    const int btnMid = (btnTop + btnBottom) / 2;
    const int limit = btnBottom + (int)std::lround(24 * s) + (btnTop - rawTop);
    const int margin = (int)std::lround(kShadowMargin * s), marginUp = (int)std::lround(kShadowMarginUp * s);
    auto clean = [&](POINT p) { return PointShowsTarget(t, p) && !NearWindowAbove(t.target, p, margin, marginUp); };
    const int slot = t.active ? 1 : 0;
    auto store = [&](COLORREF c) {
        t.bgSlot[slot] = c;
        t.bgSlotValid[slot] = true;
        // Guarda a cor para as próximas janelas do mesmo programa
        if (!t.appKey.empty()) {
            AppColors& ac = g_appColors[t.appKey];
            ac.bg[slot] = c;
            ac.valid[slot] = true;
        }
    };

    // Ponto de leitura coberto, ou sob a sombra de uma janela à frente (a sombra
    // escurece a barra): lê a cor em outro ponto livre da barra, mais à esquerda,
    // perto do topo (acima de caixas de pesquisa, abas e títulos). A altura não é
    // medida nesse caso. Sem nenhum ponto livre, tenta de novo em 2 s.
    if (!clean({ x, btnMid })) {
        const int step = (int)std::lround(24 * s);
        const int yy = t.frame.top + (int)std::lround(3 * s);
        for (int xx = x - step; xx > t.frame.left + step; xx -= step) {
            if (!clean({ xx, yy })) continue;
            auto px = CaptureColumn(xx, yy, yy + 1);
            if (px.empty()) break;
            store(px[0]);
            return;
        }
        if (!t.bgSlotValid[slot]) t.bgSampleAt = GetTickCount64() + 2000;
        return;
    }

    const int mx = t.maximized ? 1 : 0;
    // A altura da barra é conferida de novo a cada leitura (não só na 1ª): uma
    // medição feita antes de o app terminar de desenhar (ex.: Explorer recém-aberto,
    // ainda sem a barra de ferramentas) sai maior que a real e é corrigida depois.
    const bool measure = clean({ x, limit - 1 });
    // Lê uma faixa à esquerda dos botões, não um pixel só: ícones do app colados
    // aos botões (ex.: Visual Studio Installer) deixariam a cor errada. A faixa
    // encolhe para 1 px se a ponta esquerda estiver coberta ou sob uma sombra.
    int span = (int)std::lround(kSampleSpan * s);
    if (x - span < t.frame.left || !clean({ x - span, btnMid })) span = 0;
    const int x0 = x - span, sw = span + 1;
    // Mouse perto da faixa: um botão do app ali pode estar com hover (ex.: o de
    // feedback do Visual Studio Installer) e a cor sairia errada. Lê mais tarde.
    if (t.bgSlotValid[slot]) {
        POINT cur{};
        const int nearPx = (int)std::lround(60 * s);
        if (GetCursorPos(&cur) && cur.x >= x0 - nearPx && cur.x <= x + nearPx &&
            cur.y >= t.frame.top && cur.y < limit + nearPx) {
            t.bgSampleAt = GetTickCount64() + 500;
            return;
        }
    }
    const int y1 = measure ? limit : btnBottom;
    auto rect = CaptureRect(x0, btnTop, sw, y1 - btnTop);
    if (rect.empty()) return;
    auto at = [&](int i, int y) { return rect[(size_t)(y - btnTop) * sw + i]; };
    std::vector<COLORREF> mid(sw);
    for (int i = 0; i < sw; ++i) mid[i] = at(i, btnMid);
    const COLORREF dom = DominantColor(mid.data(), sw);
    // Coluna usada para a cor e a altura: a mais próxima dos botões com uma cor só
    // na altura dos botões (ver UniformColumn). Sem nenhuma assim, a mais próxima
    // que só tem a cor predominante; senão, a mais próxima com ela no meio.
    int ci = UniformColumn(rect, sw, 1, btnBottom - btnTop - 1);
    for (int i = sw - 1; i >= 0 && ci < 0; --i) {
        bool ok = true;
        for (int y = btnTop + 1; y < btnBottom - 1 && ok; ++y) ok = SimilarColor(at(i, y), dom);
        if (ok) ci = i;
    }
    for (int i = sw - 1; i >= 0 && ci < 0; --i)
        if (SimilarColor(mid[i], dom)) ci = i;
    std::vector<COLORREF> col(y1 - btnTop);
    for (int y = btnTop; y < y1; ++y) col[y - btnTop] = at(ci, y);

    const COLORREF ref = col[btnMid - btnTop];
    store(ref);

    if (!measure) return;
    // Janela clássica (título desenhado pelo sistema, área cliente começa abaixo
    // dele): a barra tem exatamente a altura dos botões. Só janelas cujo conteúdo
    // se estende sob o título (Explorer, Bloco de Notas, UWP, Chrome...) podem ter
    // uma barra mais alta que os botões.
    POINT c0{ 0, 0 };
    ClientToScreen(t.target, &c0);
    if (c0.y >= btnBottom - 1) {
        t.capRel[mx] = t.relBottom;
        t.capValid[mx] = true;
        return;
    }
    int y = btnBottom;
    while (y < limit && SimilarColor(col[y - btnTop], ref)) ++y;
    // Se a cor não mudou até o limite, não há uma borda clara: mantém a altura dos
    // botões. Numa janela recém-aberta isso pode ser só o app ainda sem pintar:
    // nesse caso a medição não é dada como definitiva e é repetida depois.
    if (y >= limit && t.bgExtraSamples > 0) return;
    int cap = (y < limit) ? y - t.frame.top : t.relBottom;
    // Apps UWP com o conteúdo da mesma cor da barra (ex.: Configurações): não há
    // borda visível, mas a linha de título deles (título, caixa de pesquisa) tem a
    // altura padrão de 48 px, a mesma da Microsoft Store, que tem borda.
    if (y >= limit && t.uwp)
        cap = std::max(cap, (int)std::lround(kUwpCaption * s) + (t.maximized ? 0 : 1));
    // Sem borda, mas a altura da barra deste programa já é conhecida (medida antes,
    // com borda): a leitura atual é inconclusiva, não a prova errada. Ex.: WhatsApp
    // ao abrir mostra uma tela de carregamento sem a linha abaixo do título, e a
    // altura dos botões (menor que a barra) desalinhava os ícones até a próxima leitura.
    if (y >= limit && !t.uwp)
        if (const int known = KnownCaption(t); known > 0) cap = known;
    t.capRel[mx] = cap;
    t.capValid[mx] = true;
}

// Janelas recém-abertas: muitos apps abrem com uma cor (ex.: a tela branca de
// abertura das Configurações) e só depois de alguns centésimos de segundo passam
// à cor final, com uma transição. Durante kFollowMs, a cada ~16 ms o fundo dos
// ícones acompanha a cor atual da barra (um pixel ao lado dos botões, se estiver
// livre de outras janelas e sombras). Os caches do programa não são alterados
// aqui: no fim, uma leitura normal grava a cor final.
static void ArmWake();
// Cor atual da barra logo à esquerda dos botões (faixa livre de outras janelas,
// sombras e do mouse). false se não der para ler com segurança agora.
static bool SampleBarNow(const Tracked& t, COLORREF& out) {
    const float s = t.dpi / 96.0f;
    const int x = t.frame.right + t.relLeft - (int)std::lround(4 * s);
    const int relTop = std::max(t.relTop, 0); // só a parte visível (ver SampleTitleBar)
    const int y = (2 * t.frame.top + relTop + t.relBottom) / 2;
    if (t.relBottom - relTop < 2 || x < t.frame.left || !PointShowsTarget(t, { x, y }) ||
        NearWindowAbove(t.target, { x, y }, (int)std::lround(kShadowMargin * s),
                        (int)std::lround(kShadowMarginUp * s)))
        return false;
    // Faixa à esquerda dos botões, como em SampleTitleBar (ícones colados aos botões)
    int span = (int)std::lround(kSampleSpan * s);
    if (x - span < t.frame.left || !PointShowsTarget(t, { x - span, y })) span = 0;
    if (POINT cur{}; GetCursorPos(&cur) && cur.x >= x - span - 60 * s && cur.x <= x + 60 * s &&
                     cur.y >= t.frame.top && cur.y <= y + 60 * s)
        return false; // mouse perto da faixa: possível hover de um botão do app
    // Lê a faixa na altura dos botões: a coluna com uma cor só é o fundo da barra.
    const int top = t.frame.top + relTop, rows = t.relBottom - relTop, sw = span + 1;
    auto rect = rows > 0 ? CaptureRect(x - span, top, sw, rows) : std::vector<COLORREF>{};
    if (rect.empty()) return false;
    if (const int ci = UniformColumn(rect, sw, 1, rows - 1); ci >= 0) {
        out = rect[(size_t)(y - top) * sw + ci];
        return true;
    }
    std::vector<COLORREF> px(rect.begin() + (size_t)(y - top) * sw, rect.begin() + (size_t)(y - top + 1) * sw);
    COLORREF c = DominantColor(px.data(), (int)px.size());
    for (int i = (int)px.size() - 1; i >= 0; --i) // o tom mais próximo dos botões
        if (SimilarColor(px[i], c)) { c = px[i]; break; }
    out = c;
    return true;
}

// Fade ativo/inativo do DWM: a cada quadro lê a cor real da barra, para que o
// fundo e a opacidade dos ícones acompanhem exatamente o esmaecimento do Windows
// (início e velocidade variam com a carga do sistema e o app).
static void FadeLiveSample(Tracked& t) {
    if (!t.transStart || !t.transLinear) return;
    COLORREF c;
    if (SampleBarNow(t, c)) { t.liveBg = c; t.liveValid = true; }
}

static void FollowBars() {
    const ULONGLONG now = GetTickCount64();
    bool any = false, fast = false;
    for (auto& [h, tp] : g_tracked) {
        Tracked& t = *tp;
        if (!t.followUntil) continue;
        if (now >= t.followUntil) { t.followUntil = 0; t.bgSampleAt = now; continue; }
        any = true;
        fast |= now < t.followFastUntil;
        if (!t.wnd || !t.visible || t.transStart) continue;
        COLORREF c;
        if (!SampleBarNow(t, c)) continue;
        const int slot = t.active ? 1 : 0;
        if (t.bgSlotValid[slot] && t.bgSlot[slot] == c) continue;
        t.bgSlot[slot] = c;
        t.bgSlotValid[slot] = true;
        Render(t);
    }
    if (!any) KillTimer(g_main, kTimerFollow);
    else if (!fast) SetTimer(g_main, kTimerFollow, kFollowSlowStep, nullptr); // fase lenta
    ArmWake(); // leitura final agendada (bgSampleAt)
}

// ---------------------------------------------------------------------------
// Ordem Z: o overlay deve ficar imediatamente acima da janela alvo.
// ---------------------------------------------------------------------------
static bool HasTopmost(HWND h) { return (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0; }

// A janela alvo (ou uma janela possuída por ela) está em primeiro plano?
static bool TargetIsForeground(HWND target) {
    for (HWND w = GetForegroundWindow(); w; w = GetWindow(w, GW_OWNER))
        if (w == target) return true;
    return false;
}

static void PlaceOverlay(Tracked& t) {
    ++g_stat.place;
    const bool targetTop = HasTopmost(t.target);
    const UINT base = SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW;
    const int w = t.rc.right - t.rc.left, h = t.rc.bottom - t.rc.top;

    // Promovido para um clique: mantém acima de tudo enquanto o botão estiver
    // pressionado e um pouco depois (a janela pode subir na ordem Z ao receber o
    // clique, ao iniciar o arraste do título ou ao soltar o botão).
    // Só move/redimensiona se algo mudou (evita chamadas a SetWindowPos à toa)
    auto moveOnly = [&]() {
        if (t.visible && EqualRect(&t.placedRc, &t.rc)) return;
        const bool sameSize = t.placedRc.right - t.placedRc.left == w && t.placedRc.bottom - t.placedRc.top == h;
        if (t.visible && sameSize && IsWindowVisible(t.wnd)) {
            // Só a posição mudou (ex.: arrastando a janela): numa janela layered, mover
            // pelo UpdateLayeredWindow é bem mais barato que SetWindowPos (não gera as
            // mensagens de posição nem recalcula a área da janela).
            POINT pt{ t.rc.left, t.rc.top };
            if (UpdateLayeredWindow(t.wnd, nullptr, &pt, nullptr, nullptr, nullptr, 0, nullptr, 0)) {
                t.placedRc = t.rc;
                return;
            }
        }
        SetWindowPos(t.wnd, nullptr, t.rc.left, t.rc.top, w, h, base | SWP_NOZORDER | SWP_NOREDRAW | SWP_NOCOPYBITS);
        t.placedRc = t.rc;
    };

    if (t.promotedUntil) {
        if (t.promoteHold || GetTickCount64() < t.promotedUntil) {
            moveOnly();
            return;
        }
        t.promotedUntil = 0;
    }

    for (int pass = 0; pass < 2; ++pass) {
        const bool ovTop = HasTopmost(t.wnd);
        HWND prev = GetWindow(t.target, GW_HWNDPREV);
        HWND after;
        if (prev == t.wnd) {
            if (ovTop == targetTop) {
                moveOnly();
                return;
            }
            after = targetTop ? HWND_TOPMOST : HWND_NOTOPMOST;
        } else if (!prev) {
            after = targetTop ? HWND_TOPMOST : HWND_NOTOPMOST;
        } else if (!targetTop && HasTopmost(prev)) {
            after = HWND_NOTOPMOST; // alvo é a primeira janela não-topmost
        } else {
            after = prev;
        }
        SetWindowPos(t.wnd, after, t.rc.left, t.rc.top, w, h, base);
        t.placedRc = t.rc;
        if (HasTopmost(t.wnd) == targetTop) return;
        // Ainda na faixa errada (topmost x normal): corrige a faixa e reposiciona.
        SetWindowPos(t.wnd, targetTop ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
}

static void ScheduleReconcile();

static void HideOverlay(Tracked& t) {
    if (t.wnd && t.visible) ShowWindow(t.wnd, SW_HIDE);
    t.visible = false;
    t.placedRc = {};
    t.promotedUntil = 0;
    t.promoteHold = false;
}

// ---------------------------------------------------------------------------
// Atualização de uma janela alvo
// ---------------------------------------------------------------------------
static bool IsCandidate(HWND h) {
    if (!IsWindowVisible(h) || IsIconic(h)) return false;
    if (GetAncestor(h, GA_ROOT) != h) return false;
    DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
    if (pid == g_pid) return false;
    LONG style = GetWindowLongW(h, GWL_STYLE), ex = GetWindowLongW(h, GWL_EXSTYLE);
    if (style & WS_CHILD) return false;
    if (ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) return false;
    if (!(style & WS_CAPTION) && !(style & WS_SYSMENU) && !(style & WS_THICKFRAME)) return false;
    // Do mais barato ao mais caro: IsCloaked consulta o DWM (outro processo).
    wchar_t cls[64]{};
    GetClassNameW(h, cls, 64);
    if (!wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW") || !wcscmp(cls, L"Shell_TrayWnd") ||
        !wcscmp(cls, L"Shell_SecondaryTrayWnd"))
        return false;
    if (CannotControl(pid)) return false;
    if (IsHungAppWindow(h)) return false;
    if (IsCloaked(h)) return false;
    return true;
}

static void SetTransitionsDisabled(HWND h, BOOL disabled) {
    DwmSetWindowAttribute(h, DWMWA_TRANSITIONS_FORCEDISABLED, &disabled, sizeof disabled);
}

// Janelas cujas animações do Windows este programa desligou (para religá-las
// ao pausar ou sair).
static std::unordered_set<HWND> g_animDisabled;
static std::unordered_map<HWND, ULONGLONG> g_rgnHidden; // janelas UWP fechando, escondidas (ver DoAction)

static void DisableAnimations(HWND h) {
    if (g_animDisabled.insert(h).second) SetTransitionsDisabled(h, TRUE);
}

static void RestoreAnimations(HWND h) {
    if (g_animDisabled.erase(h) && IsWindow(h)) SetTransitionsDisabled(h, FALSE);
}

static void RestoreAllAnimations() {
    for (HWND h : g_animDisabled)
        if (IsWindow(h)) SetTransitionsDisabled(h, FALSE);
    g_animDisabled.clear();
}

// Janela de aplicativo recém-criada (ainda invisível) que provavelmente terá
// barra de título: desliga já a animação de abertura, antes de ela aparecer.
static bool LooksLikeAppWindow(HWND h) {
    if (GetAncestor(h, GA_ROOT) != h) return false;
    const LONG st = GetWindowLongW(h, GWL_STYLE), ex = GetWindowLongW(h, GWL_EXSTYLE);
    if (st & WS_CHILD) return false;
    if (ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) return false;
    if ((st & WS_CAPTION) != WS_CAPTION && !(st & WS_THICKFRAME)) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid == g_pid || CannotControl(pid)) return false;
    return true;
}

// Cache por programa: a posição dos botões medida numa janela vale para as
// próximas do mesmo executável/classe/escala/estado (abrem com os botões GNOME
// já no lugar, sem esperar a medição).
static std::unordered_map<std::wstring, Geometry> g_appGeometry;
static std::unordered_map<DWORD, std::wstring> g_exeNames;

// Apps de pacote (…\WindowsApps\Nome_Versão_Arq_Recurso_Editor\…): tira a versão e
// a arquitetura da pasta (fica Nome__Editor), para que os caches por programa
// continuem valendo depois de uma atualização do app (ex.: WhatsApp).
static std::wstring StripPackageVersion(std::wstring s) {
    static const wchar_t kDir[] = L"\\WindowsApps\\";
    const size_t p = s.find(kDir);
    if (p == std::wstring::npos) return s;
    const size_t b = p + wcslen(kDir), e = s.find(L'\\', b);
    if (e == std::wstring::npos) return s;
    const std::wstring folder = s.substr(b, e - b);
    const size_t u1 = folder.find(L'_'), uN = folder.rfind(L'_');
    if (u1 == std::wstring::npos || uN == u1) return s;
    return s.substr(0, b) + folder.substr(0, u1) + L"__" + folder.substr(uN + 1) + s.substr(e);
}

static const std::wstring& ExeName(DWORD pid) {
    auto it = g_exeNames.find(pid);
    if (it != g_exeNames.end()) return it->second;
    std::wstring name;
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t buf[MAX_PATH]; DWORD n = MAX_PATH;
        if (QueryFullProcessImageNameW(p, 0, buf, &n)) name = StripPackageVersion(std::wstring(buf, n));
        CloseHandle(p);
    }
    return g_exeNames.emplace(pid, name).first->second;
}

// Identifica o programa de uma janela (exe|classe). Apps UWP (Configurações,
// Microsoft Store, Calculadora...) ficam todos dentro de janelas do mesmo processo
// (ApplicationFrameHost.exe, classe ApplicationFrameWindow), cada um com uma
// barra de título diferente: nesse caso o programa é o do app hospedado (dono da
// CoreWindow filha) ou, enquanto ela não aparece, o título da janela.
static std::wstring AppIdentity(HWND h, bool byTitle = false, bool* hosted = nullptr) {
    if (hosted) *hosted = false;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    wchar_t cls[128]{};
    GetClassNameW(h, cls, 128);
    std::wstring id = ExeName(pid) + L"|" + cls;
    if (!wcscmp(cls, L"ApplicationFrameWindow")) {
        if (HWND core = byTitle ? nullptr : FindWindowExW(h, nullptr, L"Windows.UI.Core.CoreWindow", nullptr)) {
            DWORD cpid = 0;
            GetWindowThreadProcessId(core, &cpid);
            if (cpid && cpid != pid) {
                if (hosted) *hosted = true; // identificado pelo app hospedado: não muda mais
                return id + L"|" + ExeName(cpid);
            }
        }
        wchar_t title[128]{};
        GetWindowTextW(h, title, 128);
        if (!title[0]) return L""; // app ainda não identificado: sem cache
        id += L"|";
        id += title;
    }
    return id;
}

// Vazia quando o programa ainda não pode ser identificado (janela UWP recém-criada):
// nesse caso nenhum cache é lido nem gravado.
static std::wstring AppGeometryKey(HWND h, UINT dpi, bool maximized, LONG style, bool byTitle = false) {
    std::wstring id = AppIdentity(h, byTitle);
    if (id.empty()) return id;
    return id + L"|" + std::to_wstring(dpi) + (maximized ? L"|M|" : L"|N|") + std::to_wstring(style);
}

// Altura real da barra de título por programa/escala/estado (mesma chave de
// AppGeometryKey), guardada só na memória enquanto o app roda (nada é gravado em
// disco). Toda janela ainda não medida usa a altura conhecida do programa: os
// ícones aparecem já centralizados, sem se mover depois.
struct AppCaption { int relTop = 0, relBottom = 0, capRel = 0; };
static std::unordered_map<std::wstring, AppCaption> g_appCaption;
static unsigned g_appCaptionGen = 1; // muda a cada alteração (invalida os caches das janelas)

// Altura da barra já confirmada para o programa desta janela (mesma escala, estado
// e área dos botões), ou -1.
static int KnownCaption(const Tracked& t) {
    const auto ac = g_appCaption.find(AppGeometryKey(t.target, t.dpi, t.maximized, t.keyStyle));
    if (ac == g_appCaption.end() || ac->second.relTop != t.relTop || ac->second.relBottom != t.relBottom) return -1;
    return ac->second.capRel;
}

static void RememberAppCaption(const std::wstring& key, int relTop, int relBottom, int capRel) {
    AppCaption& c = g_appCaption[key];
    if (c.relTop == relTop && c.relBottom == relBottom && c.capRel == capRel) return;
    c.relTop = relTop; c.relBottom = relBottom; c.capRel = capRel;
    ++g_appCaptionGen;
}

static void SaveGeometry(Tracked& t, int mx) {
    Geometry& g = t.geo[mx];
    g.valid = true;
    g.hasButtons = t.hasButtons;
    g.ncReliable = t.ncReliable;
    // A altura da barra só continua válida se a área dos botões não mudou
    if (g.relTop != t.relTop || g.relBottom != t.relBottom) g.capValid = false;
    g.relLeft = t.relLeft; g.relTop = t.relTop; g.relBottom = t.relBottom;
    g.kinds = t.kinds;
    if (t.capValid[mx]) { g.capValid = true; g.capRel = t.capRel[mx]; }
}

static void LoadGeometry(Tracked& t, int mx) {
    const Geometry& g = t.geo[mx];
    t.hasButtons = g.hasButtons;
    t.ncReliable = g.ncReliable;
    t.relLeft = g.relLeft; t.relTop = g.relTop; t.relBottom = g.relBottom;
    t.kinds = g.kinds;
    if (g.capValid) { t.capRel[mx] = g.capRel; t.capValid[mx] = true; }
}

static void EnsureOverlay(Tracked& t) {
    if (t.wnd) return;
    t.wnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                            kOverlayClass, L"", WS_POPUP, 0, 0, 1, 1,
                            nullptr, nullptr, g_inst, &t);
}

static void UpdateTarget(Tracked& t, bool allowScan, bool candidateChecked = false) {
    HWND h = t.target;
    if (g_paused || !IsWindow(h) || (!candidateChecked && !IsCandidate(h))) { HideOverlay(t); return; }
    if (g_rgnHidden.count(h)) { HideOverlay(t); return; } // fechando (janela já escondida)

    RECT frame = VisibleFrame(h);
    if (IsFullscreen(h, frame) && !IsZoomed(h)) { HideOverlay(t); return; }

    t.dpi = GetDpiForWindow(h);
    t.maximized = IsZoomed(h) != FALSE;
    LONG style = GetWindowLongW(h, GWL_STYLE) & (WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_THICKFRAME);

    bool keyChanged = !t.scanned || t.keyDpi != t.dpi || t.keyMax != t.maximized || t.keyStyle != style;
    bool retry = t.scanned && !t.hasButtons && GetTickCount64() >= t.retryAt;
    const ULONGLONG now = GetTickCount64();
    const bool delayed = !keyChanged && t.rescanAt && now >= t.rescanAt && allowScan;
    if (keyChanged || retry || delayed) {
        const int mxNow = t.maximized ? 1 : 0;
        // Só alternou entre normal e maximizada, e a posição dos botões nesse
        // estado já é conhecida: usa-a na hora, sem medir enquanto o app ainda
        // reorganiza a barra de título. As novas medições confirmam depois.
        const bool onlyMaxChanged = t.scanned && t.keyDpi == t.dpi && t.keyStyle == style &&
                                    t.keyMax != t.maximized;
        if (keyChanged && !onlyMaxChanged) { // janela nova, ou mudou escala/estilo
            t.capValid[0] = t.capValid[1] = false;
            t.geo[0].valid = t.geo[1].valid = false;
            t.iconsShown[0] = t.iconsShown[1] = false;
        }
        // Posição imediata, sem consultar o app (que pode estar inicializando):
        //  1) a desta janela nesse estado; 2) a de outra janela do mesmo programa;
        //  3) a área informada pelo Windows (provisória). A medição precisa vem
        //  150 ms / 600 ms depois (ou 250 ms numa janela nova).
        if (t.appKey.empty()) {
            // Janela nova: identifica o programa e usa as cores de barra já conhecidas dele
            wchar_t cls[128]{};
            GetClassNameW(h, cls, 128);
            t.appKey = AppIdentity(h);
            t.uwp = wcscmp(cls, L"ApplicationFrameWindow") == 0;
            // Gerenciador de Tarefas do Windows 11 (posição dos ícones própria)
            t.taskManager = wcscmp(cls, L"TaskManagerWindow") == 0;
            t.oneDriveHost = wcscmp(cls, L"OneDrive Host") == 0;
            if (auto ac = g_appColors.find(t.appKey); ac != g_appColors.end()) {
                for (int i = 0; i < 2; ++i)
                    if (ac->second.valid[i] && !t.bgSlotValid[i]) {
                        t.bgSlot[i] = ac->second.bg[i];
                        t.bgSlotValid[i] = true;
                    }
            }
            t.bgExtraSamples = 2; // relê a cor depois que o app terminar de pintar
            t.followFastUntil = GetTickCount64() + kFollowMs; // e acompanha a barra enquanto ela muda
            t.followUntil = GetTickCount64() + kFollowSlowMs;
            SetTimer(g_main, kTimerFollow, 16, nullptr);
        }
        bool instant = false;
        if (keyChanged) {
            const std::wstring key = AppGeometryKey(h, t.dpi, t.maximized, style);
            if (t.geo[mxNow].valid) {
                LoadGeometry(t, mxNow);
                t.geoProvisional = false;
                instant = true;
            } else if (auto ag = g_appGeometry.find(key); ag != g_appGeometry.end()) {
                t.geo[mxNow] = ag->second;
                LoadGeometry(t, mxNow);
                t.geoProvisional = false;
                instant = true;
            } else if (!t.scanned && GeometryFromDwm(t, frame)) {
                t.hasButtons = true; // provisória: não vai para os caches
                t.geoProvisional = true;
                instant = true;
            }
        }
        if (instant) {
            const bool fresh = !t.scanned;
            t.scanned = true;
            t.keyDpi = t.dpi; t.keyMax = t.maximized; t.keyStyle = style;
            t.rescansLeft = 2; t.rescanAt = now + (fresh ? 250 : 150);
            t.retryDelay = 3000;
            t.retryAt = now + t.retryDelay;
            t.bgSampleAt = now + 150;
        } else {
            if (!allowScan) { ScheduleReconcile(); HideOverlay(t); return; }
            // Mudou de estado: agenda novas medições (150 ms e 600 ms depois), para
            // pegar a barra de título já reorganizada pelo app.
            if (keyChanged) { t.rescansLeft = 2; t.rescanAt = now + 150; }
            else if (delayed) { --t.rescansLeft; t.rescanAt = t.rescansLeft > 0 ? now + 450 : 0; }
            const int oldTop = t.relTop, oldBottom = t.relBottom;
            t.hasButtons = DetectButtons(t, frame);
            t.geoProvisional = false;
            if (t.relTop != oldTop || t.relBottom != oldBottom) t.capValid[mxNow] = false;
            SaveGeometry(t, mxNow);
            if (t.hasButtons) {
                // Posição dos botões para o programa. A altura da barra não vai junto:
                // ela pode ser provisória (janela recém-aberta) e só entra no cache do
                // programa pela leitura confirmada (RememberAppCaption).
                const std::wstring key = AppGeometryKey(h, t.dpi, t.maximized, style);
                if (!key.empty()) {
                    Geometry g = t.geo[mxNow];
                    if (auto ag = g_appGeometry.find(key); ag != g_appGeometry.end() && ag->second.capValid &&
                        ag->second.relTop == g.relTop && ag->second.relBottom == g.relBottom) {
                        g.capValid = true; g.capRel = ag->second.capRel; // mantém a confirmada
                    } else {
                        g.capValid = false;
                    }
                    g_appGeometry[key] = g;
                }
            }
            t.scanned = true;
            t.keyDpi = t.dpi; t.keyMax = t.maximized; t.keyStyle = style;
            // Nova tentativa para janelas sem botões detectados: o intervalo dobra a
            // cada tentativa sem sucesso (3 s, 6 s, 12 s ... até 60 s)
            if (keyChanged || t.hasButtons) t.retryDelay = 3000;
            else t.retryDelay = std::min<ULONGLONG>(t.retryDelay * 2, 60000);
            t.retryAt = GetTickCount64() + t.retryDelay;
            t.bgSampleAt = GetTickCount64() + 150;
        }
    }
    if (!t.hasButtons) { HideOverlay(t); return; }

    // Desliga as animações do Windows (maximizar, restaurar, minimizar, fechar)
    // nesta janela: elas mostram uma "foto" da janela com os botões originais,
    // enquanto o overlay já está na posição final. Religadas ao parar de cobri-la.
    if (kDisableWindowAnimations) DisableAnimations(h);

    const float s = t.dpi / 96.0f;
    const int mx = t.maximized ? 1 : 0;
    t.frame = frame;
    if (!t.capValid[mx] && !t.bgSampleAt) t.bgSampleAt = GetTickCount64() + 150;

    // Base real da barra de título (medida) ou, enquanto não medida, base dos botões.
    // Gerenciador de Tarefas: a barra de título dele é bem mais alta que a dos
    // outros apps. Em vez de centralizar, os ícones ficam na mesma altura em que
    // aparecem nos apps WinUI comuns (ex.: WhatsApp, barra de ~39 px -> 19,5 px).
    const bool useCaption = !t.taskManager;
    // O app hospedado pode aparecer depois da janela; depois de identificado, não muda.
    if (t.uwp && !t.uwpHosted) t.appKey = AppIdentity(h, false, &t.uwpHosted);
    int capRel = t.relBottom;
    if (t.capValid[mx]) capRel = t.capRel[mx];
    else {
        // Ainda não medida: altura conhecida do programa. Vale mesmo que a área dos
        // botões ainda seja a provisória do Windows (pode diferir da detectada depois).
        // A consulta é guardada na janela enquanto nada muda.
        if (!(t.fbValid && t.fbDpi == t.dpi && t.fbMax == t.maximized && t.fbStyle == t.keyStyle &&
              t.fbGen == g_appCaptionGen && (!t.uwp || t.uwpHosted))) {
            const std::wstring key = AppGeometryKey(h, t.dpi, t.maximized, t.keyStyle);
            auto ac = g_appCaption.find(key);
            t.fbCap = ac != g_appCaption.end() ? ac->second.capRel : (t.uwp && key.empty()) ? -2 : -1;
            t.fbValid = true; t.fbDpi = t.dpi; t.fbMax = t.maximized; t.fbStyle = t.keyStyle;
            t.fbGen = g_appCaptionGen;
        }
        if (t.fbCap >= 0)
            capRel = t.fbCap;
        else if (t.fbCap == -2) // UWP ainda sem app identificado: linha de título padrão
            capRel = std::max(capRel, (int)std::lround(kUwpCaption * s) + (t.maximized ? 0 : 1));
    }
    if (t.oneDriveHost) capRel = std::max(capRel, (int)std::lround(kOneDriveHostCaption * s));
    const int capBottom = frame.top + std::max(t.relBottom, useCaption ? capRel : t.relBottom);
    float centerY = (frame.top + capBottom) / 2.0f; // centro da barra (topo visível até a base)
    if (t.taskManager) centerY = frame.top + kTaskManagerIconCenter * s;
    const float half = kCircle * s / 2.0f + 1.0f * s;

    RECT rc{ frame.right + t.relLeft, frame.top + t.relTop, frame.right, capBottom };
    rc.top = std::min<LONG>(rc.top, (LONG)std::floor(centerY - half));
    rc.bottom = std::max<LONG>(rc.bottom, (LONG)std::ceil(centerY + half));
    // Cobre desde o topo da janela, sem espaço acima dos ícones: nos apps UWP a
    // área dos botões informada pelo Windows começa 5 px abaixo do topo (ali fica a
    // zona de redimensionar), e o mouse nessa faixa acendia os botões originais.
    // A borda de 1 px do Windows 11 (topo e direita) fica sob pixels quase
    // invisíveis do overlay (ver Render): o contorno não é alterado.
    rc.top = frame.top;
    rc.right = frame.right;
    if (rc.right - rc.left < (LONG)(16 * s) || rc.bottom - rc.top < (LONG)(10 * s)) { HideOverlay(t); return; }
    t.cy = centerY - rc.top;

    // Os ícones só aparecem depois que o alinhamento vertical está calculado, para
    // não se moverem depois de exibidos: área dos botões já medida (não a provisória
    // do DWM) e altura real da barra medida nesta janela ou já conhecida do programa
    // (o Gerenciador de Tarefas usa uma posição fixa). Até lá, o overlay mostra só o
    // fundo, cobrindo os botões originais. Uma vez exibidos num estado (normal ou
    // maximizado), continuam visíveis. Sem medição possível, aparecem após kAlignWaitMs.
    if (!t.iconsShown[mx]) {
        const bool capKnown = t.capValid[mx] || t.fbCap >= 0 || t.taskManager;
        const ULONGLONG nowA = GetTickCount64();
        if (!t.alignDeadline) t.alignDeadline = nowA + kAlignWaitMs;
        if ((!t.geoProvisional && capKnown) || nowA >= t.alignDeadline) {
            t.iconsShown[mx] = true;
            t.alignDeadline = 0;
        }
    } else {
        t.alignDeadline = 0;
    }

    // App Win32 clássico: a área cliente começa abaixo dos botões (a barra de
    // título é a do Windows). Apps modernos estendem o conteúdo sob o título.
    {
        POINT c0{ 0, 0 };
        ClientToScreen(h, &c0);
        t.classic = c0.y >= frame.top + t.relBottom - 1;
    }

    const bool active = TargetIsForeground(h);
    if (active != t.active) {
        // Início do fade: o horário do último evento de primeiro plano, se recente
        // (a entrega do evento e o processamento atrasam alguns ms em relação à barra).
        const ULONGLONG nowT = GetTickCount64();
        const ULONGLONG tick = (g_fgEventTick && nowT >= g_fgEventTick && nowT - g_fgEventTick < 150)
                               ? g_fgEventTick : nowT;
        // Com os efeitos de transparência ligados, o Windows esmaece a barra de
        // título entre as cores ativa e inativa (kMicaFadeDelayMs + kMicaFadeMs,
        // quase linear), tanto nos apps modernos quanto nos Win32 clássicos.
        // O overlay faz o mesmo fade, em sincronia. Sem transparência: troca imediata.
        const bool fade = g_transparency && t.rendered && t.visible;
        if (fade) {
            t.fromBg = t.rBg;
            t.fromDim = t.rDim;
            t.transStart = tick + kMicaFadeDelayMs;
            t.transMs = kMicaFadeMs;
            t.transLinear = true;
            t.liveValid = false;
            t.liveE = 0;
            t.fadeUntil = tick + kMicaFadeDelayMs + (ULONGLONG)kMicaFadeMs;
            SetTimer(g_main, kTimerAnim, 15, nullptr);
        } else if (kTransitionMs > 0 && t.rendered && t.visible) { // anima a partir do que está na tela
            t.fromBg = t.rBg;
            t.fromDim = t.rDim;
            t.transStart = tick;
            t.transMs = kTransitionMs;
            t.transLinear = false;
            SetTimer(g_main, kTimerAnim, 15, nullptr);
        }
        // Lê a cor da barra no novo estado: logo (60 ms) se ela ainda não é conhecida,
        // senão só confirma depois (300 ms). Com fade, só depois de ele terminar.
        const ULONGLONG wait = t.bgSlotValid[active ? 1 : 0] ? 300 : 60;
        t.bgSampleAt = std::max(tick + wait, t.fadeUntil + 50);
    }
    t.active = active;
    // Janela com cantos arredondados (no Windows 11, toda janela não maximizada):
    // o overlay é recortado pelo contorno se alcançar a região do canto.
    t.rounded = !t.maximized && rc.right > frame.right - (LONG)std::ceil(kCornerRadius * s) &&
                rc.top < frame.top + (LONG)std::ceil(kCornerRadius * s);
    t.rc = rc;

    EnsureOverlay(t);
    if (!t.wnd) return;

    // Durante o fade da barra a cor na tela é intermediária: adia a leitura.
    if (t.bgSampleAt && t.bgSampleAt < t.fadeUntil + 50) t.bgSampleAt = t.fadeUntil + 50;
    if (t.bgSampleAt && GetTickCount64() >= t.bgSampleAt) {
        t.bgSampleAt = 0;
        const bool hadCap = t.capValid[mx];
        const int oldCap = t.capRel[mx];
        // Janela recém-aberta: o app pode ainda não ter desenhado tudo, então a
        // altura medida vale para esta janela, mas só vai para o cache do programa
        // na última releitura (~850 ms após abrir).
        bool provisional = t.bgExtraSamples > 0;
        SampleTitleBar(t);
        if (t.bgExtraSamples > 0 && !t.bgSampleAt) { // janela recém-aberta: lê de novo
            --t.bgExtraSamples;
            t.bgSampleAt = GetTickCount64() + 350;
        }
        // Janela recém-aberta de um programa cuja altura de barra já é conhecida: o
        // app pode ainda estar carregando (ex.: WhatsApp, que por ~1 s não estende o
        // conteúdo sob o título) e a medição sair diferente. Mantém a altura
        // conhecida até o fim da abertura (kFollowSlowMs), quando a barra é medida de
        // novo; só então uma diferença é aceita (e gravada).
        if (t.capValid[mx] && t.followUntil && GetTickCount64() < t.followUntil) {
            if (const int known = KnownCaption(t); known > 0 && known != t.capRel[mx]) {
                t.capRel[mx] = known;
                provisional = true; // não grava nos caches do programa
            }
        }
        if (t.capValid[mx] && t.geo[mx].valid && t.geo[mx].relTop == t.relTop && t.geo[mx].relBottom == t.relBottom) {
            t.geo[mx].capValid = true;
            t.geo[mx].capRel = t.capRel[mx];
            const std::wstring key = provisional ? std::wstring() : AppGeometryKey(h, t.dpi, t.maximized, t.keyStyle);
            if (!key.empty()) { // guarda (ou corrige) a altura no cache do programa
                RememberAppCaption(key, t.relTop, t.relBottom, t.capRel[mx]);
                // App UWP: grava também pelo título. Uma janela nova do mesmo app é
                // identificada primeiro pelo título (o app hospedado só aparece
                // depois) e já precisa encontrar a altura certa.
                if (t.uwp) {
                    const std::wstring titleKey = AppGeometryKey(h, t.dpi, t.maximized, t.keyStyle, true);
                    if (!titleKey.empty() && titleKey != key)
                        RememberAppCaption(titleKey, t.relTop, t.relBottom, t.capRel[mx]);
                }
                auto ag = g_appGeometry.find(key);
                if (ag != g_appGeometry.end() && ag->second.relTop == t.relTop && ag->second.relBottom == t.relBottom) {
                    ag->second.capValid = true;
                    ag->second.capRel = t.capRel[mx];
                }
            }
        }
        if (t.capValid[mx] && (!hadCap || t.capRel[mx] != oldCap)) {
            UpdateTarget(t, allowScan); // altura nova: reposiciona os ícones
            return;
        }
    }
    Render(t);
    PlaceOverlay(t);
    t.visible = true;
}

static void DestroyTracked(HWND target) {
    auto it = g_tracked.find(target);
    if (it == g_tracked.end()) return;
    // Religa as animações do Windows que este programa desligou (janela ainda aberta)
    RestoreAnimations(target);
    if (it->second->wnd) DestroyWindow(it->second->wnd);
    delete it->second;
    g_tracked.erase(it);
}

static BOOL CALLBACK EnumProc(HWND h, LPARAM) {
    if (!IsCandidate(h)) return TRUE;
    Tracked*& t = g_tracked[h];
    if (!t) { t = new Tracked; t->target = h; }
    t->seen = true;
    UpdateTarget(*t, true, true); // IsCandidate acabou de ser verificado
    return TRUE;
}

// ---------------------------------------------------------------------------
// Timer de tarefas com hora marcada: em vez de verificar tudo várias vezes por
// segundo, arma um único timer para o próximo vencimento (remedição após
// maximizar/abrir, releitura da cor da barra, nova tentativa de detecção).
// ---------------------------------------------------------------------------
static ULONGLONG g_wakeAt = 0;

static ULONGLONG NextDeadline(const Tracked& t) {
    ULONGLONG d = ULLONG_MAX;
    if (t.rescanAt) d = std::min(d, t.rescanAt);
    if (t.bgSampleAt) d = std::min(d, t.bgSampleAt);
    if (t.scanned && !t.hasButtons && t.retryAt) d = std::min(d, t.retryAt);
    if (t.alignDeadline) d = std::min(d, t.alignDeadline); // ícones ainda à espera do alinhamento
    return d;
}

static void ArmWake() {
    ULONGLONG next = ULLONG_MAX;
    for (auto& [h, t] : g_tracked)
        if (t->visible || !t->hasButtons) next = std::min(next, NextDeadline(*t));
    if (next == ULLONG_MAX) { if (g_wakeAt) { KillTimer(g_main, kTimerWake); g_wakeAt = 0; } return; }
    if (g_wakeAt && g_wakeAt <= next) return; // já armado para antes
    const ULONGLONG now = GetTickCount64();
    const UINT delay = next > now ? (UINT)std::min<ULONGLONG>(next - now, 60000) : 1;
    g_wakeAt = next;
    SetTimer(g_main, kTimerWake, std::max<UINT>(delay, 10), nullptr);
}

static void Reconcile() {
    ++g_stat.reconcile;
    g_reconcilePending = false;
    for (auto& [h, t] : g_tracked) t->seen = false;
    if (!g_paused) EnumWindows(EnumProc, 0);
    std::vector<HWND> gone;
    for (auto& [h, t] : g_tracked) if (!t->seen) gone.push_back(h);
    for (HWND h : gone) {
        if (IsWindow(h) && !g_paused) { HideOverlay(*g_tracked[h]); continue; } // minimizada etc.
        DestroyTracked(h);
    }
    ArmWake();
}

static void ScheduleReconcile() {
    if (!g_reconcilePending) {
        g_reconcilePending = true;
        PostMessageW(g_main, WM_RECONCILE, 0, 0);
    }
}

// ---------------------------------------------------------------------------
// Contorno de um defeito do Bloco de Notas do Windows 11: às vezes, ao voltar da
// minimização, a barra de menu fica encolhida ("Arquivo Editar Exibir ...") e
// os ícones da direita somem. Isso ocorre mesmo sem este programa, e qualquer
// mudança de tamanho faz o Bloco de Notas refazer o layout. Por isso, logo
// após restaurar, a largura é alterada em +1 px e volta, de forma assíncrona
// (nunca bloqueia este programa).
// ---------------------------------------------------------------------------
static std::vector<std::pair<HWND, ULONGLONG>> g_nudges;

static void ScheduleRelayoutNudge(HWND h) {
    wchar_t cls[32]{};
    GetClassNameW(h, cls, 32);
    if (wcscmp(cls, L"Notepad") != 0) return;
    g_nudges.push_back({ h, GetTickCount64() + kNudgeDelayMs });
    SetTimer(g_main, kTimerNudge, (UINT)kNudgeDelayMs, nullptr);
}

static void RunRelayoutNudges() {
    const ULONGLONG now = GetTickCount64();
    std::vector<std::pair<HWND, ULONGLONG>> pending;
    for (auto& [h, at] : g_nudges) {
        if (now < at) { pending.push_back({ h, at }); continue; }
        if (!IsWindow(h) || IsIconic(h) || IsZoomed(h)) continue;
        RECT r{};
        if (!GetWindowRect(h, &r)) continue;
        const int w = r.right - r.left, hh = r.bottom - r.top;
        const UINT f = SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_ASYNCWINDOWPOS;
        SetWindowPos(h, nullptr, 0, 0, w + 1, hh, f);
        SetWindowPos(h, nullptr, 0, 0, w, hh, f);
    }
    g_nudges.swap(pending);
    if (g_nudges.empty()) KillTimer(g_main, kTimerNudge);
}

// ---------------------------------------------------------------------------
// Eventos do sistema (SetWinEventHook fora de contexto: sem injeção de DLL)
// ---------------------------------------------------------------------------
static void CALLBACK WinEventProc(HWINEVENTHOOK, DWORD ev, HWND h, LONG idObj, LONG idChild, DWORD, DWORD evTime) {
    if (ev == EVENT_SYSTEM_FOREGROUND) { // horário real do evento (base do fade ativo/inativo)
        const DWORD age = GetTickCount() - evTime;
        const ULONGLONG now = GetTickCount64();
        g_fgEventTick = age < 1000 ? now - age : now;
    }
    ++g_stat.events; if (ev == EVENT_OBJECT_LOCATIONCHANGE) ++g_stat.locEvents;
    if (idObj != OBJID_WINDOW || idChild != CHILDID_SELF || !h) return;
    struct WakeGuard { ~WakeGuard() { ArmWake(); } } armWakeOnExit; // agenda tarefas pendentes
    if (ev == EVENT_OBJECT_CREATE) {
        // Janela nova, ainda invisível: desliga a animação de abertura antes de
        // ela aparecer (senão a janela "cresce" com os botões originais enquanto
        // os botões GNOME já estão na posição final).
        if (kDisableWindowAnimations && !g_paused && LooksLikeAppWindow(h)) DisableAnimations(h);
        return;
    }
    if (ev == EVENT_OBJECT_SHOW) {
        // Janela acabou de aparecer: cobre-a imediatamente, sem esperar a fila.
        if (!g_paused && IsCandidate(h)) {
            Tracked*& t = g_tracked[h];
            if (!t) { t = new Tracked; t->target = h; }
            UpdateTarget(*t, true);
            // App Win32 clássico abrindo: logo depois de aparecer, a janela é ativada
            // e sobe na ordem Z, passando por cima do overlay até o evento de
            // primeiro plano chegar (por um quadro, os botões originais apareciam).
            // O overlay fica "sempre no topo" por alguns instantes e depois volta à
            // posição normal, logo acima da janela.
            if (t->classic && t->wnd && t->visible && !HasTopmost(h)) {
                SetWindowPos(t->wnd, HWND_TOPMOST, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
                t->promotedUntil = GetTickCount64() + kShowPromoteMs;
                SetTimer(g_main, kTimerUnpromote, (UINT)kShowPromoteMs + 20, nullptr);
            }
        }
        ScheduleReconcile();
        return;
    }
    if (ev == EVENT_OBJECT_DESTROY) {
        g_animDisabled.erase(h);
        // Não destrói o overlay dentro do callback (ele roda no meio do GetMessage):
        // só esconde e deixa a remoção para a próxima reconciliação.
        if (auto d = g_tracked.find(h); d != g_tracked.end()) {
            HideOverlay(*d->second);
            ScheduleReconcile();
        }
        return;
    }
    auto it = g_tracked.find(h);
    if (ev == EVENT_OBJECT_LOCATIONCHANGE) {
        if (it != g_tracked.end()) UpdateTarget(*it->second, false);
        else ScheduleReconcile();
        return;
    }
    if (ev == EVENT_SYSTEM_MOVESIZEEND && it != g_tracked.end()) it->second->bgSampleAt = GetTickCount64() + 100;
    if (ev == EVENT_SYSTEM_MINIMIZEEND) ScheduleRelayoutNudge(h);
    if (ev == EVENT_SYSTEM_FOREGROUND) {
        // A janela ativa sobe na ordem Z: reposiciona o overlay dela já e atualiza
        // imediatamente o estado ativo/inativo de todas as outras.
        if (it != g_tracked.end()) UpdateTarget(*it->second, true);
        Reconcile();
        return;
    }
    ScheduleReconcile();
}

// ---------------------------------------------------------------------------
// Hook de mouse de baixo nível (roda neste processo, sem injeção). É chamado
// ANTES de o clique chegar à janela: se o clique vai ativar uma janela alvo,
// o overlay dela é colocado acima de tudo antes que a janela suba na ordem Z.
// Assim os botões originais nunca ficam visíveis durante a ativação.
// ---------------------------------------------------------------------------
static HHOOK g_mouseHook;

static Tracked* FindTrackedForClick(POINT pt) {
    HWND w = WindowFromPoint(pt);
    if (!w) return nullptr;
    HWND root = GetAncestor(w, GA_ROOT);
    wchar_t cls[64]{};
    GetClassNameW(root, cls, 64);
    if (!wcscmp(cls, kOverlayClass)) return (Tracked*)GetWindowLongPtrW(root, GWLP_USERDATA);
    // A própria janela ou uma janela possuída por ela (diálogo): o dono sobe junto.
    for (HWND o = root; o; o = GetWindow(o, GW_OWNER)) {
        auto it = g_tracked.find(o);
        if (it != g_tracked.end()) return it->second;
    }
    return nullptr;
}

// Botão pressionado (thread principal, a pedido da thread do hook).
static void OnMouseDown(POINT pt) {
    if (g_paused) return;
    // Qualquer clique na janela (inclusive na barra de título de uma janela
    // já ativa) pode trazê-la para o topo da ordem Z: o overlay sobe antes.
    Tracked* t = FindTrackedForClick(pt);
    if (t && t->wnd && t->visible && !HasTopmost(t->target)) {
        if (!HasTopmost(t->wnd))
            SetWindowPos(t->wnd, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        t->promoteHold = true;
        t->promotedUntil = GetTickCount64() + 15000; // segurança
    }
}

// Botão solto (thread principal).
static void OnMouseUp() {
    bool any = false;
    for (auto& [h, t] : g_tracked) {
        if (!t->promoteHold) continue;
        t->promoteHold = false;
        t->promotedUntil = GetTickCount64() + kPromoteTailMs;
        any = true;
    }
    if (any) SetTimer(g_main, kTimerUnpromote, (UINT)kPromoteTailMs + 20, nullptr);
}

// O hook roda numa thread própria, que só repassa os cliques: o Windows espera a
// resposta do hook a cada evento do mouse, inclusive os movimentos. Na thread
// principal, qualquer trabalho demorado (ex.: a varredura de todas as janelas ao
// iniciar, com WM_NCHITTEST que pode levar até 40 ms por chamada) travava o cursor.
// Movimentos passam direto. Um clique espera a thread principal elevar o overlay
// (imediato quando ela está livre), por no máximo kHookClickWaitMs; as estruturas
// de dados continuam sendo acessadas só pela thread principal.
constexpr UINT kHookClickWaitMs = 30;

static LRESULT CALLBACK LowLevelMouseProc(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION) {
        if (wp == WM_LBUTTONDOWN || wp == WM_RBUTTONDOWN || wp == WM_MBUTTONDOWN || wp == WM_XBUTTONDOWN) {
            const MSLLHOOKSTRUCT* m = (const MSLLHOOKSTRUCT*)lp;
            DWORD_PTR r = 0;
            SendMessageTimeoutW(g_main, WM_HOOK_DOWN, 0, MAKELPARAM((short)m->pt.x, (short)m->pt.y),
                                SMTO_ABORTIFHUNG, kHookClickWaitMs, &r);
        } else if (wp == WM_LBUTTONUP || wp == WM_RBUTTONUP || wp == WM_MBUTTONUP || wp == WM_XBUTTONUP) {
            PostMessageW(g_main, WM_HOOK_UP, 0, 0);
        }
    }
    return CallNextHookEx(g_mouseHook, code, wp, lp);
}

static DWORD WINAPI MouseHookThread(LPVOID) {
    g_mouseHook = SetWindowsHookExW(WH_MOUSE_LL, LowLevelMouseProc, g_inst, 0);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) DispatchMessageW(&msg);
    if (g_mouseHook) UnhookWindowsHookEx(g_mouseHook);
    g_mouseHook = nullptr;
    return 0;
}

// ---------------------------------------------------------------------------
// Ações dos botões
// ---------------------------------------------------------------------------
// Ao fechar, o Windows anima uma "foto" da janela (que contém os botões
// originais) encolhendo e sumindo. Para que eles não apareçam, a animação dessa
// janela é desligada antes do comando de fechar. Se a janela não fechar (ex.:
// o usuário cancela "Deseja salvar?"), a animação é religada assim que a janela
// volta a aceitar entrada.
// (Com kDisableWindowAnimations ligado, as animações já ficam desligadas o tempo
// todo nas janelas cobertas, e esta rotina não as religa.)
static std::vector<std::pair<HWND, ULONGLONG>> g_noAnim;

static void CheckNoAnimWindows() {
    const ULONGLONG now = GetTickCount64();
    std::vector<std::pair<HWND, ULONGLONG>> keep;
    for (auto& [h, since] : g_noAnim) {
        if (!IsWindow(h)) continue;                                // fechou
        if (now - since < 1500 || !IsWindowEnabled(h)) {           // ainda fechando / diálogo aberto
            keep.push_back({ h, since });
            continue;
        }
        auto tr = g_tracked.find(h);
        if (!g_animDisabled.count(h))
            SetTransitionsDisabled(h, FALSE);                      // não fechou: religa
    }
    g_noAnim.swap(keep);
    if (g_noAnim.empty()) KillTimer(g_main, kTimerNoAnim);
}

// Apps UWP (Configurações, Microsoft Store...): a animação de fechar é feita pelo
// processo hospedeiro, não pelo DWM, e DWMWA_TRANSITIONS_FORCEDISABLED não a
// desliga; ela mostrava uma "foto" da janela com os botões originais. Ao fechar
// pelo botão GNOME, a janela recebe uma região vazia (SetWindowRgn) e some na hora,
// junto com o overlay. A região normal volta assim que a janela fecha ou é escondida
// (os apps UWP reaproveitam a janela) ou, se ela continuar visível (fechamento
// cancelado), depois de kRgnRestoreMs.
constexpr UINT_PTR  kTimerRgn     = 9;
constexpr ULONGLONG kRgnRestoreMs = 400;

static void CheckRgnHidden() {
    const ULONGLONG now = GetTickCount64();
    std::vector<HWND> done;
    for (auto& [h, since] : g_rgnHidden) {
        if (!IsWindow(h)) { done.push_back(h); continue; }
        const bool gone = !IsWindowVisible(h) || IsCloaked(h);
        if (gone || now - since >= kRgnRestoreMs) {
            SetWindowRgn(h, nullptr, TRUE);
            done.push_back(h);
            if (!gone) ScheduleReconcile(); // não fechou: o overlay volta
        }
    }
    for (HWND h : done) g_rgnHidden.erase(h);
    if (g_rgnHidden.empty()) KillTimer(g_main, kTimerRgn);
}

static void RestoreAllRgn() {
    for (auto& [h, since] : g_rgnHidden)
        if (IsWindow(h)) SetWindowRgn(h, nullptr, TRUE);
    g_rgnHidden.clear();
}

static void DoAction(Tracked& t, Kind k) {
    HWND h = t.target;
    switch (k) {
    case Kind::Min:   PostMessageW(h, WM_SYSCOMMAND, SC_MINIMIZE, 0); break;
    case Kind::Max:   PostMessageW(h, WM_SYSCOMMAND, IsZoomed(h) ? SC_RESTORE : SC_MAXIMIZE, 0); break;
    case Kind::Close:
        if (t.uwp && !g_rgnHidden.count(h)) {
            if (HRGN empty = CreateRectRgn(0, 0, 0, 0)) {
                if (SetWindowRgn(h, empty, TRUE)) { // a região passa a ser do sistema
                    g_rgnHidden[h] = GetTickCount64();
                    SetTimer(g_main, kTimerRgn, 50, nullptr);
                    HideOverlay(t);
                } else {
                    DeleteObject(empty);
                }
            }
        }
        SetTransitionsDisabled(h, TRUE);
        g_noAnim.push_back({ h, GetTickCount64() });
        SetTimer(g_main, kTimerNoAnim, 500, nullptr);
        PostMessageW(h, WM_SYSCOMMAND, SC_CLOSE, 0);
        break;
    }
}

// O overlay cobre o topo e a borda direita da janela, onde ficam as zonas de
// redimensionar. Num ponto perto dessas bordas, pergunta à própria janela o que
// há ali (WM_NCHITTEST) e, se for uma zona de redimensionar, o overlay mostra o
// cursor certo e repassa o arraste para a janela. Retorna o código HT ou 0.
static int EdgeHit(const Tracked& t, POINT screen) {
    if (t.maximized || !(GetWindowLongW(t.target, GWL_STYLE) & WS_THICKFRAME)) return 0;
    const int zone = (int)std::lround(8 * t.dpi / 96.0f);
    if (screen.y >= t.frame.top + zone && screen.x < t.frame.right - zone) return 0;
    DWORD_PTR r = 0;
    if (!SendMessageTimeoutW(t.target, WM_NCHITTEST, 0, MAKELPARAM((short)screen.x, (short)screen.y),
                             SMTO_ABORTIFHUNG, 50, &r))
        return 0;
    return (r == HTTOP || r == HTTOPRIGHT || r == HTRIGHT || r == HTTOPLEFT) ? (int)r : 0;
}

static POINT ClientToScreenPt(HWND w, LPARAM lp) {
    POINT p{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
    ClientToScreen(w, &p);
    return p;
}

static LRESULT CALLBACK OverlayProc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    Tracked* t = (Tracked*)GetWindowLongPtrW(w, GWLP_USERDATA);
    switch (m) {
    case WM_NCCREATE:
        SetWindowLongPtrW(w, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)lp)->lpCreateParams);
        break;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_SETCURSOR: {
        LPCWSTR cur = IDC_ARROW;
        if (t) {
            POINT p; GetCursorPos(&p);
            switch (EdgeHit(*t, p)) {
            case HTTOP:      cur = IDC_SIZENS; break;
            case HTRIGHT:    cur = IDC_SIZEWE; break;
            case HTTOPRIGHT: cur = IDC_SIZENESW; break;
            case HTTOPLEFT:  cur = IDC_SIZENWSE; break;
            }
        }
        SetCursor(LoadCursorW(nullptr, cur));
        return TRUE;
    }
    case WM_MOUSEMOVE: {
        if (!t) break;
        if (!t->tracking) {
            TRACKMOUSEEVENT tme{ sizeof tme, TME_LEAVE, w, 0 };
            TrackMouseEvent(&tme);
            t->tracking = true;
        }
        int hv = EdgeHit(*t, ClientToScreenPt(w, lp)) ? -1 : HitButton(*t, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        if (hv != t->hover) { t->hover = hv; Render(*t); }
        return 0;
    }
    case WM_MOUSELEAVE:
        if (t) { t->tracking = false; t->hover = -1; Render(*t); }
        return 0;
    case WM_LBUTTONDOWN: {
        if (!t) break;
        // Zona de redimensionar da janela: repassa o arraste (SC_SIZE + lado).
        if (int ht = EdgeHit(*t, ClientToScreenPt(w, lp))) {
            const WPARAM side = ht == HTTOP ? WMSZ_TOP : ht == HTRIGHT ? WMSZ_RIGHT :
                                ht == HTTOPRIGHT ? WMSZ_TOPRIGHT : WMSZ_TOPLEFT;
            ReleaseCapture();
            SetForegroundWindow(t->target);
            PostMessageW(t->target, WM_SYSCOMMAND, SC_SIZE | side, 0);
            return 0;
        }
        int b = HitButton(*t, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        if (b >= 0) {
            t->pressed = b; SetCapture(w); Render(*t);
        } else {
            // Área vazia do overlay: comporta-se como barra de título (arrastar).
            ReleaseCapture();
            SetForegroundWindow(t->target);
            PostMessageW(t->target, WM_SYSCOMMAND, SC_MOVE | HTCAPTION, 0);
        }
        return 0;
    }
    case WM_LBUTTONDBLCLK: {
        if (!t) break;
        if (!EdgeHit(*t, ClientToScreenPt(w, lp)) && HitButton(*t, GET_X_LPARAM(lp), GET_Y_LPARAM(lp)) < 0 &&
            (GetWindowLongW(t->target, GWL_STYLE) & WS_MAXIMIZEBOX))
            DoAction(*t, Kind::Max);
        return 0;
    }
    case WM_LBUTTONUP: {
        if (!t) break;
        int pressed = t->pressed;
        t->pressed = -1;
        ReleaseCapture();
        int b = HitButton(*t, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        Render(*t);
        if (pressed >= 0 && b == pressed && pressed < (int)t->kinds.size())
            DoAction(*t, t->kinds[pressed]);
        return 0;
    }
    case WM_CAPTURECHANGED:
        if (t && t->pressed >= 0) { t->pressed = -1; Render(*t); }
        return 0;
    case WM_RBUTTONUP: {
        if (!t) break;
        // Abre o menu de sistema da janela alvo (mensagem 0x313 usada pela barra de tarefas).
        POINT p{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        ClientToScreen(w, &p);
        SetForegroundWindow(t->target);
        PostMessageW(t->target, 0x0313, 0, MAKELPARAM(p.x, p.y));
        return 0;
    }
    }
    return DefWindowProcW(w, m, wp, lp);
}

// ---------------------------------------------------------------------------
// Janela principal oculta + ícone na bandeja
// ---------------------------------------------------------------------------
static void AddTrayIcon() {
    NOTIFYICONDATAW nid{ sizeof nid };
    nid.hWnd = g_main;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_TRAY;
    // Ícone próprio (res\app.ico) no tamanho exato da bandeja para a escala atual
    static HICON trayIcon = nullptr;
    static int trayIconSize = 0;
    const int size = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForSystem());
    if (!trayIcon || trayIconSize != size) {
        if (trayIcon) DestroyIcon(trayIcon);
        trayIcon = (HICON)LoadImageW(g_inst, MAKEINTRESOURCEW(1), IMAGE_ICON, size, size, LR_DEFAULTCOLOR);
        trayIconSize = size;
    }
    nid.hIcon = trayIcon ? trayIcon : LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy_s(nid.szTip, L"FixCaptions");
    Shell_NotifyIconW(NIM_ADD, &nid);
}

static void RemoveTrayIcon() {
    NOTIFYICONDATAW nid{ sizeof nid };
    nid.hWnd = g_main; nid.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nid);
}

// Reinicia o programa como administrador (confirmação do UAC). Sem isso o
// Windows (UIPI) bloqueia as mensagens para janelas elevadas, como a do
// Gerenciador de Tarefas, e elas ficam com os botões originais.
static void RelaunchElevated(HWND w) {
    wchar_t path[MAX_PATH];
    if (!GetModuleFileNameW(nullptr, path, MAX_PATH)) return;
    SHELLEXECUTEINFOW sei{ sizeof sei };
    sei.lpVerb = L"runas";
    sei.lpFile = path;
    sei.lpParameters = L"--relaunch";
    sei.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&sei)) return; // UAC recusado: continua como está
    // Libera a instância única para a nova cópia e encerra esta.
    if (g_mutex) { ReleaseMutex(g_mutex); CloseHandle(g_mutex); g_mutex = nullptr; }
    DestroyWindow(w);
}

static void InvalidateAll() {
    for (auto& [h, t] : g_tracked) {
        t->rendered = false;
        t->bgSlotValid[0] = t->bgSlotValid[1] = false;
        t->capValid[0] = t->capValid[1] = false;
        t->bgSampleAt = GetTickCount64() + 300;
    }
    ScheduleReconcile();
}

static LRESULT CALLBACK MainProc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (m == g_msgTaskbarCreated && m != 0) { AddTrayIcon(); return 0; }
    switch (m) {
    case WM_TIMER:
        if (wp == kTimerFollow) {
            FollowBars();
            return 0;
        }
        if (wp == kTimerRgn) {
            CheckRgnHidden();
            return 0;
        }
        if (wp == kTimerNoAnim) {
            CheckNoAnimWindows();
            return 0;
        }
        if (wp == kTimerNudge) {
            RunRelayoutNudges();
            return 0;
        }
        if (wp == kTimerUnpromote) { // devolve os overlays à posição normal na ordem Z
            KillTimer(w, kTimerUnpromote);
            Reconcile();
            // Algum ainda elevado (o timer pode disparar um pouco antes): tenta de novo.
            const ULONGLONG now = GetTickCount64();
            for (auto& [hh, tt] : g_tracked)
                if (tt->promotedUntil && !tt->promoteHold && now < tt->promotedUntil) {
                    SetTimer(w, kTimerUnpromote, (UINT)(tt->promotedUntil - now) + 20, nullptr);
                    break;
                }
            return 0;
        }
        if (wp == kTimerAnim) {
            bool running = false;
            for (auto& [h, t] : g_tracked) {
                if (!t->transStart || !t->wnd || !t->visible) { t->transStart = 0; t->liveValid = false; continue; }
                FadeLiveSample(*t);
                Render(*t);
                running |= t->transStart != 0;
            }
            if (!running) KillTimer(w, kTimerAnim);
            return 0;
        }
        if (wp == kTimerTrim) {
            // Devolve ao Windows as páginas de memória que não estão em uso (elas
            // voltam sob demanda). Depois da 1ª vez, repete a cada 5 minutos.
            SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
            SetTimer(w, kTimerTrim, 5 * 60 * 1000, nullptr);
            return 0;
        }
        if (wp == kTimerWake) { // tarefas com hora marcada vencidas
            KillTimer(w, kTimerWake);
            g_wakeAt = 0;
            const ULONGLONG now = GetTickCount64() + 5;
            for (auto& [h, t] : g_tracked)
                if (NextDeadline(*t) <= now) UpdateTarget(*t, true);
            ArmWake();
            return 0;
        }
        if (wp == kTimerReconcile) { // verificação de segurança (os eventos fazem o resto)
            DumpStats();
            Reconcile();
        }
        return 0;
    case WM_RECONCILE:
        Reconcile();
        return 0;
    case WM_HOOK_DOWN:
        OnMouseDown({ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) });
        return 0;
    case WM_HOOK_UP:
        OnMouseUp();
        return 0;
    case WM_SETTINGCHANGE:
    case WM_DWMCOLORIZATIONCOLORCHANGED:
    case WM_THEMECHANGED:
        ReadTransparency();
        InvalidateAll();
        return 0;
    case WM_TRAY:
        if (LOWORD(lp) == WM_RBUTTONUP || LOWORD(lp) == WM_LBUTTONUP) {
            POINT p; GetCursorPos(&p);
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING | (g_paused ? MF_CHECKED : 0), kTrayPause, L"Pausar");
            if (!g_selfElevated)
                AppendMenuW(menu, MF_STRING, kTrayElevate,
                            L"Executar como administrador (inclui Gerenciador de Tarefas e outras janelas elevadas)");
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, kTrayExit, L"Sair");
            SetForegroundWindow(w);
            UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, w, nullptr);
            DestroyMenu(menu);
            if (cmd == kTrayExit) DestroyWindow(w);
            else if (cmd == kTrayPause) {
                g_paused = !g_paused;
                Reconcile();
                if (g_paused) { RestoreAllAnimations(); RestoreAllRgn(); } // pausado: tudo volta ao normal
            }
            else if (cmd == kTrayElevate) RelaunchElevated(w);
        }
        return 0;
    case WM_CLOSE:
        DbgLog(L"WM_CLOSE recebido pela janela principal");
        break;
    case WM_DESTROY:
        DbgLog(L"WM_DESTROY da janela principal");
        RemoveTrayIcon();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdLine, int) {
    // Instância única. Ao reiniciar como administrador ("--relaunch"), a nova
    // instância espera a anterior terminar. Se uma instância elevada já estiver
    // rodando, uma comum recebe "acesso negado" ao abrir o mutex: também sai.
    const bool relaunch = cmdLine && wcsstr(cmdLine, L"--relaunch");
    // Reforço: a janela principal de uma instância em execução (de qualquer pasta,
    // comum ou elevada) também impede uma nova execução, que sai sem fazer nada.
    if (!relaunch && FindWindowW(kMainClass, nullptr)) return 0;
    for (int attempt = 0;; ++attempt) {
        g_mutex = CreateMutexW(nullptr, TRUE, kMutexName);
        DWORD err = GetLastError();
        if (g_mutex && err != ERROR_ALREADY_EXISTS) break;
        if (g_mutex) { CloseHandle(g_mutex); g_mutex = nullptr; }
        if (!relaunch || attempt >= 50) return 0;
        Sleep(100);
    }

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    g_inst = inst;
    g_pid = GetCurrentProcessId();
    g_selfElevated = IsProcessElevated(GetCurrentProcess());
    g_msgTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    ReadTransparency();

    // Desliga "Animar janelas ao minimizar e maximizar" (Opções de desempenho ›
    // Efeitos visuais). A configuração é gravada no perfil do usuário e não é
    // religada ao sair.
    ANIMATIONINFO anim{ sizeof anim };
    if (SystemParametersInfoW(SPI_GETANIMATION, sizeof anim, &anim, 0) && anim.iMinAnimate) {
        anim.iMinAnimate = 0;
        SystemParametersInfoW(SPI_SETANIMATION, sizeof anim, &anim, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
    }

    // GDI+ sem a thread de fundo (usada só para decodificar imagens, que este
    // programa não faz): o gancho de notificação é chamado nesta thread.
    gp::GdiplusStartupInput gsi;
    gsi.SuppressBackgroundThread = TRUE;
    gp::GdiplusStartupOutput gso{};
    ULONG_PTR gpToken = 0, gpHookToken = 0;
    gp::GdiplusStartup(&gpToken, &gsi, &gso);
    if (gso.NotificationHook) gso.NotificationHook(&gpHookToken);

    WNDCLASSEXW wc{ sizeof wc };
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = OverlayProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    // Ícone do app nas classes de janela: o Gerenciador de Tarefas e outras
    // ferramentas usam o ícone das janelas do processo.
    HICON iconBig = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                      GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR);
    HICON iconSmall = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    wc.hIcon = iconBig;
    wc.hIconSm = iconSmall;

    wc.lpszClassName = kOverlayClass;
    RegisterClassExW(&wc);

    WNDCLASSEXW mc{ sizeof mc };
    mc.hIcon = iconBig;
    mc.hIconSm = iconSmall;
    mc.lpfnWndProc = MainProc;
    mc.hInstance = inst;
    mc.lpszClassName = kMainClass;
    RegisterClassExW(&mc);

    // Janela de nível superior oculta (não message-only) para receber WM_SETTINGCHANGE.
    g_main = CreateWindowExW(WS_EX_TOOLWINDOW, kMainClass, L"FixCaptions", WS_POPUP,
                             0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
    SendMessageW(g_main, WM_SETICON, ICON_BIG, (LPARAM)iconBig);
    SendMessageW(g_main, WM_SETICON, ICON_SMALL, (LPARAM)iconSmall);
    AddTrayIcon();

    const DWORD flags = WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS;
    HWINEVENTHOOK hooks[] = {
        SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, WinEventProc, 0, 0, flags),
        SetWinEventHook(EVENT_SYSTEM_MOVESIZEEND, EVENT_SYSTEM_MOVESIZEEND, nullptr, WinEventProc, 0, 0, flags),
        SetWinEventHook(EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND, nullptr, WinEventProc, 0, 0, flags),
        SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_HIDE, nullptr, WinEventProc, 0, 0, flags),
        SetWinEventHook(EVENT_OBJECT_REORDER, EVENT_OBJECT_REORDER, nullptr, WinEventProc, 0, 0, flags),
        SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, WinEventProc, 0, 0, flags),
        SetWinEventHook(EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED, nullptr, WinEventProc, 0, 0, flags),
    };

    DWORD hookTid = 0;
    HANDLE hookThread = CreateThread(nullptr, 0, MouseHookThread, nullptr, 0, &hookTid);

    SetTimer(g_main, kTimerReconcile, kReconcileMs, nullptr);
    SetTimer(g_main, kTimerTrim, 10000, nullptr); // 1ª liberação de memória 10 s após iniciar
    Reconcile();

    MSG msg;
    // GetMessage pode devolver -1 de forma transitória (ex.: uma janela destruída
    // durante um callback de evento). Isso não deve encerrar o programa; só uma
    // sequência longa de falhas seguidas indica um erro real.
    BOOL gm;
    int failures = 0;
    while ((gm = GetMessageW(&msg, nullptr, 0, 0)) != 0) {
        if (gm == -1) {
            wchar_t b[96];
            swprintf_s(b, L"GetMessage=-1 erro=%lu (ignorado)", GetLastError());
            DbgLog(b);
            if (++failures > 1000) break;
            Sleep(1);
            continue;
        }
        failures = 0;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    {
        wchar_t b[128];
        swprintf_s(b, L"fim do laço: GetMessage=%d erro=%lu", gm, GetLastError());
        DbgLog(b);
    }

    if (hookThread) {
        // A thread do hook pode estar esperando a principal (SendMessageTimeout):
        // a espera tem limite, e o WM_QUIT é atendido logo depois.
        PostThreadMessageW(hookTid, WM_QUIT, 0, 0);
        WaitForSingleObject(hookThread, 2000);
        CloseHandle(hookThread);
    }
    for (HWINEVENTHOOK hk : hooks) if (hk) UnhookWinEvent(hk);
    std::vector<HWND> all;
    for (auto& [h, t] : g_tracked) all.push_back(h);
    for (HWND h : all) DestroyTracked(h);
    RestoreAllAnimations(); // inclui janelas que nunca chegaram a ser cobertas
    RestoreAllRgn();
    if (gso.NotificationUnhook && gpHookToken) gso.NotificationUnhook(gpHookToken);
    gp::GdiplusShutdown(gpToken);
    if (g_mutex) CloseHandle(g_mutex);
    return 0;
}
