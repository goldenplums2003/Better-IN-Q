// 重开时道具套装留不留得住：在游戏的固定地址上搭一个假的任务状态机，把插件的真代码（inq.cpp）接上去跑。
//
// 假游戏照 15.23 反汇编出来的顺序做：
//   · 场景切到 2（进任务）时，把道具袋存一份（exe+1B6CE80）
//   · 「返回据点」离开任务：场景 2→5→6→7，场景 7 里先把那一份写回道具袋（exe+1B5B470），再切回场景 1（exe+1B66AE0）
//   · 界面命令队列每帧执行一次，执行完清零（exe+1AD9D20）；套道具套装时「联动快捷栏」是 0 会弹询问框
// 测试程序自己不能占 0x140000000，编译时要加 -Wl,--image-base,0x200000000
#include <windows.h>

static unsigned long long g_now = 100000;
unsigned long long __stdcall FakeTick() { return g_now; }
#define GetTickCount64 FakeTick
#ifndef INQ_CPP
#define INQ_CPP "../src/inq.cpp"
#endif
#include INQ_CPP
#undef GetTickCount64

#include <cstdio>
#include <memory>

static int g_fail = 0;
#define CHECK(cond, ...) do { const bool ok_ = (cond); std::printf(ok_ ? "  ok   " : "  FAIL "); std::printf(__VA_ARGS__); std::printf("\n"); if (!ok_) ++g_fail; } while (0)

namespace {
using game::EXE;

std::uint8_t* Buf(std::size_t n) { return static_cast<std::uint8_t*>(::VirtualAlloc(nullptr, n, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)); }
template <class T> T& At(std::uint8_t* p, std::size_t off) { return *reinterpret_cast<T*>(p + off); }
std::uint64_t U(const std::uint8_t* p) { return reinterpret_cast<std::uint64_t>(p); }

struct Game {
    std::uint8_t *uib = Buf(0x20000), *ui = Buf(0x1000), *load = Buf(0x3000), *piui = Buf(0x4000), *menuA = Buf(0x4000), *menuS = Buf(0x4000),
                 *board = Buf(0x4000), *counter = Buf(0x4000), *desk = Buf(0x4000), *quest = Buf(0x2B000), *save = Buf(0x1000),
                 *slot = Buf(0x26CC00), *plRef = Buf(0x1000), *player = Buf(0x10000), *hp = Buf(0x1000), *roster = Buf(0x10000),
                 *equipA = Buf(0x4000), *equipB = Buf(0x4000), *equipC = Buf(0x4000), *equip60 = Buf(0x8000), *equip470 = Buf(0x4000);
    int frame = 0, stepAt = 0, loadUntil = 0, applied = 0, dialogs = 0, quests = 0, equips = 0, lostCmd = 0;
    int slowQueueFrames = 0;                           // 模拟卡顿：命令队列晚几帧才执行
    int accepted = 0;
    int fade = 8;                                      // 离开任务的过场，实际日志里 0.1~0.2 秒
    bool counterHook = true;                           // 接任务的调用点在不在跑

    std::uint32_t& St() { return At<std::uint32_t>(quest, 0x38); }
    std::uint32_t& Desk() { return At<std::uint32_t>(quest, 0x54); }
    std::uint32_t& End() { return At<std::uint32_t>(quest, 0x58); }
    std::uint32_t& Load() { return At<std::uint32_t>(load, 0x1D04); }

    void SetPack(int s, std::uint32_t firstId, int kinds)   // 存放第 s 格的道具套装
    {
        const std::size_t o = std::size_t(s) * 0x768;
        for (int i = 0; i < 24; ++i) {
            At<std::uint32_t>(slot, o + i * 0x10) = i < kinds ? firstId + i : 0;
            At<std::uint32_t>(slot, o + i * 0x10 + 4) = i < kinds ? 10 : 0;
        }
        At<std::uint32_t>(slot, o + 0x278) = kinds ? 1 : 0;
    }
    void BagFrom(int s)
    {
        for (int i = 0; i < 24; ++i)
            for (int k = 0; k < 2; ++k) At<std::uint32_t>(slot, 0x38088 + i * 0x10 + k * 4) = At<std::uint32_t>(slot, std::size_t(s) * 0x768 + i * 0x10 + k * 4);
    }
    std::uint32_t BagId(int i = 0) { return At<std::uint32_t>(slot, 0x38088 + i * 0x10); }
    void Snapshot() { std::memcpy(snapAll, slot + 0x38080, sizeof(snapAll)); }
    void Restore() { std::memcpy(slot + 0x38080, snapAll, sizeof(snapAll)); }
    std::uint8_t snapAll[24 * 0x10] = {};
    std::uint32_t SnapId() { std::uint32_t v; std::memcpy(&v, snapAll + 8, 4); return v; }

    Game()
    {
        static std::uint8_t* s_map = static_cast<std::uint8_t*>(::VirtualAlloc(reinterpret_cast<void*>(EXE + 0x5000000), 0x220000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!s_map) { std::printf("占不到游戏的地址，编译时要加 -Wl,--image-base,0x200000000\n"); std::exit(2); }
        std::memset(s_map, 0, 0x220000);
        auto glob = [](std::uintptr_t a, std::uint8_t* p) { *reinterpret_cast<std::uint64_t*>(a) = U(p); };
        glob(game::pUiBase, uib);
        glob(game::pQuest, quest);
        glob(game::pSave, save);
        glob(game::pPlayerA, plRef);
        glob(game::pPlayerB, plRef);
        glob(game::pFood, roster);
        At<std::uint64_t>(plRef, 0x108) = U(player);
        At<std::uint64_t>(player, 0x7670) = U(hp);
        At<float>(hp, 0x64) = 150.0f;
        At<std::uint32_t>(player, 0x1138) = 3;   // 站稳了
        At<std::uint64_t>(save, 0xA8) = U(slot);
        At<std::uint64_t>(uib, 0x278) = U(ui);
        At<std::uint64_t>(ui, 0x20) = U(load);
        At<std::uint64_t>(ui, 0x170) = U(piui);
        At<std::uint64_t>(ui, 0xA8) = U(menuA) + 0xB0;
        At<std::uint64_t>(menuA, 0xB0 + 0x260) = U(menuS);
        At<std::uint32_t>(menuS, 0x1850 + 0x1D8) = 8;
        At<std::uint64_t>(ui, 0x3B8) = U(board);
        At<std::uint32_t>(board, 0x2B94) = 0xFFFFFFFF;
        At<std::uint64_t>(ui, 0x3C8) = U(counter);
        At<std::uint64_t>(ui, 0x310) = U(equipA);
        At<std::uint64_t>(equipA, 0x2960) = U(equipB);
        At<std::uint64_t>(equipA, 0x2958) = U(equipC);
        At<std::uint64_t>(ui, 0x60) = U(equip60) + 0x80;
        At<std::uint64_t>(equip60, 0x80 + 0x470) = U(equip470) + 0x5E0;
        for (int i = 0; i < 80; ++i) slot[0x37FF8 + i] = (std::uint8_t)i;
        SetPack(1, 100, 20);
        SetPack(2, 200, 18);
        for (int n = 0; n < 224; ++n) At<std::uint32_t>(slot, 0x10CCF4 + n * 0x2B0) = 0xFFFFFFFF;
        At<std::uint32_t>(slot, 0x10CCF4 + 2 * 0x2B0) = 5;   // 装备套装 3 有内容
        St() = 1;
        BagFrom(1);
    }

    // 正常出发：进任务，存一份道具
    void EnterQuest() { St() = 2; Desk() = 2; End() = 2; Snapshot(); }

    void Queue()   // exe+1AD9D20
    {
        if (At<std::uint64_t>(uib, 0x8F60) == 0) return;
        if (slowQueueFrames > 0) { --slowQueueFrames; return; }
        if (At<std::uint64_t>(uib, 0x4F60) == game::kItemLoadoutCmd && At<std::uint64_t>(uib, 0x4F98) == U(uib) + 0x4F60) {
            const int link = slot[0x140415];
            if (link == 0) ++dialogs;
            BagFrom(slot[0x37FF8 + At<std::uint64_t>(uib, 0x4F68)] + 1);
            ++applied;
        }
        At<std::uint64_t>(uib, 0x4F98) = 0;
        At<std::uint64_t>(uib, 0x8F60) = 0;
    }

    void BaseLoad() { St() = 1; Desk() = 0; Load() = 1; loadUntil = frame + 60; }

    void Quest()   // 任务状态机每帧
    {
        if (Load() && frame >= loadUntil) {
            Load() = 0;
            if (entering) { entering = false; ++quests; }
        }
        if (Load() && entering && frame == loadUntil - 20) { EnterQuest(); }   // 读盘途中切到场景 2
        if (frame < stepAt) return;
        const std::uint32_t s = St();
        if (s == 5 && End() == 6) { St() = 6; Desk() = 6; stepAt = frame + fade; }   // 等画面黑下来
        else if (s == 6) { St() = 7; stepAt = frame + 1; }
        else if (s == 7 && End() == 6) {
            Restore();
            if (inq::g.restart == 2) { St() = 1; Desk() = 0; inq::g.restart = 3; }   // BaseLoad2 的闸门：拦掉回据点的读盘
            else BaseLoad();
        }
        else if (s == 7) { St() = 8; stepAt = frame + 120; }                         // 完成任务：不写回，进结果画面
        else if (s == 8) BaseLoad();
        else if (s == 4 && At<float>(quest, 0x131A0) > 3600.0f) { At<float>(quest, 0x131A0) = 0; St() = 5; }   // 5 = 放演出，插件的钩子跳过它
    }
    bool entering = false;

    void Hooks()
    {
        hook::Ctx c{};
        c.rax = 0x1400071D0;
        c.rbx = 0x1000002A0;
        inq::OnApplyResetAndEquip(&c);
        if (c.rax == game::kVtEquipApply) ++equips;
        if (c.rax == game::kVtReset) { St() = 5; End() = 6; stepAt = frame + 1; }

        if (!counterHook) return;
        hook::Ctx d{};
        d.rcx = U(desk);
        inq::OnQuestLoad(&d);
        if (At<std::uint64_t>(desk, 0x2930) == game::kQuestAcceptCmd) {
            At<std::uint64_t>(desk, 0x2930) = 0;
            accepted = (int)At<std::uint32_t>(counter, 0x292C);
            Desk() = 1;
            At<std::uint32_t>(board, 0x28F0) = 3;
        }
        if (At<std::uint32_t>(board, 0x28F0) == 8) {   // 出发
            At<std::uint32_t>(board, 0x28F0) = 0;
            Load() = 1;
            loadUntil = frame + 100;
            entering = true;
        }
    }

    void Run(int frames, const Config& cfg)
    {
        for (int i = 0; i < frames; ++i) {
            ++frame;
            g_now += 16;
            Queue();
            Quest();
            Hooks();
            if (frame % 6 == 0) inq::Tick(cfg);   // 插件线程每 100 ms 一拍
        }
    }
};

Config MakeCfg()
{
    Config cfg;
    LoadoutSet s;
    s.name = "B";
    s.item = "2";
    s.equip = "3";
    s.linkRadial = true;
    s.quest = 66845;
    cfg.sets.push_back(s);
    cfg.activeSet = "B";
    return cfg;
}

std::unique_ptr<Game> New()
{
    inq::g = inq::State();
    inq::g_ready = true;
    inq::g_pendingSetItem = 0;
    inq::g_hasPendingLink = false;
    inq::g_savedRadial = -1;
#ifndef OLD_INQ
    inq::g_itemGate.Cancel();
    inq::g_itemCheck = 0;
#endif
    return std::make_unique<Game>();
}
}   // namespace

int main()
{
    ::SetConsoleOutputCP(65001);
    LogInit(L"out\\itemgate_test.log");
    const Config cfg = MakeCfg();

    std::printf("任务里按重开（直接重开）\n");
    {
        auto w = New();
        w->EnterQuest();
        w->Run(30, cfg);
        const int from = w->frame;
        inq::RequestRestart(cfg);
        int entered = 0;
        for (int i = 0; i < 400 && !w->quests; ++i) { w->Run(1, cfg); entered = w->frame - from; }
        w->Run(30, cfg);
        CHECK(w->quests == 1 && w->accepted == 66845 && w->St() == 2, "接上任务、进了新任务（%d 帧）", entered);
        CHECK(w->equips == 1, "装备套装换了一次");
        CHECK(w->BagId() == 200, "进新任务后道具袋是套装里的（第一格道具 %u，应为 200）", w->BagId());
        CHECK(w->SnapId() == 200, "进新任务时存的那一份也是套装里的（%u）", w->SnapId());
        CHECK(w->applied == 1 && w->dialogs == 0, "套装命令执行 %d 次，没弹「联动快捷栏」询问框（%d）", w->applied, w->dialogs);
        CHECK(w->slot[0x140415] == 0, "「联动快捷栏」改回原来的值");

        // 接着用掉一些道具、再换一份套装重开：第二次也要对
        Config cfg2 = cfg;
        cfg2.sets[0].item = "1";
        At<std::uint32_t>(w->slot, 0x38088) = 0;
        w->quests = 0;
        inq::RequestRestart(cfg2);
        w->Run(400, cfg2);
        CHECK(w->quests == 1 && w->BagId() == 100, "换一份套装再重开：道具袋 %u（应为 100）", w->BagId());
    }
    std::printf("据点里按重开\n");
    {
        auto w = New();
        w->Run(10, cfg);
        inq::RequestRestart(cfg);
        w->Run(400, cfg);
        CHECK(w->quests == 1 && w->BagId() == 200 && w->SnapId() == 200, "道具袋、存的那一份都是套装里的（%u / %u）", w->BagId(), w->SnapId());
        CHECK(w->applied == 1 && w->dialogs == 0 && w->slot[0x140415] == 0, "只套一次，联动快捷栏改回");
    }
    std::printf("重置后回据点再接 / 只接任务\n");
    for (int mode = 0; mode < 2; ++mode) {
        Config c2 = cfg;
        (mode ? c2.acceptOnly : c2.reset) = true;
        auto w = New();
        w->EnterQuest();
        inq::ApplyOptions(c2);
        w->Run(10, c2);
        inq::RequestRestart(c2);
        w->Run(500, c2);
        CHECK(w->accepted == 66845 && w->BagId() == 200, "%s：任务接上，道具袋是套装里的（%u）", mode ? "只接任务" : "回据点再接", w->BagId());
        CHECK((mode ? w->St() == 1 : w->St() == 2) && inq::g.restart == 0, "%s：最后停在场景 %u", mode ? "只接任务" : "回据点再接", w->St());
    }
    std::printf("过场长短 × 按键时刻\n");
    {
        int runs = 0, lost = 0, stuck = 0, slowest = 0;
        for (int fade = 1; fade <= 16; fade += 3)
            for (int phase = 0; phase < 6; ++phase) {
                auto w = New();
                w->fade = fade;
                w->EnterQuest();
                w->Run(6 + phase, cfg);
                const int from = w->frame;
                inq::RequestRestart(cfg);
                while (w->frame - from < 400 && !w->quests) w->Run(1, cfg);
                ++runs;
                stuck += w->quests != 1;
                lost += w->BagId() != 200 || w->SnapId() != 200;
                slowest = std::max(slowest, w->frame - from - fade);
            }
        CHECK(!lost && !stuck, "%d 种组合：%d 次道具没换上，%d 次没进任务（去掉过场最慢 %d 帧）", runs, lost, stuck, slowest);
    }
    std::printf("结算画面、讨伐完成的演出里按重开（只跳到结果，不接任务）\n");
    for (std::uint32_t from = 4; from <= 5; ++from) {
        auto w = New();
        w->EnterQuest();
        w->St() = from;
        w->Desk() = 3;
        w->End() = 4;
        w->Run(10, cfg);
        inq::RequestRestart(cfg);
        w->Run(30, cfg);
        CHECK(w->St() == 8 && w->applied == 1 && w->BagId() == 200, "场景 %u：和以前一样马上套上（%u）", from, w->BagId());
        w->Run(300, cfg);
        CHECK(w->St() == 1 && w->BagId() == 200 && w->quests == 0, "场景 %u：回到据点还在（%u）", from, w->BagId());
        w->SetPack(2, 300, 5);
        inq::RequestRestart(cfg);
        w->Run(400, cfg);
        CHECK(w->quests == 1 && w->BagId() == 300 && w->SnapId() == 300, "场景 %u：到据点再按一次，进任务（%u）", from, w->BagId());
    }
    std::printf("现在不能重开\n");
    {
        auto w = New();
        w->EnterQuest();
        w->Desk() = 3;
        w->Run(10, cfg);
        inq::RequestRestart(cfg);
        w->Run(200, cfg);
        CHECK(w->applied == 0 && w->BagId() == 100 && inq::g.restart == 0, "道具不动");
        w->Desk() = 2;
        inq::RequestRestart(cfg);
        w->Run(400, cfg);
        CHECK(w->quests == 1 && w->BagId() == 200, "之后再按照常（%u）", w->BagId());
    }
    std::printf("空的道具套装 / 没设道具套装\n");
    for (int none = 0; none < 2; ++none) {
        Config c2 = cfg;
        c2.sets[0].item = none ? "" : "7";
        auto w = New();
        w->EnterQuest();
        w->Run(10, c2);
        const int from = w->frame;
        inq::RequestRestart(c2);
        while (w->frame - from < 400 && !w->quests) w->Run(1, c2);
        CHECK(w->quests == 1 && w->applied == 0 && w->BagId() == 100, "%s：照常进任务（%d 帧），道具袋不变", none ? "没设" : "空的", w->frame - from);
    }
    std::printf("游戏卡顿，套装命令晚 20 帧才执行\n");
    {
        auto w = New();
        w->EnterQuest();
        w->Run(10, cfg);
        w->slowQueueFrames = 20;
        inq::RequestRestart(cfg);
        w->Run(500, cfg);
        CHECK(w->quests == 1 && w->BagId() == 200 && w->SnapId() == 200 && w->dialogs == 0, "等它执行完再接任务（%u / %u，询问框 %d）", w->BagId(), w->SnapId(), w->dialogs);
    }
    std::printf("套装命令一直不执行\n");
    {
        auto w = New();
        w->EnterQuest();
        w->Run(10, cfg);
        w->slowQueueFrames = 100000;
        inq::RequestRestart(cfg);
        w->Run(600, cfg);
        CHECK(w->quests == 1 && inq::g.restart == 0, "最多拦 1 秒，任务照样接上");
    }
    std::printf("接任务的调用点不来：12 秒后复位\n");
    {
        auto w = New();
        w->counterHook = false;
        w->Run(10, cfg);
        inq::RequestRestart(cfg);
        w->Run(1000, cfg);
        CHECK(inq::g.restart == 0 && w->applied == 0, "复位，道具不动");
        w->counterHook = true;
        inq::RequestRestart(cfg);
        w->Run(400, cfg);
        CHECK(w->quests == 1 && w->BagId() == 200, "之后再按照常（%u）", w->BagId());
    }
    std::printf("原地换上\n");
    {
        auto w = New();
        w->EnterQuest();
        w->Run(10, cfg);
        inq::ApplySetInPlace(cfg, "B");
        w->Run(20, cfg);
        CHECK(w->applied == 1 && w->BagId() == 200 && w->St() == 2 && w->quests == 0, "马上换上，不重开（%u）", w->BagId());
    }
    std::printf(g_fail ? "\n%d 项失败\n" : "\n全部通过\n", g_fail);
    return g_fail ? 1 : 0;
}
