// ============================================================================
//  inq.cpp —— INQ.CT 的移植
//
//  两个上下文钩子（ApplyResetAndEquip / QuestLoad）跑在游戏线程里，逻辑和 CT
//  的汇编逐路径对应，连「改了寄存器再直接返回」的分支也照搬 —— 游戏后续代码
//  看到的寄存器值必须和用 CT 时一样。CT 里用 db 手写的相对跳转，按字节数核对过，
//  跳到的就是注释里写的 Z / Y / [Restart],0 那几处。
// ============================================================================
#include "inq.h"

#include "earfix.h"
#include "foodgate.h"
#include "itemgate.h"
#include "gamedata.h"
#include "game.h"
#include "hook.h"
#include "log.h"

#include <windows.h>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <cwchar>
#include <algorithm>
#include <mutex>
#include <psapi.h>
#include <tlhelp32.h>

namespace inq {

State g;

namespace {

using namespace game;
using hook::Ctx;

bool g_ready = false;
int g_restartCount = 0;           // 这次开游戏插件重开了几次（诊断日志用）
bool g_wasLoading = false;

// 诊断：钩子在游戏线程里只记个数，Tick 里再写日志
volatile LONG g_evEquip = 0, g_evReset = 0, g_evAccept = 0, g_evDepart = 0;
volatile LONG g_resetCursor = 0;   // 上次重置时菜单光标停在第几项
// 重开 / 换装借用的调用点（ApplyResetAndEquip）：诊断计数，和等不到「正常的那一次」时的备用条件（见 OnApplyResetAndEquip）
volatile LONG64 g_siteAx = 0, g_siteExact = 0, g_siteFallback = 0, g_questSite = 0;
volatile std::uint64_t g_siteLastRax = 0, g_siteLastRbx = 0;
volatile ULONGLONG g_siteExactAt = 0;   // 上一次正常条件（ax=71D0、bx=02A0）出现的时刻
volatile ULONGLONG g_reqAt = 0;         // 上一次提出重开 / 换装请求的时刻
volatile LONG64 g_mantleCalls = 0, g_mantleSkips = 0;   // 衣装修复那个函数：被调几次 / 被我们提前返回几次
// 最近一次调它的现场（钩子里直接写，Tick 里看到次数变了就记一行）：返回地址 = 谁调的，rcx = 对象，rsi
volatile std::uint64_t g_mantleCaller = 0, g_mantleObj = 0, g_mantleRsi = 0;
bool g_mantleFixOn = false;
int g_lastEquipSet = 0, g_lastItemSet = 0;   // 最近一次插件换上的装备 / 道具套装（编号，诊断用）
int g_itemCheck = 0;                         // 重开时套的道具套装在哪一格，进任务后核对一次道具袋（诊断用）
ItemGate g_itemGate;                         // 重开时什么时候套道具套装（见 itemgate.h）

// kMsgDone：重开流程到此结束、不会再接任务（不提示，只让猫饭的闸门退膛）
enum MsgBit : std::uint32_t { kMsgEquip = 1, kMsgQuest = 2, kMsgCant = 4, kMsgWindow = 8, kMsgNoQuest = 16, kMsgDone = 32 };

// 钩子在游戏线程里置位、Tick 在主循环里取走清零：都用原子操作，免得同时发生时丢掉一位
void Msg(std::uint32_t bit) { ::InterlockedOr(reinterpret_cast<volatile LONG*>(&g.message), (LONG)bit); }

// ---------------------------------------------------------------------------
//  ApplyResetAndEquip：原指令 mov rcx,rbx ; call [rax+70]
//  只在 ax==71D0 && bx==02A0（某个 UI 对象的那一次调用）时介入：
//    · 有待套用的装备套装 → 借这次调用让游戏自己换装（换虚表、换对象）
//    · 否则如果请求了重开 → 判断当前能不能重开，能就借这次调用触发游戏的重置
// ---------------------------------------------------------------------------
void CantQ()
{
    Msg(kMsgCant);
    g.restart = 0;
    g.resetOnly = 0;
}

// 重开这一下做不做得成（和下面「重开」那段的判断一致）
bool CanRestartNow()
{
    const std::uintptr_t ui = Ui();
    if (!ui) return false;
    if (Rd<std::uint32_t>(P(ui + 0x20) + 0x1D04) != 0) return false;   // 正在读盘
    const std::uintptr_t q = P(pQuest);
    if (!q) return false;
    const std::uint32_t st = Rd<std::uint32_t>(q + 0x38);
    if (st == 4 || st == 5) return Rd<std::uint32_t>(q + 0x58) == 4;   // 结算画面
    if (st == 1 || st == 0xD) return true;                            // 据点 / 调查
    return st == 2 && Rd<std::uint32_t>(q + 0x54) == 2;               // 任务里
}

void OnApplyResetAndEquip(Ctx* c)
{
    if ((c->rax & 0xFFFF) != 0x71D0) return;
    ::InterlockedIncrement64(&g_siteAx);
    g_siteLastRax = c->rax;
    g_siteLastRbx = c->rbx;
    if ((c->rbx & 0xFFFF) == 0x02A0) {
        ::InterlockedIncrement64(&g_siteExact);
        g_siteExactAt = ::GetTickCount64();
    } else {
        // 正常条件（出自 CT）里的 bx 是对象地址的低 16 位：换一台机器、装了别的模组，对象不一定在这个位置上，
        // 正常的那一次就永远等不到（有玩家在据点、任务里重开都只有「重置失败」）。
        // 有请求在等、正常的那一次 1 秒内没出现过、请求也已经等了 0.3 秒：借同一个类（虚表低位一样）的这一次调用
        if (g.equipLoadout == 0 && g.restart != 1) return;
        const ULONGLONG now = ::GetTickCount64();
        if (now - g_siteExactAt < 1000 || now - g_reqAt < 300) return;
        ::InterlockedIncrement64(&g_siteFallback);
    }

    // ---------------- 装备套装 ----------------
    if (g.equipLoadout != 0) {
        const std::uint32_t n = (std::uint32_t)g.equipLoadout;
        g.equipLoadout = 0;
        // 这次是为重开换装：先看重开做不做得成。做不成就别换（不然人在野外装备白换了，任务也没重开）
        if (g.restart == 1 && !g.resetOnly && !CanRestartNow()) { CantQ(); return; }
        if (n > 224) { Msg(kMsgEquip); return; }           // popp：寄存器原样
        const std::uintptr_t slot = SaveSlot();
        if (!slot) { Msg(kMsgEquip); return; }
        const std::uint32_t i = n - 1;
        if (Rd<std::uint32_t>(slot + std::uintptr_t(i) * 0x2B0 + 0x10CCF4) == 0xFFFFFFFF) {
            Msg(kMsgEquip);                                  // 这一格没放武器 = 空套装
            return;
        }
        const std::uint32_t page = i / 8, idx = i % 8;
        const std::uintptr_t ui = Ui();
        const std::uintptr_t rcx = ui ? P(ui + 0x310) : 0;
        const std::uintptr_t a60 = ui ? P(ui + 0x60) : 0;
        if (!rcx || !a60) { Msg(kMsgEquip); return; }
        // 用到的指针先全读出来、都不是空的再动手：寄存器换成空对象，游戏一调就崩
        const std::uintptr_t pageObj = P(rcx + 0x2960);
        const std::uintptr_t r10 = P(rcx + 0x2958);
        const std::uintptr_t rbx = P(a60 + 0x470);
        if (!pageObj || !r10 || !rbx) { Msg(kMsgEquip); return; }
        // 要写的地方都可写才动手：写了一半就把寄存器换掉，游戏拿半套状态去换装会崩
        if (!Writable(pageObj + 0x240, 4) || !Writable(r10 + 0x274, 4) || !Writable(a60 - 0x80 + 0x2A28, 0x40)) {
            Msg(kMsgEquip);
            return;
        }
        Wr<std::uint32_t>(pageObj + 0x240, page);
        Wr<std::uint32_t>(r10 + 0x274, idx);
        const std::uintptr_t rdi = a60 - 0x80;
        const std::uintptr_t rsi = rbx - 0x5E0;
        Wr<std::uint64_t>(rdi + 0x2A60, rdi + 0x2A28);
        Wr<std::uint64_t>(rdi + 0x2A30, rcx);
        Wr<std::uint64_t>(rdi + 0x2A28, kEquipCmd);
        c->rax = kVtEquipApply;
        c->rbx = rbx;
        c->rcx = rcx;
        c->rdx = idx;          // div ebx 之后 edx = 余数（高 32 位清零）
        c->rdi = rdi;
        c->rsi = rsi;
        c->r10 = r10;
        g_lastEquipSet = (int)n;
        ::InterlockedIncrement(&g_evEquip);
        return;
    }

    // ---------------- 重开 ----------------
    if (g.restart != 1) return;
    const std::uintptr_t ui = Ui();
    if (!ui) { CantQ(); return; }
    const std::uintptr_t load = P(ui + 0x20);
    if (Rd<std::uint32_t>(load + 0x1D04) != 0) { CantQ(); return; }   // 正在读盘
    const std::uintptr_t q = P(pQuest);
    if (!q) { CantQ(); return; }
    const std::uint32_t st = Rd<std::uint32_t>(q + 0x38);

    if (st == 4) {                                                     // skipR：结算画面
        if (Rd<std::uint32_t>(q + 0x58) != 4) { CantQ(); return; }
        Wr<float>(q + 0x131A0, 3601.0f);                               // 把结算计时拨到头
        if (g.resetOnly) { g.resetOnly = 0; g.restart = 0; }           // 只重置：照常回据点就完了
        return;                                                        // restart 保持 1，回据点后接着走
    }
    if (st == 5) {                                                     // skipR2
        if (Rd<std::uint32_t>(q + 0x58) != 4) { CantQ(); return; }
        Wr<std::uint32_t>(q + 0x38, 7);
        g.restart = 0;
        g.resetOnly = 0;
        Msg(kMsgDone);   // 这条路到此为止，不接任务：回据点那次读盘别写猫饭
        return;
    }
    if ((st == 1 || st == 0xD) && g.resetOnly) {                       // 只重置，但本来就在据点 / 调查
        g.resetOnly = 0;
        g.restart = 0;
        Msg(kMsgNoQuest);
        return;
    }
    g.restart = 3;
    if (st == 1 || st == 0xD) return;                                  // 在据点 / 调查 → 直接去接任务
    if (st != 2 || Rd<std::uint32_t>(q + 0x54) != 2) { CantQ(); return; }   // 不在任务里

    // optioncheck（CT 的 Restart+6：这一次只重置 → restart 归 0，不拦回据点、也不接任务）
    g.restart = 3;
    if (g.resetOnly) {
        g.resetOnly = 0;
        g.restart = 0;
    } else if (!(g.optAcceptOnly == 1 || g.optReset == 1)) {
        g.restart = 2;                                                 // 直接重开：拦住回据点
    }

    // ifquest：死了的话先补满血、把动作清零，免得重置卡在倒地状态
    const std::uintptr_t pl = P(P(pPlayerA) + 0x108);
    const std::uintptr_t hp = pl ? P(pl + 0x7670) : 0;
    if (hp && Rd<std::uint32_t>(hp + 0x64) == 0) {
        Wr<float>(hp + 0x64, 100.0f);
        Wr<std::uint32_t>(pl + 0x62B8, 0);
    }

    // resetmain：借这次调用触发游戏自己的重置函数
    const std::uintptr_t a = P(ui + 0xA8);
    if (!a) { CantQ(); return; }
    const std::uintptr_t rdi = a - 0xB0;
    const std::uintptr_t rsi = P(a + 0x260);
    if (!rsi) { CantQ(); return; }
    // 重置等于替玩家点一下菜单里的「返回据点」。游戏点的是光标停着的那一项，不一定是第 0 项：
    // 从菜单进过名片这类界面，光标就留在那一项上，菜单关了也不归零。CT 只换第 0 项，点到的就还是名片。
    // 所以光标在哪一项，就把哪一项换成「返回据点」
    const std::uintptr_t list = rsi + 0x1850;
    if (!Readable(list + 0x1D8, 0xA0)) { CantQ(); return; }
    std::uint32_t cur = Rd<std::uint32_t>(list + 0x274);
    if (cur >= std::min<std::uint32_t>(Rd<std::uint32_t>(list + 0x1D8), 32)) cur = 0;   // +1D8 = 一共几项
    if (!Writable(rsi + 0x2410, 0x47C) || !Writable(rdi + 0x1DB4, 0xD24 + cur * 8) || !Writable(list + 0x274, 4)) {   // 同上：写不全就别发
        CantQ();
        return;
    }
    Wr<std::uint32_t>(list + 0x274, cur);
    Wr<std::uint64_t>(rsi + 0x2478, kResetCmd);
    Wr<std::uint64_t>(rsi + 0x2480, list);
    Wr<std::uint64_t>(rsi + 0x24B0, rsi + 0x2478);
    Wr<std::uint64_t>(rdi + 0x2AD0 + cur * 8, kResetCmd2);
    Wr<std::uint32_t>(rdi + 0x1DB4, 2);
    Wr<std::uint8_t>(rdi + 0x2348, 0xC9);
    Wr<float>(rsi + 0x2410, 10.0f);
    Wr<std::uint32_t>(rsi + 0x2888, 0xA);
    c->rax = kVtReset;
    c->rbx = rsi + 0x2270;
    c->rdi = rdi;
    c->rsi = rsi;
    ::InterlockedExchange(&g_resetCursor, (LONG)cur);
    ::InterlockedIncrement(&g_evReset);
}

// ---------------------------------------------------------------------------
//  QuestLoad：原指令 test dword [rcx+2298],80000011（rcx = 任务柜台的 UI 对象）
//    restart==3 → 接任务（任务 ID 无效就用上一次的）
//    restart==4 → 出发
// ---------------------------------------------------------------------------
// 套道具套装的界面命令还排着，游戏没执行（执行完那一格和总条数都会清零）
bool ItemCmdQueued()
{
    const std::uintptr_t uib = P(pUiBase);
    return uib && Rd<std::uint64_t>(uib + 0x8F60) != 0 && Rd<std::uint64_t>(uib + 0x4F60) == kItemLoadoutCmd &&
           Rd<std::uint64_t>(uib + 0x4F98) == uib + 0x4F60;
}

void Stop(Ctx* c, std::uintptr_t rax)
{
    Msg(kMsgQuest);
    g.restart = 0;
    c->rax = rax;
}

void OnQuestLoad(Ctx* c)
{
    ::InterlockedIncrement64(&g_questSite);
    const std::uintptr_t o = c->rcx;
    const std::uintptr_t ui = Ui();

    if (g.restart == 4) {                                              // goquest
        const std::uintptr_t r = ui ? P(ui + 0x3B8) : 0;
        if (!r) return;
        c->rax = r;
        if (Rd<std::uint8_t>(o + 0x2298) == 0xEA) { Stop(c, r); return; }
        if (Rd<std::uint32_t>(r + 0x28F0) == 0) return;
        Wr<std::uint32_t>(r + 0x28F0, 8);                              // 出发
        const std::uintptr_t q = P(pQuest);
        c->rbx = q;
        const std::uint32_t stage = Rd<std::uint32_t>(q + 0x291B0);
        // 普通地图（101~109）默认营地起始；勾了翼龙起始就不改
        if (stage > 100 && stage <= 109 && g.optWyvern != 1) Wr<std::uint32_t>(r + 0x28F8, 1);
        g.restart = 0;
        ::InterlockedIncrement(&g_evDepart);
        return;
    }
    if (g.restart != 3 || !ui) return;

    const std::uintptr_t load = P(ui + 0x20);
    c->rax = load;
    if (Rd<std::uint32_t>(load + 0x1D04) != 0) return;                // 还在读盘
    const std::uintptr_t pb = P(P(pPlayerB) + 0x108);
    const std::uintptr_t q = P(pQuest);
    c->rbx = pb;
    c->rax = q;
    if (g.optReset | g.optAcceptOnly) {                                // word [Restart+4] != 0
        const std::uint32_t st = Rd<std::uint32_t>(q + 0x38);
        if (st == 1) { if (Rd<std::uint32_t>(pb + 0x1138) != 3) return; }      // 据点：等角色站稳
        else if (st == 0xD) { if (Rd<std::uint32_t>(pb + 0x10F0) != 3) return; } // 调查：同上
        else return;
    }
    // 旧任务已经退完，道具套装这时候套才留得住：套上之前先不接任务（见 itemgate.h）
    if (g_itemGate.Hold(::GetTickCount64(), ItemCmdQueued())) return;
    // checkaccept
    const bool acceptOnly = g.optAcceptOnly == 1;
    g.restart = acceptOnly ? 0 : 4;

    // accept
    const std::uintptr_t rbx = P(ui + 0x3C8);
    c->rbx = rbx;
    if (!rbx) { Stop(c, c->rax); return; }                             // 柜台对象没了：别把命令发出去
    std::uint32_t qid = g.questId;
    if (qid < 101 || qid > 67809) {                                    // Z：用上一次的任务
        const std::uintptr_t last = P(ui + 0x3B8);
        c->rax = last;
        if (!last || !Readable(last + 0x2B94, 4) || Rd<std::uint32_t>(last + 0x2B94) == 0xFFFFFFFF) { Stop(c, last); return; }
        qid = Rd<std::uint32_t>(last + 0x2B94);
        // 不记进 g.questId：下次重开还要重新读「上一次的任务」（中间自己接过别的任务就跟着变）
    }
    // Y（要写的地方都可写才发命令，同上）
    if (!Writable(rbx + 0x292C, 4) || !Writable(o + 0x1D04, 0xDC8)) { Stop(c, c->rax); return; }
    Wr<std::uint32_t>(rbx + 0x292C, qid);
    Wr<std::uint64_t>(o + 0x2938, rbx);
    Wr<std::uint32_t>(o + 0x2940, 0xFFFFFFFF);
    Wr<std::uint64_t>(o + 0x2968, o + 0x2930);
    Wr<float>(o + 0x2AC8, 1.0f);
    Wr<std::uint64_t>(o + 0x2930, kQuestAcceptCmd);
    Wr<std::uint8_t>(o + 0x2298, 0xC9);
    Wr<std::uint32_t>(o + 0x1D04, 2);
    c->rax = kQuestAcceptCmd;
    ::InterlockedIncrement(&g_evAccept);
}

// ---------------------------------------------------------------------------
//  安装
// ---------------------------------------------------------------------------
bool BytesAre(std::uintptr_t a, const char* hex)
{
    std::uint8_t want[32];
    std::size_t n = 0;
    for (const char* p = hex; *p && n < sizeof(want);) {
        if (*p == ' ') { ++p; continue; }
        want[n++] = (std::uint8_t)std::strtoul(std::string(p, 2).c_str(), nullptr, 16);
        p += 2;
    }
    return Readable(a, n) && std::memcmp(reinterpret_cast<const void*>(a), want, n) == 0;
}

std::string Hex(std::uintptr_t a, std::size_t n)
{
    if (!Readable(a, n)) return Tr("(无法读取)");
    std::string s;
    char b[4];
    for (std::size_t i = 0; i < n; ++i) {
        std::snprintf(b, sizeof(b), "%02X ", reinterpret_cast<const std::uint8_t*>(a)[i]);
        s += b;
    }
    return s;
}

template <class T> bool PatchValue(std::uintptr_t a, T expect, T to, const char* what, std::string& rep)
{
    T cur{};
    std::memcpy(&cur, reinterpret_cast<const void*>(a), sizeof(T));
    if (std::memcmp(&cur, &expect, sizeof(T)) != 0) {
        Log("补丁：%s 未修改，当前值与原值不符（%s）", what, Hex(a, sizeof(T)).c_str());
        rep += std::string("·") + what + Tr(" 未修改（已被修改或版本不同）\n");
        return false;
    }
    hook::WriteMem(a, &to, sizeof(T));
    Log("补丁：%s 已应用", what);
    return true;
}

} // namespace

bool Ready() { return g_ready; }

void ReserveArena()
{
    std::uintptr_t tb = 0;
    std::size_t tl = 0;
    if (hook::TextRange(EXE, tb, tl)) hook::InitArena(tb, tb + tl);
}

bool Install(const Config& cfg, std::string& report)
{
    report.clear();
    std::uintptr_t tb = 0;
    std::size_t tl = 0;
    if (!hook::TextRange(EXE, tb, tl)) { report = Tr("游戏代码段读取失败"); return false; }

    // Steam 的壳要等游戏自己把代码解开。等到固定点位的原始字节出现（最多 3 分钟）。
    struct Fixed { std::uintptr_t at; const char* bytes; const char* name; };
    const Fixed fixed[] = {
        {kBaseLoad,   "E8 2C 71 7A FF", "BaseLoad"},
        {kBaseLoad2,  "E8 3B A2 F5 FF", "BaseLoad2"},
        {kQuickLoad,  "E8 B6 DA FF FF", "QuickLoad"},
        {kMantleLoad, "40 53 48 83 EC 40 48 8B D9 E8 82 9D", "MantleLoad"},
    };
    const ULONGLONG t0 = ::GetTickCount64();
    for (;;) {
        int ok = 0;
        for (const auto& f : fixed) ok += BytesAre(f.at, f.bytes);
        if (ok > 0) break;
        if (::GetTickCount64() - t0 > 180000) break;
        ::Sleep(200);
    }
    ::Sleep(1500);   // 让同时启动的别的模组先打完它们的补丁，再看现场
    Log("启动：代码段就绪，等待 %llu ms", (unsigned long long)(::GetTickCount64() - t0));

    if (!hook::InitArena(tb, tb + tl)) { report = Tr("可执行内存申请失败"); return false; }
    if (hook::ArenaFar())
        Log("挂钩：跳板内存 %p，距模块过远，经 .text 尾部中转（剩余 %zu 字节）",
            (void*)hook::ArenaBase(), hook::CaveFree());
    else
        Log("挂钩：跳板内存 %p", (void*)hook::ArenaBase());

    bool core = true;
    auto need = [&](bool ok, const char* name, const std::string& why) {
        if (ok) { Log("挂钩：%s 安装成功", name); return; }
        core = false;
        Log("挂钩：%s 安装失败：%s", name, why.c_str());
        report += std::string("·") + name + Tr("：") + why + "\n";
    };

    // 特征码：必须恰好一处
    const auto h1 = hook::FindAll(tb, tl, kAobApplyResetAndEquip);
    const auto h2 = hook::FindAll(tb, tl, kAobQuestLoad);
    Log("挂钩：ApplyResetAndEquip 特征码 %zu 处%s", h1.size(), h1.size() == 1 ? "" : Tr("（应为 1 处）"));
    Log("挂钩：QuestLoad 特征码 %zu 处", h2.size());

    // 固定点位
    bool fixedOk[4];
    for (int i = 0; i < 4; ++i) {
        fixedOk[i] = BytesAre(fixed[i].at, fixed[i].bytes);
        if (!fixedOk[i]) Log("挂钩：%s 处字节不匹配：%s", fixed[i].name, Hex(fixed[i].at, 12).c_str());
    }

    // 核心钩子要么全装，要么一个都不装 —— 装一半比不装更糟（会卡在重置中）
    if (h1.size() == 1 && h2.size() == 1 && fixedOk[0] && fixedOk[1] && fixedOk[2]) {
        static const std::uint8_t d1[] = {0x48, 0x8B, 0xCB, 0xFF, 0x50, 0x70};
        static const std::uint8_t d2[] = {0xF7, 0x81, 0x98, 0x22, 0x00, 0x00, 0x11, 0x00, 0x00, 0x80};
        need(hook::InstallCtxHook(h1[0], 6, OnApplyResetAndEquip, d1, sizeof(d1)), "ApplyResetAndEquip", Tr("挂钩失败"));
        need(hook::InstallCtxHook(h2[0], 10, OnQuestLoad, d2, sizeof(d2)), "QuestLoad", Tr("挂钩失败"));
        need(hook::InstallCallGate(kBaseLoad, &g.restart, 2, -1), "BaseLoad", Tr("挂钩失败"));
        need(hook::InstallCallGate(kBaseLoad2, &g.restart, 2, 3), "BaseLoad2", Tr("挂钩失败"));
        need(hook::InstallCallGate(kQuickLoad, &g.restart, 2, -1), "QuickLoad", Tr("挂钩失败"));
    } else {
        core = false;
        report += Tr("·重开相关代码不匹配，可能是游戏版本不同或已被其他模组修改"
                  "（同时开着 IN-Q.exe 也会这样）\n");
        if (h1.size() != 1) report += Tr("  ApplyResetAndEquip 特征码找到 ") + std::to_string(h1.size()) + Tr(" 处\n");
        if (h2.size() != 1) report += Tr("  QuestLoad 特征码找到 ") + std::to_string(h2.size()) + Tr(" 处\n");
        for (int i = 0; i < 3; ++i)
            if (!fixedOk[i]) report += std::string("  ") + fixed[i].name + Tr(" 已被修改\n");
    }

    // 黑龙开局脱衣装的修复：函数开头，rsi==0 时直接返回。这是修 bug，一直开着
    {
        if (fixedOk[3]) {
            // 前后各数一下次数（诊断用，lock inc 不碰别的寄存器，标志位随后被 test 重写）
            auto count = [](hook::Emitter& e, volatile LONG64* p) {
                e.b({0x50, 0x48, 0xB8}).u64(reinterpret_cast<std::uint64_t>(p))   // push rax ; mov rax,imm64
                 .b({0xF0, 0x48, 0xFF, 0x00, 0x58});                              // lock inc qword [rax] ; pop rax
            };
            hook::Emitter e;
            // 记现场（只用 mov / push / pop，不动标志位）：返回地址、rcx、rsi
            e.b({0x50, 0x48, 0x8B, 0x44, 0x24, 0x08, 0x52})                 // push rax ; mov rax,[rsp+8] ; push rdx
             .b({0x48, 0xBA}).u64(reinterpret_cast<std::uint64_t>(&g_mantleCaller)).b({0x48, 0x89, 0x02})   // mov [g_mantleCaller],rax
             .b({0x48, 0xBA}).u64(reinterpret_cast<std::uint64_t>(&g_mantleObj)).b({0x48, 0x89, 0x0A})      // mov [g_mantleObj],rcx
             .b({0x48, 0xBA}).u64(reinterpret_cast<std::uint64_t>(&g_mantleRsi)).b({0x48, 0x89, 0x32})      // mov [g_mantleRsi],rsi
             .b({0x5A, 0x58});                                               // pop rdx ; pop rax
            count(e, &g_mantleCalls);
            if (cfg.mantleFix) {
                e.b({0x48, 0x85, 0xF6, 0x75, 0x11});        // test rsi,rsi ; jnz 继续（跳过下面 17 字节）
                count(e, &g_mantleSkips);                    // 16 字节
                e.b({0xC3});                                 // ret
            }
            e.b({0x40, 0x53, 0x48, 0x83, 0xEC, 0x40})       // 继续：push rbx ; sub rsp,40
             .jmpAbs(kMantleLoad + 6);
            const std::uintptr_t s = hook::Commit(e);
            if (s && hook::PatchJump(kMantleLoad, 6, s)) {
                g_mantleFixOn = cfg.mantleFix;
                Log(cfg.mantleFix ? Tr("挂钩：MantleLoad 安装成功，衣装修复开启") : Tr("挂钩：MantleLoad 安装成功，衣装修复关闭（MantleFix=0，仅记录）"));
            } else {
                report += Tr("·衣装修复安装失败\n");
            }
        } else {
            report += Tr("·衣装修复未安装，该处已被其他模组修改（如 MantleRemover）\n");
        }
    }

    // 快速重置（一直开）、缩短转场黑屏
    if (core) PatchValue<std::uint32_t>(kQuickReset, 4, 5, Tr("快速重置"), report);
    if (cfg.quickBlackout) {
        PatchValue<float>(kBlackOut1, 1.4f, 0.1f, Tr("转场黑屏1"), report);
        PatchValue<float>(kBlackOut2, 0.5f, 0.1f, Tr("转场黑屏2"), report);
    }

    ApplyOptions(cfg);
    g_ready = core;
    return core;
}

// 诊断：游戏这会儿占的内存、开着的句柄。重开多次后音效变差 / 消失，看是不是每重开一次就漏掉一些
void LogUsage(const char* when)
{
    PROCESS_MEMORY_COUNTERS_EX pm{};
    pm.cb = sizeof(pm);
    if (!::K32GetProcessMemoryInfo(::GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pm), sizeof(pm)))
        pm.PrivateUsage = 0;
    DWORD handles = 0;
    ::GetProcessHandleCount(::GetCurrentProcess(), &handles);
    const char* mode = g.optAcceptOnly ? Tr("只接任务") : (g.optReset ? Tr("回据点再接") : Tr("直接重开"));
    // 窗口对象（窗口、钩子、输入法上下文……，每个进程最多一万个）：开面板时建临时窗口报过「用光了」，盯着看它涨不涨。
    // GetGuiResources：1 = 现在的窗口对象数，4 = 最多到过多少，0 = GDI 对象数
    const HANDLE me = ::GetCurrentProcess();
    Log("%s：内存 %llu MB，句柄 %lu，窗口对象 %lu（峰值 %lu），GDI %lu；已重开 %d 次，%s", when,
        (unsigned long long)(pm.PrivateUsage >> 20), handles, (unsigned long)::GetGuiResources(me, 1),
        (unsigned long)::GetGuiResources(me, 4), (unsigned long)::GetGuiResources(me, 0), g_restartCount, mode);
}

// ---------------------------------------------------------------------------
//  诊断：查「重开多次后音效变差 / 某个音效没了」
//
//  读重置逻辑能想到三种原因，各记一样东西去验证（都只读、只写日志）：
//  1. 状态卡住。直接重开会拦掉回据点的那次读盘（BaseLoad / BaseLoad2 / QuickLoad），场景不卸载：
//     场景、机关、天气切换这些音效库只在第一次进任务时加载，重开时不重新加载（filelog 里看得到）。
//     上一把打到一半时留下的全局声音状态（比如煌黑龙的属性 / 天气切换、被吼时的闷音、倒地）没人复位，
//     带进下一把。这种情况和「重开了几次」无关，和「在哪一刻按的重开」有关
//     → LogRestartMoment：记下按重开那一刻任务进行了多久、玩家的体力和动作
//  2. 收尾被跳过。快速重置跳过任务状态 4、5（各 4 秒左右，游戏在这里淡出、停掉任务里的声音）。
//     正在响的循环音（怪的叫声、火焰、蓄力）没走正常的停止流程，可能一直占着发声位，
//     重开次数多了位子占满，短音效（见切的「叮」）就被挤掉
//     → ThreadProfile：读盘完后量 10 秒各线程用的 CPU。占着的声音越多，声音线程越忙，
//       同一个线程（看起始地址）一次比一次高就是它
//  3. 资源越攒越多。怪物、事件的音效库每次重开都重新加载，卸载却可能被跳过
//     → 读盘完那一行的内存、句柄（已经有了）
// ---------------------------------------------------------------------------
ULONGLONG g_loadDoneAt = 0;   // 上一次读盘完的时刻

void LogRestartMoment(bool resetOnly)
{
    const std::uintptr_t q = P(pQuest);
    const int st = q ? (int)Rd<std::uint32_t>(q + 0x38) : -1, ui = q ? (int)Rd<std::uint32_t>(q + 0x54) : -1;
    const std::uintptr_t a = P(pPlayerA);
    const std::uintptr_t pl = a ? P(a + 0x108) : 0;
    const std::uintptr_t hc = pl ? P(pl + 0x7670) : 0;
    char vit[128];
    std::snprintf(vit, sizeof(vit), "%s", Tr("玩家数据读取失败"));
    if (hc && Readable(hc + 0x60, 8) && Readable(pl + 0x62B8, 4)) {
        const float maxHp = Rd<float>(hc + 0x60), hp = Rd<float>(hc + 0x64);
        std::snprintf(vit, sizeof(vit), Tr("体力 %.0f/%.0f%s，动作 %u"), hp, maxHp, hp <= 0 ? Tr("，倒地") : "",
                      Rd<std::uint32_t>(pl + 0x62B8));
    }
    const char* mode = resetOnly ? Tr("只重置回据点") : (g.optAcceptOnly ? Tr("只接任务") : (g.optReset ? Tr("回据点再接") : Tr("直接重开")));
    const long long since = g_loadDoneAt ? (long long)((::GetTickCount64() - g_loadDoneAt) / 1000) : -1;
    Log("重开：第 %d 次，距上次读盘 %lld 秒，场景 %d，柜台 %d，%s，%s", g_restartCount, since, st, ui, vit, mode);
}

struct ThreadCpu {
    DWORD tid;
    ULONGLONG cpu;          // 内核 + 用户，100 纳秒
    std::uintptr_t start;   // 线程的起始地址（同一种线程每次开游戏都一样，拿它认线程）
};

// 读一条线程用的 CPU 和起始地址。h 只要有「查询」权限（完整的才读得到起始地址）
ThreadCpu ReadThread(HANDLE h, DWORD tid)
{
    typedef LONG(NTAPI * QueryFn)(HANDLE, int, PVOID, ULONG, PULONG);
    static const QueryFn query =
        reinterpret_cast<QueryFn>(::GetProcAddress(::GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationThread"));
    ThreadCpu tc{tid, 0, 0};
    FILETIME c, e, k, u;
    if (::GetThreadTimes(h, &c, &e, &k, &u)) {
        tc.cpu = (((ULONGLONG)k.dwHighDateTime << 32) | k.dwLowDateTime) + (((ULONGLONG)u.dwHighDateTime << 32) | u.dwLowDateTime);
    }
    PVOID s = nullptr;
    if (query && query(h, 9 /* ThreadQuerySetWin32StartAddress */, &s, sizeof(s), nullptr) >= 0)
        tc.start = reinterpret_cast<std::uintptr_t>(s);
    return tc;
}

// 本进程所有线程。先用系统快照；快照拿不到或一条都打不开（游戏里就是这样，原因记在 why 里）时，
// 改用 NtGetNextThread 一条条往下取。完整查询权限要不到就降成受限的（只是读不到起始地址）
std::vector<ThreadCpu> SnapshotThreads(std::string* why = nullptr)
{
    std::vector<ThreadCpu> r;
    char note[200];
    const DWORD pid = ::GetCurrentProcessId();
    int seen = 0;
    DWORD snapErr = 0, openErr = 0;
    const HANDLE snap = ::CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        snapErr = ::GetLastError();
    } else {
        THREADENTRY32 te{};
        te.dwSize = sizeof(te);
        for (BOOL ok = ::Thread32First(snap, &te); ok; ok = ::Thread32Next(snap, &te)) {
            if (te.th32OwnerProcessID != pid) continue;
            ++seen;
            HANDLE h = ::OpenThread(THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
            if (!h) h = ::OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, te.th32ThreadID);
            if (!h) { openErr = ::GetLastError(); continue; }
            r.push_back(ReadThread(h, te.th32ThreadID));
            ::CloseHandle(h);
        }
        ::CloseHandle(snap);
    }
    if (!r.empty()) return r;
    std::snprintf(note, sizeof(note), Tr("线程快照失败（err=%lu，本进程 %d 条，OpenThread err=%lu）"), (unsigned long)snapErr, seen, (unsigned long)openErr);

    typedef LONG(NTAPI * NextFn)(HANDLE, HANDLE, ACCESS_MASK, ULONG, ULONG, PHANDLE);
    static const NextFn next = reinterpret_cast<NextFn>(::GetProcAddress(::GetModuleHandleW(L"ntdll.dll"), "NtGetNextThread"));
    LONG st = 0;
    if (next) {
        for (ACCESS_MASK access : {(ACCESS_MASK)THREAD_QUERY_INFORMATION, (ACCESS_MASK)THREAD_QUERY_LIMITED_INFORMATION}) {
            HANDLE cur = nullptr;
            for (int guard = 0; guard < 4096; ++guard) {
                HANDLE nx = nullptr;
                st = next(::GetCurrentProcess(), cur, access, 0, 0, &nx);
                if (cur) ::CloseHandle(cur);
                cur = nullptr;
                if (st < 0 || !nx) break;
                r.push_back(ReadThread(nx, ::GetThreadId(nx)));
                cur = nx;
            }
            if (cur) ::CloseHandle(cur);
            if (!r.empty()) break;
        }
    }
    if (why) {
        char more[160];
        std::snprintf(more, sizeof(more), Tr("，改用 NtGetNextThread，获取 %zu 条（状态 0x%08lx）"), r.size(), (unsigned long)st);
        *why = std::string(note) + more;
    }
    return r;
}

// 地址落在哪个模块里：模块名+偏移
std::string WhereIs(std::uintptr_t a)
{
    char buf[160];
    HMODULE m = nullptr;
    if (a && ::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                  reinterpret_cast<LPCWSTR>(a), &m) && m) {
        wchar_t path[MAX_PATH] = {};
        ::GetModuleFileNameW(m, path, MAX_PATH);
        const wchar_t* base = std::wcsrchr(path, L'\\');
        char name[96] = "?";
        ::WideCharToMultiByte(CP_UTF8, 0, base ? base + 1 : path, -1, name, sizeof(name), nullptr, nullptr);
        std::snprintf(buf, sizeof(buf), "%s+0x%llx", name, (unsigned long long)(a - reinterpret_cast<std::uintptr_t>(m)));
    } else {
        std::snprintf(buf, sizeof(buf), "0x%llx", (unsigned long long)a);
    }
    return buf;
}

// 读盘完之后等 5 秒（让加载的余波过去），再量 10 秒。中途又读盘 / 又重开，这一轮就作废。
// 在任务里的话之后每分钟再量一次：音效是打到一半时丢的，只看开局那一次看不出中途发生了什么
int g_profPhase = 0;   // 0 没在量  1 等着拍第一张  2 等着拍第二张
ULONGLONG g_profAt = 0;
std::vector<ThreadCpu> g_profA;

void ThreadProfileStart()
{
    g_profPhase = 1;
    g_profAt = ::GetTickCount64() + 5000;
}

void ThreadProfileTick(bool loading)
{
    if (!g_profPhase) return;
    if (loading || g.restart != 0) { g_profPhase = 0; return; }
    const ULONGLONG now = ::GetTickCount64();
    if (now < g_profAt) return;
    if (g_profPhase == 1) {
        g_profA = SnapshotThreads();
        g_profPhase = 2;
        g_profAt = now + 10000;
        return;
    }
    g_profPhase = 0;
    std::string why;
    const std::vector<ThreadCpu> b = SnapshotThreads(&why);
    static bool s_whyLogged = false;
    if (!why.empty() && !s_whyLogged) {   // 系统快照那条路不通：原因只记一次
        s_whyLogged = true;
        Log("线程：%s", why.c_str());
    }
    struct Row { ULONGLONG ms; std::uintptr_t start; };
    std::vector<Row> rows;
    ULONGLONG total = 0;
    for (const ThreadCpu& tb : b) {
        for (const ThreadCpu& ta : g_profA) {
            if (ta.tid != tb.tid || tb.cpu < ta.cpu) continue;
            const ULONGLONG ms = (tb.cpu - ta.cpu) / 10000;
            total += ms;
            if (ms) rows.push_back({ms, tb.start});
            break;
        }
    }
    std::sort(rows.begin(), rows.end(), [](const Row& x, const Row& y) { return x.ms > y.ms; });
    std::string top;
    for (std::size_t i = 0; i < rows.size() && i < 8; ++i) {
        char one[200];
        std::snprintf(one, sizeof(one), "%s%s %llums", i ? Tr("、") : "", WhereIs(rows[i].start).c_str(), (unsigned long long)rows[i].ms);
        top += one;
    }
    const std::uintptr_t q = P(pQuest);
    const int scene = q ? (int)Rd<std::uint32_t>(q + 0x38) : -1;
    PROCESS_MEMORY_COUNTERS_EX pm{};
    pm.cb = sizeof(pm);
    if (!::K32GetProcessMemoryInfo(::GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pm), sizeof(pm)))
        pm.PrivateUsage = 0;
    DWORD handles = 0;
    ::GetProcessHandleCount(::GetCurrentProcess(), &handles);
    const unsigned long long sinceLoad = g_loadDoneAt ? (now - g_loadDoneAt) / 1000 : 0;
    Log("线程：读盘后 %llu~%llu 秒，%zu 条线程共用 CPU %llu ms；场景 %d，已重开 %d 次，内存 %llu MB，句柄 %lu；占用最高：%s",
        sinceLoad >= 10 ? sinceLoad - 10 : 0, sinceLoad, b.size(), (unsigned long long)total, scene, g_restartCount,
        (unsigned long long)(pm.PrivateUsage >> 20), handles, top.c_str());
    if (scene == 2) {   // 任务里：50 秒后再量 10 秒
        g_profPhase = 1;
        g_profAt = now + 50000;
    }
}

// ---------------------------------------------------------------------------
//  诊断：查「打王冰上不了冰异常」（玩家被冰咒龙打中不进冰属性异常）
//
//  读源码能想到的、插件可能沾上的原因：
//  1. 衣装修复（黑龙开局脱衣装，原版 CT 就有，一直开着）：游戏那个衣装函数只要 rsi==0 就整个跳过。
//     这个函数不只在黑龙开局用；重开时也会被调（日志里每局跳过 4~6 次）。如果它在 rsi==0 时负责
//     收掉衣装或衣装的效果（耐冰衣装就是免冰异常的），跳过之后效果可能一直留着
//     → MantleTick：每次被调都记谁调的、rsi、跳没跳过；配置 MantleFix=0 可以关掉修复做对照
//  2. 直接重开不回据点、快速重置跳过收尾：上一把身上的状态（衣装效果、临时的耐性）没被复位，带进下一把
//     → 「重开时」那一行已经记了；对照：改「重置后回据点再接」
//  3. 插件写进去的东西：换上的装备套装带冰耐性 / 异常状态耐性；猫饭的属性耐性
//     → LogQuestEntry：每次读盘完记任务、地图、插件最近换的套装、游戏里的猫饭
// ---------------------------------------------------------------------------
// 重开借用的调用点：一共见过几次、正常条件几次、用了几次备用条件；接任务的调用点被调了几次
void LogSiteDiag(const char* when)
{
    const ULONGLONG exactAt = g_siteExactAt;
    const std::uintptr_t q = P(pQuest);
    Log("触发点（%s）：命中 %lld 次，正常条件 %lld 次，备用条件 %lld 次，最近 rax %llx rbx %llx，正常条件%s；"
        "接任务点 %lld 次；场景 %d，柜台 %d", when, (long long)g_siteAx, (long long)g_siteExact, (long long)g_siteFallback,
        (unsigned long long)g_siteLastRax, (unsigned long long)g_siteLastRbx,
        exactAt ? (Tr("距上次 ") + std::to_string((::GetTickCount64() - exactAt) / 1000) + Tr(" 秒")).c_str() : Tr("从未出现"),
        (long long)g_questSite, q ? (int)Rd<std::uint32_t>(q + 0x38) : -1, q ? (int)Rd<std::uint32_t>(q + 0x54) : -1);
}

void SiteTick()
{
    static LONG64 seen = 0;
    const LONG64 fb = g_siteFallback;
    if (fb == seen) return;
    seen = fb;
    LogSiteDiag(Tr("启用备用条件"));
}

void MantleTick()
{
    static LONG64 seenCalls = 0, seenSkips = 0;
    static int logs = 0;
    const LONG64 calls = g_mantleCalls, skips = g_mantleSkips;
    if (calls == seenCalls || logs >= 500) return;
    ++logs;
    const std::uint64_t rsi = g_mantleRsi;
    const std::uintptr_t q = P(pQuest);
    Log("衣装：调用 %lld 次（新增 %lld，跳过 %lld），调用方 %s，对象 %llx，rsi %llx，%s；场景 %d，重开步骤 %d",
        (long long)calls, (long long)(calls - seenCalls), (long long)(skips - seenSkips), WhereIs(g_mantleCaller).c_str(),
        (unsigned long long)g_mantleObj, (unsigned long long)rsi,
        !g_mantleFixOn ? Tr("已执行（修复关）") : (rsi ? Tr("已执行") : Tr("已跳过")), q ? (int)Rd<std::uint32_t>(q + 0x38) : -1,
        (int)g.restart);
    seenCalls = calls;
    seenSkips = skips;
}

bool ReadMeal(int* v);   // 定义在下面猫饭那段

// 重开套了道具套装的，进任务后核对一次：套装里的道具在不在道具袋里
//（道具箱里不够时数量会少，不算错；两边都是每格 10 字节，+0 道具、+4 数量）
void LogItemCheck()
{
    const int st = g_itemCheck;
    g_itemCheck = 0;
    const std::uintptr_t slot = SaveSlot();
    if (st < 1 || !slot) return;
    const std::uintptr_t want = slot + std::uintptr_t(st) * 0x768, bag = slot + 0x38088;
    if (!Readable(want, 24 * 0x10) || !Readable(bag, 24 * 0x10)) return;
    int kinds = 0, found = 0, full = 0;
    for (int i = 0; i < 24; ++i) {
        const auto id = Rd<std::uint32_t>(want + i * 0x10), num = Rd<std::uint32_t>(want + i * 0x10 + 4);
        if (id == 0) continue;
        ++kinds;
        for (int j = 0; j < 24; ++j) {
            if (Rd<std::uint32_t>(bag + j * 0x10) != id) continue;
            ++found;
            if (Rd<std::uint32_t>(bag + j * 0x10 + 4) == num) ++full;
            break;
        }
    }
    Log("道具套装：进入任务后核对，套装共 %d 种道具，道具袋中有 %d 种，数量一致 %d 种", kinds, found, full);
}

void LogQuestEntry()
{
    const std::uintptr_t q = P(pQuest);
    const std::uintptr_t ui = Ui();
    const std::uintptr_t last = ui ? P(ui + 0x3B8) : 0;
    const int scene = q ? (int)Rd<std::uint32_t>(q + 0x38) : -1;
    const int stage = q ? (int)Rd<std::uint32_t>(q + 0x291B0) : -1;
    const long long qid = (last && Readable(last + 0x2B94, 4)) ? (long long)Rd<std::uint32_t>(last + 0x2B94) : -1;
    int m[8] = {};
    char meal[320];
    std::snprintf(meal, sizeof(meal), "%s", Tr("读取失败"));
    if (ReadMeal(m))
        std::snprintf(meal, sizeof(meal), Tr("体力%d 耐力%d 攻击%d 防御%d 耐性%d 技能 %s/%s/%s"), m[0], m[1], m[2], m[3], m[4],
                      gamedata::FoodSkillNameOf(m[5]), gamedata::FoodSkillNameOf(m[6]), gamedata::FoodSkillNameOf(m[7]));
    Log("进入场景：场景 %d，任务 %lld，地图 %d，装备套装 %d，道具套装 %d，猫饭 %s，衣装修复%s", scene, qid,
        stage, g_lastEquipSet, g_lastItemSet, meal, g_mantleFixOn ? Tr("开") : Tr("关"));
    if (scene == 2) LogItemCheck();
}

int RestartFood(const Config& cfg);   // 重开时吃什么，见下面

void ApplyOptions(const Config& cfg)
{
    g.optReset = cfg.reset ? 1 : 0;
    g.optAcceptOnly = cfg.acceptOnly ? 1 : 0;
    g.optWyvern = cfg.wyvern ? 1 : 0;
    // 任务、猫饭按主页上显示的来：当前全套里指定了就用全套的，没指定用全局的。面板里每改一下都会走到这里，
    // 只按全局的写，刚排进去的全套猫饭、任务就被冲掉了（比如只接任务模式下，等出发时改了个开关）
    const LoadoutSet* s = cfg.activeSet.empty() ? nullptr : cfg.FindSet(cfg.activeSet);
    g.questId = (std::uint32_t)cfg.questId;   // 0 = 用上一次的任务（QuestLoad 里会去读）
    if (s && s->quest > 100 && s->quest <= 67809) g.questId = (std::uint32_t)s->quest;   // 和 QuestLoad 认的范围一致
    g.food = RestartFood(cfg);
}

// ---------------------------------------------------------------------------
//  套装名字 → 编号
//
//  装备套装：每格 0x2B0，第 n 格的武器字段在 存档+10CCF4+(n-1)*2B0（CT 用它判空）。
//  名字字段的位置 CT 没用到，先按「256 字节名字紧挨在武器字段前面」找，
//  找不到再在整张表里搜一遍，把实际位置写进日志 —— 第一次实机跑完就能定下来。
// ---------------------------------------------------------------------------
namespace {
bool IsNumber(const std::string& s, int& v)
{
    if (s.empty()) return false;
    for (char ch : s) if (ch < '0' || ch > '9') return false;
    v = std::atoi(s.c_str());
    return true;
}

// 在 [lo, hi) 里找以 \0 结尾、前面是 \0（或刚好在 4 字节边界）的 name
std::uintptr_t FindName(std::uintptr_t lo, std::uintptr_t hi, const std::string& name)
{
    if (!Readable(lo, hi - lo)) return 0;
    const char* p = reinterpret_cast<const char*>(lo);
    const std::size_t n = name.size();
    for (std::uintptr_t a = lo; a + n + 1 <= hi; ++a) {
        const char* q = reinterpret_cast<const char*>(a);
        if (q[0] != name[0] || std::memcmp(q, name.data(), n) != 0 || q[n] != '\0') continue;
        if (a == lo || q[-1] == '\0') return a;
    }
    (void)p;
    return 0;
}
} // namespace

namespace {
// 游戏里的名字和存的名字是不是同一个。存的名字读配置时去掉了首尾空格，游戏里起名带了空格的也要认
bool SameName(const char* game, const std::string& s)
{
    std::size_t n = ::strnlen(game, 0x100);
    if (n == s.size() && std::memcmp(game, s.data(), n) == 0) return true;
    std::size_t b = 0;
    while (b < n && (game[b] == ' ' || game[b] == '\t')) ++b;
    while (n > b && (game[n - 1] == ' ' || game[n - 1] == '\t')) --n;
    return n - b == s.size() && std::memcmp(game + b, s.data(), n - b) == 0;
}
} // namespace

int ResolveEquip(const std::string& s)
{
    int v = 0;
    if (IsNumber(s, v)) return (v >= 1 && v <= 224) ? v : 0;
    const std::uintptr_t slot = SaveSlot();
    if (!slot || s.empty()) return 0;
    const std::uintptr_t w0 = slot + 0x10CCF4;
    for (int n = 1; n <= 224; ++n) {
        const std::uintptr_t w = w0 + std::uintptr_t(n - 1) * 0x2B0;
        const char* name = reinterpret_cast<const char*>(w - 0x100);
        if (Readable(w - 0x100, 0x100) && SameName(name, s)) {
            Log("装备套装「%s」：第 %d 格", s.c_str(), n);
            return n;
        }
    }
    const std::uintptr_t a = FindName(w0 - 0x2B0, w0 + 224 * 0x2B0, s);
    if (a) {
        const long long off = (long long)a - (long long)w0;
        Log("装备套装「%s」：位置不匹配，偏移 %+lld（第 %lld 格 %+lld）", s.c_str(),
            off, off / 0x2B0 + 1, off % 0x2B0);
    } else {
        Log("装备套装「%s」：未找到", s.c_str());
    }
    return 0;
}

// ---------------------------------------------------------------------------
//  道具套装有两套编号（实机确认）：
//    存放格 s（1..80）：数据在存档里的位置。名字在 存档 + s*768 - 28，
//                       CT 的「是否有效」字段在 存档 + s*768 + 278。
//    显示编号 d（1..80）：游戏列表里看到的顺序，玩家排过序就和存放格不一样。
//                       套用命令要的是显示编号。
//  两者由 存档+37FF8 的 80 字节表连起来：表[d-1] = s-1。
//  老 IN-Q 把按名字查到的存放格直接当显示编号用，排过序的人就会套错（用户实测：
//  选「米拉2」（存放 5 / 显示 20）结果套上了显示第 5 号「重弩」）。
// ---------------------------------------------------------------------------
std::uintptr_t ItemNameAt(std::uintptr_t slot, int s) { return slot + std::uintptr_t(s) * 0x768 - 0x28; }
constexpr std::uintptr_t kItemOrder = 0x37FF8;

// 读顺序表；不是 0..79 的排列就当没排过序（显示编号 = 存放格）
bool ItemOrder(std::uintptr_t slot, std::uint8_t order[80])
{
    for (int j = 0; j < 80; ++j) order[j] = (std::uint8_t)j;   // 读不到时也是一张能用的表
    if (!Readable(slot + kItemOrder, 80)) return false;
    std::memcpy(order, reinterpret_cast<const void*>(slot + kItemOrder), 80);
    bool seen[80] = {};
    for (int i = 0; i < 80; ++i) {
        if (order[i] >= 80 || seen[order[i]]) {
            for (int j = 0; j < 80; ++j) order[j] = (std::uint8_t)j;
            Log("道具套装：顺序表无效，按默认顺序");
            return false;
        }
        seen[order[i]] = true;
    }
    return true;
}

int ItemStoreOfDisplay(std::uintptr_t slot, int d)
{
    std::uint8_t order[80];
    ItemOrder(slot, order);
    return (d >= 1 && d <= 80) ? order[d - 1] + 1 : 0;
}

// 返回显示编号（套用命令要的就是它）。数字按游戏里看到的编号理解；名字先找存放格再换算。
int ResolveItem(const std::string& s)
{
    int v = 0;
    if (IsNumber(s, v)) return (v >= 1 && v <= 80) ? v : 0;
    const std::uintptr_t slot = SaveSlot();
    if (!slot || s.empty()) return 0;
    std::uint8_t order[80];
    ItemOrder(slot, order);
    for (int st = 1; st <= 80; ++st) {
        const std::uintptr_t a = ItemNameAt(slot, st);
        if (!Readable(a, 0x100) || !SameName(reinterpret_cast<const char*>(a), s)) continue;
        for (int d = 1; d <= 80; ++d) {
            if (order[d - 1] + 1 == st) {
                Log("道具套装「%s」：存放第 %d 格，显示第 %d 号", s.c_str(), st, d);
                return d;
            }
        }
    }
    Log("道具套装「%s」：未找到", s.c_str());
    return 0;
}

// ---------------------------------------------------------------------------
//  快捷键
// ---------------------------------------------------------------------------
namespace {
int g_pendingSetItem = 0;
bool g_pendingLink = false;
bool g_hasPendingLink = false;
int g_savedRadial = -1;   // CT 的 wassetting：套道具前「联动快捷栏」原来的值
MealControl g_meals;      // 什么时候往游戏里写哪份猫饭（见 foodgate.h）
int g_mealRaw[8] = {};    // 上一拍游戏里的那 8 个数（有变化才写日志）
bool g_mealRawOk = false;
int g_mealLogs = 0;
constexpr ULONGLONG kStuckMs = 12000;   // 重开流程在一步上停这么久（不算读盘）就当卡住了

// 诊断：重开后 30 秒里，任务状态和钩子事件有变化就写日志
constexpr ULONGLONG kTraceMs = 30000;
ULONGLONG g_traceUntil = 0;
struct TraceSeen {
    std::uint32_t st = ~0u, ui = ~0u, load = ~0u;
    std::int32_t restart = -1;
    LONG64 mantleCalls = -1, mantleSkips = -1;
} g_tseen;

void TraceTick()
{
    if (::GetTickCount64() >= g_traceUntil) return;
    const std::uintptr_t q = P(pQuest);
    const std::uintptr_t ui = Ui();
    const std::uintptr_t load = ui ? P(ui + 0x20) : 0;
    TraceSeen n = g_tseen;
    n.st = q ? Rd<std::uint32_t>(q + 0x38) : ~0u;
    n.ui = q ? Rd<std::uint32_t>(q + 0x54) : ~0u;
    n.load = load ? Rd<std::uint32_t>(load + 0x1D04) : ~0u;
    n.restart = g.restart;
    if (n.st != g_tseen.st || n.ui != g_tseen.ui || n.load != g_tseen.load || n.restart != g_tseen.restart)
        Log("状态：场景 %d，柜台 %d，读盘 %d，重开步骤 %d", (int)n.st, (int)n.ui, (int)n.load, n.restart);
    if (LONG v = ::InterlockedExchange(&g_evEquip, 0)) Log("游戏：换装备套装 %ld 次", v);
    if (LONG v = ::InterlockedExchange(&g_evReset, 0)) Log("游戏：重置 %ld 次（菜单光标在第 %ld 项）", v, g_resetCursor);
    if (LONG v = ::InterlockedExchange(&g_evAccept, 0)) Log("游戏：接任务 %ld 次", v);
    if (LONG v = ::InterlockedExchange(&g_evDepart, 0)) Log("游戏：出发 %ld 次", v);
    g_tseen = n;
}
}

// 把一套全套里的装备/道具/猫饭排进待办。装备由 ApplyResetAndEquip 钩子在游戏线程里换，
// 道具由 Tick 发 UI 命令（重开的话等旧任务退完，见 itemgate.h），猫饭在下次读盘时写。任务不在这里定：重开时 ApplyOptions 按当前全套定
//（原地换上的是别的全套时，它的任务不该留到下一次重开）
void QueueSet(const LoadoutSet& s)
{
    const int e = ResolveEquip(s.equip);
    const int it = ResolveItem(s.item);
    if (!s.equip.empty() && !e) Say(Str::ChatNoEquip, s.equip);
    if (!s.item.empty() && !it) Say(Str::ChatNoItem, s.item);
    if (e) g.equipLoadout = e;
    if (it) { g_pendingSetItem = it; g_pendingLink = s.linkRadial; g_hasPendingLink = true; }
    if (s.food) g.food = s.food;
}

// 游戏里本机玩家的猫饭（8 个数）在哪：名册里他那一格（见 foodgate.h 的 Roster）。找不到返回 0。
// 暂时不在册（正在重新登记）时，上次那一格还空着就先用它
std::atomic<int> g_mealSlot{3};   // 上次在第几格；没找到过时是 CT 写死的第 3 格
std::uintptr_t MealAddr()
{
    const std::uintptr_t pf = P(pFood);
    if (!pf || !Readable(pf, Roster::kBytes)) return 0;
    const auto* r = reinterpret_cast<const std::uint8_t*>(pf);
    const int i = Roster::LocalSlot(r);
    if (i >= 0) g_mealSlot = i;
    else if (Roster::Used(r, g_mealSlot)) return 0;
    return pf + Roster::MealOffset(g_mealSlot);
}

bool ReadMeal(int* v)
{
    const std::uintptr_t a = MealAddr();
    if (!a || !Readable(a, 8 * 4)) return false;
    for (int i = 0; i < 8; ++i) v[i] = Rd<std::int32_t>(a + i * 4);
    return true;
}
bool WriteMeal(const int* v)
{
    const std::uintptr_t a = MealAddr();
    if (!a) return false;
    for (int i = 0; i < 8; ++i) Wr<std::int32_t>(a + i * 4, (std::int32_t)v[i]);
    return true;
}

// 预设的 8 个数。没有这个编号返回 false
bool PresetMeal(const Config& cfg, int id, int* v)
{
    auto it = cfg.foods.find(id);
    if (it == cfg.foods.end()) return false;
    const FoodPreset& f = it->second;
    const int p[8] = {f.hp, f.stamina, f.attack, f.defense, f.elemRes, f.skill[0], f.skill[1], f.skill[2]};
    std::copy(p, p + 8, v);
    return true;
}

// 把猫饭结构原地写成预设。成功返回 true。
bool WriteFood(const Config& cfg, int id)
{
    int v[8];
    if (!PresetMeal(cfg, id, v) || !WriteMeal(v)) return false;
    g_meals.turn.Placed(v);
    return true;
}

// 重开时吃什么：套装里指定了用套装的；没指定用猫饭页「应用」的，但应用之后又自己吃过，就写回自己吃的
int RestartFood(const Config& cfg)
{
    const LoadoutSet* s = cfg.activeSet.empty() ? nullptr : cfg.FindSet(cfg.activeSet);
    if (s && s->food) return s->food;
    return cfg.food > 0 && g_meals.turn.manual ? kFoodMine : cfg.food;
}

void FoodApplied(const Config& cfg)
{
    g_meals.Apply(g.restart);
    Log("猫饭：已应用 %d 号", cfg.food);
}

// ---- 读盘时写猫饭的快线 ----
// 游戏在读盘中途会把这块清掉一次（日志里每次都看到）。只靠 0.1 秒一拍去写，清掉到补上之间最长有 0.1 秒是空的；
// 斗技任务里饭的体力、耐力加成以前不生效，就是这段空档里游戏读走了空的（加了这条线之后游戏里试过，好了）。
// 所以 Tick 只定「这会儿该写什么」，另起一条线每 1 毫秒照着补一遍，发现被改掉了就写回去。
std::mutex g_fastMx;
bool g_fastOn = false;
int g_fastMeal[8] = {};
std::atomic<int> g_fastFixes{0};   // 被游戏改掉、补回去的次数（Tick 里写日志）

DWORD WINAPI FastMealThread(LPVOID)
{
    for (;;) {
        bool on;
        int v[8];
        {
            std::lock_guard<std::mutex> lk(g_fastMx);
            on = g_fastOn;
            std::copy(g_fastMeal, g_fastMeal + 8, v);
        }
        if (!on) { ::Sleep(20); continue; }
        int now[8];
        if (ReadMeal(now) && !std::equal(now, now + 8, v) && WriteMeal(v)) ++g_fastFixes;
        ::Sleep(1);
    }
}

// v = 这会儿该写的那份，nullptr = 不写
void SetFastMeal(const int* v)
{
    static bool started = false;
    {
        std::lock_guard<std::mutex> lk(g_fastMx);
        g_fastOn = v != nullptr;
        if (v) std::copy(v, v + 8, g_fastMeal);
    }
    if (v && !started) {
        started = true;
        if (HANDLE h = ::CreateThread(nullptr, 0, FastMealThread, nullptr, 0, nullptr)) ::CloseHandle(h);
    }
}

// 诊断：玩家的体力上限一变就写一行（看饭的加成进任务后有没有给上：没吃 150，体力 +50 的饭 200）。
// CT：[[exe+50EC7E8]+108]+7670 是血量那一块，+64 是当前体力，+60 是上限（游戏里对过）
void WatchVitals()
{
    static float lastHp = -1;
    static int logs = 0;
    const std::uintptr_t a = P(pPlayerA);
    const std::uintptr_t pl = a ? P(a + 0x108) : 0;
    const std::uintptr_t hc = pl ? P(pl + 0x7670) : 0;
    if (!hc || !Readable(hc + 0x60, 8)) return;
    const float maxHp = Rd<float>(hc + 0x60), hp = Rd<float>(hc + 0x64);
    if (!(maxHp > 0 && maxHp < 1000) || maxHp == lastHp || logs >= 300) return;
    ++logs;
    lastHp = maxHp;
    Log("玩家：体力上限 %.0f，当前 %.0f", maxHp, hp);
}

// 每拍看一眼游戏里的猫饭，读不到返回 false。游戏里的数一变就写一行日志，
// 好对着日志看游戏什么时候给、什么时候清（只记像猫饭的数，最多 300 行）
bool WatchMeal(bool loading, int* now)
{
    if (!ReadMeal(now)) return false;
    static int s_slot = -1;
    if (const int slot = g_mealSlot; slot != s_slot) {
        Log("猫饭：本机玩家在名册第 %d 格", slot);
        s_slot = slot;
    }
    const bool ok = MealMemory::Valid(now);
    if (!std::equal(now, now + 8, g_mealRaw) && (ok || g_mealRawOk) && g_mealLogs < 300) {
        ++g_mealLogs;
        Log("猫饭：体力%d 耐力%d 攻击%d 防御%d 耐性%d 技能 %d,%d,%d（%s，重开步骤 %d）", now[0], now[1], now[2],
            now[3], now[4], now[5], now[6], now[7], loading ? Tr("读盘中") : Tr("非读盘"), (int)g.restart);
    }
    std::copy(now, now + 8, g_mealRaw);
    g_mealRawOk = ok;
    return true;
}

// 这一拍的猫饭：该写什么由 MealControl 定（见 foodgate.h）
void MealTick(const Config& cfg, bool loading)
{
    int now[8], applied[8], preset[8];
    const bool seen = WatchMeal(loading, now);
    const std::uintptr_t q = P(pQuest);
    const bool atBase = q && Rd<std::uint32_t>(q + 0x38) == 1;
    const int food = g.food;
    const int* want = g_meals.Step(loading, g.restart, atBase, seen ? now : nullptr,
                                   PresetMeal(cfg, cfg.food, applied) ? applied : nullptr, food,
                                   PresetMeal(cfg, food, preset) ? preset : nullptr);
    if (g_meals.restore && WriteMeal(g_meals.restore)) Log("猫饭：读盘后位于据点，已恢复为读盘前的状态");
    if (g_meals.remembered) Log("猫饭：已记录当前猫饭");
    if (g_meals.ate) Log("猫饭：检测到游戏内用餐，以此为准");
    if (g_meals.wroteApplied) Log("猫饭：正常读盘，写入已应用的 %d 号", cfg.food);
    if (g_meals.keptOwn) Log("猫饭：正常读盘，保留现有猫饭，未写入 %d 号", cfg.food);
    if (want) WriteMeal(want);
    SetFastMeal(want);   // 两拍之间由快线盯着（见 FastMealThread）
    static int s_fixes = 0;
    const int fixes = g_fastFixes.load();
    if (fixes != s_fixes) {
        Log("猫饭：加载期间被清零 %d 次，已重写", fixes - s_fixes);
        s_fixes = fixes;
    }
}

// 面板里「原地换上」：不管选的什么任务，原地套用这一套的装备、道具、猫饭
void ApplySetInPlace(const Config& cfg, const std::string& name)
{
    if (!g_ready) { Say(Str::NotReady); return; }
    if (g.restart != 0) { Say(Str::ChatBusy); return; }
    const LoadoutSet* set = cfg.FindSet(name);
    if (!set) return;
    g_reqAt = ::GetTickCount64();
    QueueSet(*set);
    if (g.food > 0 && WriteFood(cfg, (int)g.food)) Log("猫饭：原地写入 %d 号", (int)g.food);
    g_meals.gate.Arm();   // 换完接着进任务：那次读盘也按这套的猫饭来
    Say(Str::ChatApplied, name);
}

void RequestRestart(const Config& cfg, bool resetOnly)
{
    if (!g_ready) { Say(Str::NotReady); return; }
    if (g.restart != 0) return;
    g_traceUntil = ::GetTickCount64() + kTraceMs;
    g_reqAt = ::GetTickCount64();
    ++g_restartCount;
    LogRestartMoment(resetOnly);
    g_tseen = TraceSeen();
    Log("重开：开始记录手柄与状态（%llu 秒）", (unsigned long long)(kTraceMs / 1000));
    if (resetOnly) {                       // 只重置回据点：不套全套
        g.resetOnly = 1;
        g.restart = 1;
        return;
    }
    ApplyOptions(cfg);   // 任务、猫饭先按当前设置定好（之前原地换上过别的全套的话，它的猫饭还留着）
    const LoadoutSet* set = cfg.activeSet.empty() ? nullptr : cfg.FindSet(cfg.activeSet);
    if (!cfg.activeSet.empty() && !set) Say(Str::ChatNoSet, cfg.activeSet);
    if (set) QueueSet(*set);
    if (cfg.EffectiveQuest() == kQuestNone) {   // 任务选「原地换装」：不重开
        // 不读盘，猫饭只能原地写（重开的话在进任务的读盘里写；重开不成就不动玩家自己吃的饭）
        if (g.food == kFoodMine && !set) g.food = cfg.food;   // 套装和任务都没有，按键只为这份猫饭：就换成它
        const bool food = g.food > 0 && WriteFood(cfg, (int)g.food);
        if (food) Log("猫饭：原地写入 %d 号", (int)g.food);
        g_meals.gate.Arm();   // 原地换装后接着进任务：那次读盘也按插件的猫饭来
        if (set) Say(Str::ChatApplied, set->name);
        else if (food) Say(Str::ChatAppliedFood, cfg.FoodName((int)g.food));
        else Say(Str::ChatNothing);
        return;
    }
    if (g.food == kFoodCurrent && !g_meals.memory.has) Log("猫饭：当前猫饭未记录，跳过写入");
    g_meals.gate.Arm();
    if (g_pendingSetItem > 0) g_itemGate.Arm();
    g.restart = 1;
}

std::vector<NamedLoadout> ListEquipLoadouts()
{
    std::vector<NamedLoadout> r;
    const std::uintptr_t slot = SaveSlot();
    if (!slot) return r;
    for (int n = 1; n <= 224; ++n) {
        const std::uintptr_t w = slot + 0x10CCF4 + std::uintptr_t(n - 1) * 0x2B0;
        if (!Readable(w - 0x100, 0x104) || Rd<std::uint32_t>(w) == 0xFFFFFFFF) continue;   // 空格子
        char name[0x101] = {};
        std::memcpy(name, reinterpret_cast<const void*>(w - 0x100), 0x100);
        r.push_back({n, std::string(name)});   // 没起名字的是空串：面板显示「装备套装 n」，选中时存编号
    }
    return r;
}

std::vector<NamedLoadout> ListItemLoadouts()
{
    std::vector<NamedLoadout> r;
    const std::uintptr_t slot = SaveSlot();
    if (!slot) return r;
    std::uint8_t order[80];
    ItemOrder(slot, order);
    for (int d = 1; d <= 80; ++d) {
        const int st = order[d - 1] + 1;
        if (Rd<std::uint32_t>(slot + std::uintptr_t(st) * 0x768 + 0x278) == 0) continue;   // 空套装
        const std::uintptr_t a = ItemNameAt(slot, st);
        char name[0x101] = {};
        if (Readable(a, 0x100)) std::memcpy(name, reinterpret_cast<const void*>(a), 0x100);
        r.push_back({d, std::string(name)});   // 同上，编号是显示编号
    }
    return r;
}

// ---------------------------------------------------------------------------
//  每 100ms（CT 的 Lua 定时器）
// ---------------------------------------------------------------------------
// 音效丢失的修复（见 earfix.h）：击杀镜头没放完就重开，「按角色算距离」的开关会一直停在关
void EarTick(bool loading)
{
    static earfix::Keeper s_ear;
    static int s_known = -1;
    if (s_known < 0) {
        s_known = earfix::Known() ? 1 : 0;
        Log(s_known ? Tr("音效：近身听声修复开启") : Tr("音效：近身听声开关的代码不匹配，修复未启用"));
    }
    if (!s_known) return;
    const int r = s_ear.Step(loading, ::GetTickCount64());
    if (r & earfix::Keeper::kRestored) Log("音效：近身听声停在关闭，读盘时已恢复");
    else if (r & earfix::Keeper::kTimeout) Log("音效：近身听声关闭超过 30 秒，已恢复");
    else if (r & earfix::Keeper::kChanged) Log("音效：近身听声 %d", s_ear.last);
}

void Tick(const Config& cfg)
{
    TraceTick();
    const std::uintptr_t uib = P(pUiBase);
    if (!uib) return;
    const std::uintptr_t pui = P(uib + 0x278);
    if (!pui) return;
    const std::uintptr_t pload = P(pui + 0x20);
    const std::uintptr_t piui = P(pui + 0x170);
    const std::uintptr_t slot = SaveSlot();

    // 为套道具临时改的「联动快捷栏」，套完改回去。只动 1 个字节：
    // CT 按 4 字节读写这个奇数偏移，会把后面 3 个字节一起覆盖成 0。
    if (g_savedRadial != -1 && slot && !ItemCmdQueued()) {   // 游戏还没执行完套装命令就先别改
        Log("道具套装：联动快捷栏还原为 %d（还原前 %d）", g_savedRadial, Rd<std::uint8_t>(slot + 0x140415));
        Wr<std::uint8_t>(slot + 0x140415, (std::uint8_t)g_savedRadial);
        g_savedRadial = -1;
    }

    // 钩子里攒下的提示（先处理：重开没成的话，这一拍的读盘就别再写猫饭了）
    // restart 先读、消息后取：CantQ 是先发消息再清 restart，读到「不是 1」时，它的消息这里一定取得到
    const int restartBefore = g.restart;
    const std::uint32_t m = (std::uint32_t)::InterlockedExchange(reinterpret_cast<volatile LONG*>(&g.message), 0);
    if (m) {
        if (m & kMsgDone) g_meals.gate.Disarm();
        if (m & kMsgEquip) Say(Str::ChatBadEquip);
        if (m & kMsgQuest) {
            Say(Str::ChatNoQuest);
            // 接不上任务就没有那次读盘：套装照样换了，猫饭也原地换上
            if (g.food > 0 && WriteFood(cfg, (int)g.food)) Log("猫饭：接任务失败，原地写入 %d 号", (int)g.food);
        }
        if (m & (kMsgQuest | kMsgCant | kMsgNoQuest)) g_meals.gate.Disarm();   // 重开没成：之后的读盘不归插件管
        if (m & kMsgCant) {
            Say(Str::ChatCant);
            g_pendingSetItem = 0;   // 道具是为这次重开排的：重开不了就别套
            g_itemGate.Cancel();
            g_hasPendingLink = false;
        }
        if (m & kMsgWindow) Say(Str::ChatWindow);
        if (m & kMsgNoQuest) Say(Str::ChatNotInQuest);
    }

    // 道具套装（通过 UI 命令让游戏自己套用）
    // 重开时等旧任务退完再套：早了会被游戏写回的道具袋盖掉（见 itemgate.h），也可能马上就是「现在不能重开」
    if (g_pendingSetItem > 0 && slot && piui && g_itemGate.MayApply(restartBefore != 0)) {
        const int n = g_pendingSetItem;                    // 显示编号（套用命令要它）
        g_pendingSetItem = 0;
        const int st = ItemStoreOfDisplay(slot, n);         // 数据真正在哪一格
        const std::uint32_t valid = st ? Rd<std::uint32_t>(slot + std::uintptr_t(st) * 0x768 + 0x278) : 0;
        if (valid != 0) {
            if (g_hasPendingLink) {
                g_savedRadial = Rd<std::uint8_t>(slot + 0x140415);
                Wr<std::uint8_t>(slot + 0x140415, g_pendingLink ? 1 : 2);
                g_hasPendingLink = false;
            }
            Wr<std::uint64_t>(uib + 0x4F60, kItemLoadoutCmd);
            Wr<std::uint64_t>(uib + 0x4F68, (std::uint64_t)(n - 1));
            Wr<std::uint64_t>(uib + 0x4F98, uib + 0x4F60);
            Wr<std::uint64_t>(uib + 0x4FA0, piui);
            Wr<std::uint64_t>(uib + 0x4FA8, uib + 0xF6B0);
            Wr<std::uint64_t>(uib + 0x4FB0, uib + 0x4FB8);
            Wr<std::uint64_t>(uib + 0x4FB8, piui);
            Wr<std::uint64_t>(uib + 0x4FC0, uib + 0x4FA0);
            Wr<std::uint64_t>(uib + 0x4FD0, piui);
            Wr<std::uint64_t>(uib + 0x4FD8, 1);
            Wr<std::uint64_t>(uib + 0x4FE0, kItemLoadoutCmd2);
            Wr<std::uint64_t>(uib + 0x5018, uib + 0x4FE0);
            Wr<std::uint64_t>(uib + 0x8F60, 1);
            g_lastItemSet = n;
            g_itemCheck = restartBefore != 0 ? st : 0;
            Log("道具套装：已套用第 %d 号（联动快捷栏 %d，原值 %d）", n, g_savedRadial == -1 ? -1 : (g_pendingLink ? 1 : 2),
                g_savedRadial);
            const std::uintptr_t q = P(pQuest);
            Log("道具套装：套用时重开步骤 %d，场景 %d", restartBefore, q ? (int)Rd<std::uint32_t>(q + 0x38) : -1);
        } else {
            Say(Str::ChatItemEmpty, n);
        }
        g_itemGate.Applied(valid != 0);
    }

    const bool loading = pload && Rd<std::uint32_t>(pload + 0x1D04) != 0;
    if (g_wasLoading && !loading) {
        LogUsage(Tr("读盘完"));
        LogQuestEntry();
        static bool s_siteLogged = false;
        if (!s_siteLogged) { s_siteLogged = true; LogSiteDiag(Tr("首次读盘")); }
        g_loadDoneAt = ::GetTickCount64();
        ThreadProfileStart();
    }
    g_wasLoading = loading;
    EarTick(loading);
    ThreadProfileTick(loading);
    MantleTick();
    SiteTick();
    MealTick(cfg, loading);
    WatchVitals();

    // 看门狗：重开流程卡在某一步太久（读盘不算）就复位。比如营地接任务时游戏弹「已超出当前人数」
    // 把接任务挡住了，状态机一直等下去，之后再按重开全被挡掉，只能退游戏
    {
        static int s_last = 0;
        static ULONGLONG s_since = 0;
        const ULONGLONG now = ::GetTickCount64();
        const int r = g.restart;
        if (r == 0 || loading || r != s_last) {
            s_last = r;
            s_since = now;
        } else if (now - s_since > kStuckMs) {
            Log("重开：步骤 %d 超时（%llu 秒），已复位", r, (unsigned long long)((now - s_since) / 1000));
            LogSiteDiag(Tr("重开卡住"));
            g.restart = 0;
            g.resetOnly = 0;
            g_meals.gate.Disarm();
            g_itemGate.Cancel();
            g_pendingSetItem = 0;
            g_hasPendingLink = false;
            Say(Str::ChatResetFail);
            s_last = 0;
            s_since = now;
        }
    }
}

} // namespace inq
