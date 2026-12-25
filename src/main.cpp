// ============================================================================
//  Better-IN-Q —— MHW:IB 的快速重开任务，做成游戏插件（Stracker's Loader 加载）
//
//  核心逻辑移植自 INQ.CT：原作者 年糕狗三世（B 站 BV1yz2PBNEWn），作者允许
//  修 bug / 加功能后重新分发；CT 的中文化与修改由 QCanon 完成。
// ============================================================================
#include <windows.h>
#include <memory>
#include <mutex>

#include "audiodiag.h"
#include "config.h"
#include "cursorfilter.h"
#include "filelog.h"
#include "hook.h"
#include "inq.h"
#include "kbmfilter.h"
#include "input.h"
#include "log.h"
#include "overlay.h"
#include "padfilter.h"
#include "ui.h"
#include "updater.h"

namespace {

HMODULE g_module = nullptr;
volatile LONG g_stop = 0;
// 测试版（sh build.sh testdll，-DBINQ_TEST）：版本号带「测试版」，开局在聊天框说一声，日志里一眼认得出。
// 功能和正式版一样；查问题要的开关（记音效文件、衣装修复）都在配置里
#if defined(BINQ_TEST)
#define BINQ_ANY_TEST 1
#if defined(BINQ_AUDIOTEST)   // sh build.sh audiotest：发给能复现音效丢失的人用，音效诊断一直开着，不用改配置
const char* const kVersion = "1.2.0 音效诊断测试版";
#else
const char* const kVersion = "1.2.0 测试版";
#endif
const char* const kTestNote = "Better-IN-Q：这是测试版，测完请装回正式版";
#else
const char* const kVersion = "1.2.0";
#endif

#if defined(BINQ_AUDIOTEST)
constexpr bool kAudioTest = true;
#else
constexpr bool kAudioTest = false;
#endif

// 主循环线程和游戏渲染线程（画面板）共用，都要先拿这把锁
std::mutex g_mx;
Config g_cfg;
ui::Model g_model;
bool g_refreshNames = false;

std::wstring ModulePath()
{
    wchar_t buf[MAX_PATH] = {};
    ::GetModuleFileNameW(g_module, buf, MAX_PATH);
    return buf;
}

std::wstring ModuleDir()
{
    const std::wstring s = ModulePath();
    const std::size_t p = s.find_last_of(L"\\/");
    return p == std::wstring::npos ? std::wstring() : s.substr(0, p + 1);
}

void LogHotkey(const char* what, const std::string& spec, const Hotkey& hk)
{
    Log("快捷键 %s：%s（%zu 组）%s%s", what, spec.empty() ? Tr("未设置") : spec.c_str(), hk.alts.size(),
        hk.bad.empty() ? "" : Tr("，无法识别："), hk.bad.c_str());
}

// 组合键都按着、但多按了 Ctrl / Shift / Alt 没触发：记一行，玩家说「按了没反应」时好查
void LogBlocked(const char* what, Hotkey& hk)
{
    if (!hk.blockedBy) return;
    Log("快捷键 %s：组合键已按下，但同时按着 %s，未触发", what, KeyName(hk.blockedBy).c_str());
    hk.blockedBy = 0;
}

// 面板组合键里的手柄按钮（给 padfilter 扣住用）
unsigned short PadButtons(const Hotkey& hk)
{
    for (const Combo& c : hk.alts)
        if (c.IsPad() && c.keys.empty()) return c.pad;
    return 0;
}

// ---- 渲染线程里的回调 ----
void OnOverlayInit(float scale)
{
    std::lock_guard<std::mutex> lk(g_mx);
    ui::Init(scale);
}
void OnOverlayOpened()
{
    std::lock_guard<std::mutex> lk(g_mx);
    ui::OnOpen(g_model);
    g_refreshNames = true;
}
void OnOverlayDraw(float w, float h)
{
    std::lock_guard<std::mutex> lk(g_mx);
    if (g_model.wantIme) {   // 在打名字：输入法的拼音和候选词拿来给面板画
        overlay::ImeText t = overlay::GetImeText();
        g_model.imeComp = std::move(t.comp);
        g_model.imeCands = std::move(t.cands);
        g_model.imeSel = t.sel;
    } else if (!g_model.imeComp.empty() || !g_model.imeCands.empty()) {
        g_model.imeComp.clear();
        g_model.imeCands.clear();
        g_model.imeSel = -1;
    }
    ui::Draw(g_model, w, h);
    overlay::SetImeWanted(g_model.wantIme);   // 在打名字：把输入法挂回来，能打中文
}

struct Hotkeys {
    Hotkey restart, resetOnly, panel, mark;
    std::string specs[4];
    bool parsed = false;
    // 存盘时也会调：快捷键没变就不重新解析（按键的按下状态要保留，不然按着时存盘会误触发）
    void Parse(const Config& c)
    {
        if (parsed && specs[0] == c.hkRestart && specs[1] == c.hkResetOnly && specs[2] == c.hkPanel &&
            specs[3] == c.hkAudioMark)
            return;
        parsed = true;
        specs[0] = c.hkRestart;
        specs[1] = c.hkResetOnly;
        specs[2] = c.hkPanel;
        specs[3] = c.hkAudioMark;
        restart = ParseHotkey(c.hkRestart);
        resetOnly = ParseHotkey(c.hkResetOnly);
        panel = ParseHotkey(c.hkPanel);
        mark = ParseHotkey(c.hkAudioMark);
        LogHotkey("Restart", c.hkRestart, restart);
        LogHotkey("ResetOnly", c.hkResetOnly, resetOnly);
        LogHotkey("Panel", c.hkPanel, panel);
        if (c.audioDiag || kAudioTest) LogHotkey("AudioMark", c.hkAudioMark, mark);
        padfilter::SetChord(PadButtons(panel));
    }
};

bool g_blocked = false;   // 现在是不是在挡游戏的输入（面板开着）

void SetPanel(bool open)
{
    overlay::SetOpen(open);
    g_blocked = overlay::IsOpen();
    padfilter::SetBlock(g_blocked);
    cursorfilter::SetBlock(g_blocked);
    kbmfilter::SetBlock(g_blocked);
}

bool AlwaysInstalled() { return true; }   // 没开的过滤器：当成已经装好，不去装

// 音效诊断（配置 AudioDiag=1）：和过滤器一样装不全就隔两秒再试
bool InstallAudioDiag(std::string& info)
{
    const bool ok = audiodiag::Install(ModuleDir(), kVersion, info);
    if (ok) {
        std::lock_guard<std::mutex> lk(g_mx);
        const Config& c = g_cfg;
        Say(Str::ChatDiagOn, c.hkAudioMark);
        char b[256];
        std::snprintf(b, sizeof(b), "配置：回据点再接 %d，只接任务 %d，翼龙 %d，缩短黑屏 %d，衣装修复 %d，猫饭 %d，全套 %d", c.reset,
                      c.acceptOnly, c.wyvern, c.quickBlackout, c.mantleFix, c.food != 0, !c.activeSet.empty());
        audiodiag::Note(b);
    }
    return ok;
}

// 手柄、光标过滤：游戏的 XInput 可能晚一点才加载，装不上就隔两秒再试，最多试 2 分钟
struct Filter {
    const char* name;
    bool (*install)(std::string&);
    bool (*installed)();
    int tries = 0;
    ULONGLONG last = 0;
    void Try(ULONGLONG now)
    {
        if (installed() || tries >= 60 || now - last <= 2000) return;
        last = now;
        ++tries;
        std::string info;
        const bool ok = install(info);
        if (ok || tries == 1 || tries == 60) Log("%s：%s", name, info.c_str());
        if (ok && overlay::IsOpen()) SetPanel(true);   // 面板已经开着：补上拦截
    }
};

DWORD WINAPI Worker(LPVOID)
{
    while (!::GetModuleHandleW(L"MonsterHunterWorld.exe") && !g_stop) ::Sleep(200);
    if (g_stop) return 0;
    inq::ReserveArena();

    const std::wstring dir = ModuleDir() + L"BetterINQ\\";
    const std::wstring cfgPath = dir + L"BetterINQ.ini";
    ::CreateDirectoryW(dir.c_str(), nullptr);
    // 先认出界面语言，日志从第一行起就用它写
    std::string cfgErr;
    bool cfgOk;
    {
        std::lock_guard<std::mutex> lk(g_mx);
        SetLang(SystemLang());
        cfgOk = LoadConfig(cfgPath, g_cfg, cfgErr);
        if (!cfgOk) g_cfg.language = LangCode(SystemLang());   // 读不到玩家选的语言：跟系统走
        SetLang(LangFromCode(g_cfg.language));
    }
    LogInit(dir + L"BetterINQ.log");
    Log("Better-IN-Q %s 启动", kVersion);
    updater::CleanUp(dir);
    const std::wstring dllPath = ModulePath();   // 更新时旧文件会改名，路径先记下来

    Hotkeys hk;
    // 配置文件在但读不了：这一局不存盘，不然一改设置就拿默认值把玩家的套装、猫饭全盖掉
    bool saveBlocked = false;
    {
        std::lock_guard<std::mutex> lk(g_mx);
        if (!cfgOk) {
            Log("配置：%s", cfgErr.c_str());
            saveBlocked = ::GetFileAttributesW(cfgPath.c_str()) != INVALID_FILE_ATTRIBUTES;
            if (saveBlocked) Say(Str::ChatNoConfig);
        }
        Log("配置：界面语言 %s", g_cfg.language.c_str());
        Log("配置：QuestID=%d Reset=%d AcceptOnly=%d Wyvern=%d ActiveSet=%s Food=%d，全套 %zu 个，猫饭 %zu 个",
            g_cfg.questId, g_cfg.reset, g_cfg.acceptOnly, g_cfg.wyvern, g_cfg.activeSet.c_str(), g_cfg.food,
            g_cfg.sets.size(), g_cfg.foods.size());
        g_model.cfg = &g_cfg;
        g_model.version = kVersion;
        hk.Parse(g_cfg);
    }

    Input in;
    if (!in.Init()) Log("手柄：XInput 未加载，手柄快捷键不可用");

    std::string report;
    bool ok;
    {
        std::lock_guard<std::mutex> lk(g_mx);
        ok = inq::Install(g_cfg, report);
        g_model.ready = ok;
    }
    if (!report.empty()) Log("安装问题：\n%s", report.c_str());

    overlay::Callbacks cb;
    cb.init = OnOverlayInit;
    cb.opened = OnOverlayOpened;
    cb.draw = OnOverlayDraw;
    std::string err;
    const bool panelOk = overlay::Install(cb, err);
    if (!panelOk) Log("面板：%s", err.c_str());

    if (ok) Chat(TF(Str::ChatReady, kVersion));
#ifdef BINQ_ANY_TEST
    if (ok) Chat(Tr(kTestNote));
#endif
    else Say(Str::NotReady);

    Filter filters[] = {{Tr("手柄"), padfilter::Install, padfilter::Installed},
                        {Tr("光标"), cursorfilter::Install, cursorfilter::Installed},
                        {Tr("键鼠"), kbmfilter::Install, kbmfilter::Installed},
                        {Tr("文件"), filelog::Install, AlwaysInstalled},
                        {Tr("音效诊断"), InstallAudioDiag, AlwaysInstalled}};
    const bool fileLog = g_cfg.logFileLoads;   // 记音效文件（排查用，看配置）
    if (fileLog) {
        filters[3].installed = filelog::Installed;
        Log("文件：已启用音效文件读取记录");
    }
    const bool audioDiag = g_cfg.audioDiag || kAudioTest;   // 音效诊断（排查用，看配置；改了要重开游戏）
    if (audioDiag) filters[4].installed = audiodiag::Installed;
    ULONGLONG lastTick = 0, dirtyAt = 0;
    unsigned extraFSeen = 0;   // F13~F24 哪些已经记过日志（每个只记一次）

    std::unique_ptr<Config> toSave;   // 要写盘的那份设置（拿着锁拷出来）
    while (!g_stop) {
        const ULONGLONG now = ::GetTickCount64();
        for (Filter& f : filters) f.Try(now);


        in.Poll();
        if (const int f = ExtraFKeyHeld()) {
            const unsigned bit = 1u << (f - VK_F13);
            if (!(extraFSeen & bit)) {
                extraFSeen |= bit;
                Log("按键：检测到 %s 按下（键盘上通常没有此键，可能由其他软件发送）", KeyName(f).c_str());
            }
        }
        bool capturing;   // 面板正在录快捷键：按的键是要录的，不当快捷键用
        {
            std::lock_guard<std::mutex> lk(g_mx);
            capturing = g_model.capturing && overlay::IsOpen();
            g_model.padHeld = in.PadHeld();
            if (capturing) g_model.keysHeld = KeysHeld();
            else g_model.keysHeld.clear();
        }
        if (in.Fired(hk.panel) && !capturing) {
            const bool want = !overlay::IsOpen();
            if (!overlay::Failed() && panelOk) SetPanel(want);
            // 要开却没开成（这一次拿不到交换链虚表，或者整局都不行）：说一声，别让人以为没按到
            if (want && !overlay::IsOpen())
                Say(overlay::Preparing() ? Str::ChatPanelWait : Str::ChatPanelFail);
        }
        // 面板刚打开就发现画不出来：别一直挡着手柄和鼠标
        if (overlay::Watchdog() && g_blocked) {   // 开了好几秒还画不出来：先关掉，别一直挡着输入
            SetPanel(false);
            Say(Str::ChatPanelBlank);
        }
        if (g_blocked && overlay::Failed()) {
            SetPanel(false);
            Say(Str::ChatPanelFail);
        }
        const bool open = overlay::IsOpen();
        if (audioDiag && in.Fired(hk.mark) && !capturing) {   // 听到音效不对：记下这一刻
            const int n = audiodiag::Mark();
            Log("音效诊断：标记 %d", n);
            if (n) Say(Str::ChatDiagMark, n);
        }
        const bool restartKey = in.Fired(hk.restart);       // 面板开着时不响应，免得在面板里误触
        const bool resetKey = in.Fired(hk.resetOnly);
        if (capturing) hk.panel.blockedBy = 0;              // 在录键：按的是要录的键，不算
        if (open) hk.restart.blockedBy = hk.resetOnly.blockedBy = 0;
        LogBlocked("Panel", hk.panel);
        LogBlocked("Restart", hk.restart);
        LogBlocked("ResetOnly", hk.resetOnly);

        {
            std::lock_guard<std::mutex> lk(g_mx);
            ui::Model& m = g_model;
            // 设置先生效，再处理重开、原地换上：不然套装刚设好的猫饭、任务马上被全局设置冲掉
            if (m.reqSave) {             // 设置马上生效；写盘等停手 0.4 秒，免得打一个字存一次
                m.reqSave = false;
                inq::ApplyOptions(g_cfg);
                dirtyAt = now;
            }
            if (!open && restartKey) {
                Log("快捷键：重开");
                audiodiag::Note(std::string("快捷键重开，") + (g_cfg.reset ? "回据点再接" : (g_cfg.acceptOnly ? "只接任务" : "直接重开")));
                padfilter::Trace(30000);
                inq::RequestRestart(g_cfg);
            }
            if (!open && resetKey) {
                Log("快捷键：只重置回据点");
                audiodiag::Note("快捷键只重置回据点");
                padfilter::Trace(30000);
                inq::RequestRestart(g_cfg, true);
            }

            if (m.reqEat) {
                m.reqEat = false;
                inq::FoodApplied(g_cfg);
                inq::ApplyOptions(g_cfg);   // 之前自己吃的不算了：重开用的也换成它
            }
            if (m.reqClose) { m.reqClose = false; SetPanel(false); }
            if (m.reqRestart) {
                m.reqRestart = false;
                Log("面板：重开");
                audiodiag::Note("面板重开");
                padfilter::Trace(30000);
                inq::RequestRestart(g_cfg);
            }
            if (m.reqUpdate) {
                m.reqUpdate = false;
                updater::Start(dllPath, dir, kVersion);
            }
            if (!m.reqApplySet.empty()) {
                Log("面板：原地换上");
                inq::ApplySetInPlace(g_cfg, m.reqApplySet);
                m.reqApplySet.clear();
            }
            if (dirtyAt && now - dirtyAt > 400) {
                dirtyAt = 0;
                toSave.reset(new Config(g_cfg));
            }
            if (g_refreshNames) {
                g_refreshNames = false;
                m.equipNames.clear();
                m.itemNames.clear();
                for (const auto& e : inq::ListEquipLoadouts()) m.equipNames.push_back({e.number, e.name});
                for (const auto& it : inq::ListItemLoadouts()) m.itemNames.push_back({it.number, it.name});
            }
            if (now - lastTick >= 100) {
                lastTick = now;
                inq::Tick(g_cfg);
                const updater::Status up = updater::Get();
                if (!open && up.state != m.update.state) {   // 面板已经关了：结果在聊天框里说
                    if (up.state == updater::State::Done) Say(Str::UpDone, up.version);
                    if (up.state == updater::State::Failed) Chat(T(Str::ChatPrefix) + updater::FailText(up));
                }
                m.update = up;
                m.status = LastChat(6000);
            }
        }
        // 写盘放到锁外面：面板开着时画面那边每帧都等这把锁，磁盘慢（杀毒在扫）时游戏和输入法候选框会跟着卡
        if (toSave) {
            if (saveBlocked) Log("配置：启动时配置文件读取失败，本次不保存");
            else if (!SaveConfig(cfgPath, *toSave)) Log("配置：保存失败");
            hk.Parse(*toSave);
            toSave.reset();
        }
        padfilter::FlushTrace();
        if (fileLog)
            for (const std::string& line : filelog::Drain()) Log("%s", line.c_str());
        FlushChat();
        if (audioDiag) audiodiag::Tick();
        ::Sleep(16);
    }
    return 0;
}

} // namespace

extern "C" __declspec(dllexport) BOOL BetterINQ_IsInstalled() { return TRUE; }

// 和别的插件（比如卡点猎人）共用游戏里的输入函数指针时用：告诉它我们把 api 换成了谁，它好接在后面（见 hook.h）
extern "C" __declspec(dllexport) void* InputHookFor(void* api) { return hook::ChainHookFor(api); }

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        ::DisableThreadLibraryCalls(module);
        HANDLE t = ::CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
        if (t) ::CloseHandle(t);
    } else if (reason == DLL_PROCESS_DETACH) {
        ::InterlockedExchange(&g_stop, 1);
    }
    return TRUE;
}
