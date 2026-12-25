// 配置文件和快捷键写法的解析测试
#include "../src/config.h"
#include "../src/foodgate.h"
#include "../src/input.h"

#include <windows.h>
#include <xinput.h>
#include <algorithm>
#include <cstdio>
#include <vector>

static int g_fail = 0;
#define CHECK(cond, ...) do { if (cond) std::printf("  ok   " __VA_ARGS__); \
    else { std::printf("  FAIL " __VA_ARGS__); ++g_fail; } std::printf("\n"); } while (0)

static std::wstring TempFile(const wchar_t* name)
{
    wchar_t dir[MAX_PATH];
    ::GetTempPathW(MAX_PATH, dir);
    return std::wstring(dir) + name;
}

// 假的按键状态：g_down 里的键算按着
static std::vector<int> g_down;
static short FakeKey(int vk)
{
    return std::find(g_down.begin(), g_down.end(), vk) != g_down.end() ? (short)0x8000 : 0;
}

static void WriteFile8(const std::wstring& p, const char* s)
{
    HANDLE h = ::CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD wr = 0;
    ::WriteFile(h, s, (DWORD)strlen(s), &wr, nullptr);
    ::CloseHandle(h);
}

int main()
{
    // ---- 默认配置：文件不存在时自动生成，生成的内容要能读回来 ----
    const std::wstring def = TempFile(L"binq_default_test.ini");
    ::DeleteFileW(def.c_str());
    Config c;
    std::string err;
    CHECK(LoadConfig(def, c, err), "不存在时生成默认配置并读入");
    CHECK(c.hkRestart == "LB+RB+LT+RT", "默认重开键 = %s", c.hkRestart.c_str());
    CHECK(c.hkPanel == "View+Menu | Insert", "默认面板键 = %s", c.hkPanel.c_str());
    CHECK(c.quickBlackout && c.questId == 0 && c.sets.empty(), "默认开关");
    ::DeleteFileW(def.c_str());

    // ---- 你的「米拉」配置（从 IN-Q 的 config.txt 搬过来的样子），带 BOM 和行内注释 ----
    const std::wstring p = TempFile(L"binq_cfg_test.ini");
    WriteFile8(p,
        "\xEF\xBB\xBF; 注释\r\n"
        "[General]\r\n"
        "QuestID=66845   ; 黑龙\r\n"
        "Reset=1\r\n"
        "AcceptOnly=0\r\n"
        "WyvernStart=1\r\n"
        "ActiveSet=米拉\r\n"
        "Food=1\r\n"
        "QuickBlackout=0\r\n"
        "MantleFix=0\r\n"             // 老版本的开关，现在一直开着：读到也不理
        "[Hotkeys]\r\n"
        "Restart=LB+RB+LT+RT | Ctrl+R\r\n"
        "ResetOnly=Ctrl+Shift+R\r\n"  // 老版本的快捷键，已经去掉：读到也不理
        "[Set.米拉]\r\n"
        "Equip=米拉\r\n"
        "Item=米拉2\r\n"
        "LinkRadial=1\r\n"
        "Food=1\r\n"
        "Quest=66845\r\n"
        "[Set.备用]\r\n"
        "Equip=12\r\n"
        "[Food.1]\r\n"
        "HP=5\r\n"
        "Stamina=2\r\n"
        "Attack=3\r\n"
        "Skills=32, 9 ,39\r\n");
    CHECK(LoadConfig(p, c, err), "读入示例配置");
    CHECK(c.questId == 66845 && c.reset && !c.acceptOnly && c.wyvern && !c.quickBlackout, "[General] 各项");
    CHECK(c.activeSet == "米拉" && c.food == 1, "ActiveSet / Food");
    CHECK(c.sets.size() == 2, "两套全套，实际 %zu", c.sets.size());
    const LoadoutSet* s = c.FindSet("米拉");
    CHECK(s && s->equip == "米拉" && s->item == "米拉2" && s->linkRadial && s->food == 1 && s->quest == 66845,
          "[Set.米拉] 各项");
    CHECK(c.FindSet("备用") && c.FindSet("备用")->equip == "12", "[Set.备用] Equip=12");
    CHECK(c.foods.count(1) == 1, "[Food.1] 存在");
    const FoodPreset& f = c.foods[1];
    CHECK(f.hp == 5 && f.stamina == 2 && f.attack == 3 && f.defense == 0 && f.elemRes == 0, "猫饭能力");
    CHECK(f.skill[0] == 32 && f.skill[1] == 9 && f.skill[2] == 39, "猫饭技能 %d,%d,%d", f.skill[0], f.skill[1], f.skill[2]);
    ::DeleteFileW(p.c_str());

    // ---- 随项目发的那份配置（装进游戏的就是它）----
    {
        wchar_t exe[MAX_PATH];
        ::GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring root(exe);
        root = root.substr(0, root.find_last_of(L"\\/"));          // out
        root = root.substr(0, root.find_last_of(L"\\/") + 1);      // 项目根
        Config r;
        CHECK(LoadConfig(root + L"config\\BetterINQ.ini", r, err), "读入 config/BetterINQ.ini");
        const LoadoutSet* m = r.FindSet("米拉");
        CHECK(r.questId == 66845 && r.activeSet == "米拉" && r.food == 1 && !r.reset && !r.acceptOnly, "General");
        CHECK(m && m->equip == "米拉" && m->item == "米拉2" && m->linkRadial && m->food == 1 && m->quest == 66845, "米拉套装");
        CHECK(r.foods.count(1) && r.foods[1].hp == 5 && r.foods[1].skill[0] == 32 && r.foods[1].skill[2] == 39, "猫饭 1");
        CHECK(r.hkRestart == "LB+RB+LT+RT" && ParseHotkey(r.hkRestart).alts.size() == 1, "重开键");
    }

    // ---- 存盘再读回来：面板改完会整份重写，不能丢东西 ----
    {
        Config a;
        a.questId = 66845; a.reset = true; a.acceptOnly = false; a.wyvern = true;
        a.activeSet = "米拉"; a.food = 2; a.quickBlackout = false; a.panelOpacity = 65;
        a.hkRestart = "LB+RB+LT+RT | Ctrl+R"; a.hkPanel = "View+Menu | Insert";
        LoadoutSet s1; s1.name = "米拉"; s1.equip = "米拉"; s1.item = "米拉2"; s1.linkRadial = true; s1.food = 2; s1.quest = 66845;
        LoadoutSet s2; s2.name = "空的";
        a.sets = {s1, s2};
        FoodPreset f; f.hp = 5; f.stamina = 2; f.attack = 3; f.defense = 1; f.elemRes = 2; f.skill[0] = 32; f.skill[1] = -1; f.skill[2] = 39;
        a.foods[2] = f;
        a.foods[7] = FoodPreset();
        const std::wstring rp = TempFile(L"binq_roundtrip.ini");
        CHECK(SaveConfig(rp, a), "存盘");
        Config b;
        CHECK(LoadConfig(rp, b, err), "读回来");
        CHECK(b.questId == 66845 && b.reset && !b.acceptOnly && b.wyvern && b.activeSet == "米拉" && b.food == 2 &&
              !b.quickBlackout && b.panelOpacity == 65, "[General] 一致");
        CHECK(b.hkRestart == a.hkRestart && b.hkPanel == a.hkPanel, "[Hotkeys] 一致");
        CHECK(b.sets.size() == 2 && b.sets[0].name == "米拉" && b.sets[0].equip == "米拉" && b.sets[0].item == "米拉2" &&
              b.sets[0].linkRadial && b.sets[0].food == 2 && b.sets[0].quest == 66845 &&
              b.sets[1].name == "空的" && b.sets[1].equip.empty(), "全套一致（含空套装）");
        CHECK(b.foods.size() == 2 && b.foods[2].hp == 5 && b.foods[2].defense == 1 && b.foods[2].elemRes == 2 &&
              b.foods[2].skill[0] == 32 && b.foods[2].skill[1] == -1 && b.foods[2].skill[2] == 39 &&
              b.foods.count(7), "猫饭一致（含 -1 技能）");
        Config c2;
        CHECK(SaveConfig(rp, b) && LoadConfig(rp, c2, err) && c2.sets.size() == 2 && c2.foods.size() == 2, "再存一遍还是一样");
        ::DeleteFileW(rp.c_str());
    }

    // ---- 快捷键写法 ----
    Hotkey h = ParseHotkey("LB+RB+LT+RT");
    CHECK(h.alts.size() == 1 && h.alts[0].pad == (XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER) &&
          h.alts[0].lt && h.alts[0].rt && h.alts[0].keys.empty(), "LB+RB+LT+RT");
    h = ParseHotkey("View+Menu | Insert");
    CHECK(h.alts.size() == 2 && h.alts[0].pad == (XINPUT_GAMEPAD_BACK | XINPUT_GAMEPAD_START) &&
          h.alts[1].keys.size() == 1 && h.alts[1].keys[0] == VK_INSERT, "View+Menu | Insert");
    h = ParseHotkey("Ctrl+A");
    CHECK(h.alts.size() == 1 && h.alts[0].pad == 0 && h.alts[0].keys.size() == 2 &&
          h.alts[0].keys[0] == VK_CONTROL && h.alts[0].keys[1] == 'A', "Ctrl+A 里的 A 是键盘字母");
    h = ParseHotkey("A+B");
    CHECK(h.alts.size() == 1 && h.alts[0].pad == (XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B), "A+B 是手柄键");
    h = ParseHotkey("Share+Options");
    CHECK(h.alts.size() == 1 && h.alts[0].pad == (XINPUT_GAMEPAD_BACK | XINPUT_GAMEPAD_START), "PS 叫法 Share+Options");
    h = ParseHotkey("F5");
    CHECK(h.alts.size() == 1 && h.alts[0].keys.size() == 1 && h.alts[0].keys[0] == VK_F5, "F5");
    h = ParseHotkey("LB+Foo | RT");
    CHECK(h.alts.size() == 1 && h.alts[0].rt && h.bad == "Foo ", "认不出的组合整组丢掉并记下：'%s'", h.bad.c_str());
    h = ParseHotkey("");
    CHECK(h.alts.empty(), "空字符串 = 不设快捷键");

    // ---- 按键判定（假的按键状态）----
    {
        SetKeyStateForTest(FakeKey);
        Input in;
        in.FocusForTest();
        Hotkey r = ParseHotkey("1+2");
        g_down = {'1', '2'};
        CHECK(in.Fired(r) && r.blockedBy == 0, "主键盘 1+2");
        g_down.clear();
        in.Fired(r);
        g_down = {VK_NUMPAD1, VK_NUMPAD2};
        CHECK(!in.Fired(r), "1+2 是主键盘那排，小键盘不算");
        g_down.clear();
        in.Fired(r);
        Hotkey np = ParseHotkey("Num0 | Ctrl+Numpad5");
        CHECK(np.alts.size() == 2 && np.alts[0].keys.size() == 1 && np.alts[0].keys[0] == VK_NUMPAD0 &&
              np.alts[1].keys.size() == 2 && np.alts[1].keys[1] == VK_NUMPAD5 && np.bad.empty(), "Num0、Numpad5 是小键盘");
        g_down = {VK_NUMPAD0};
        CHECK(in.Fired(np), "单按小键盘 0");
        CHECK(!in.Fired(np), "一直按着不重复触发");
        CHECK(ParseHotkey("Num10").alts.empty() && ParseHotkey("Num").alts.empty(), "Num10、Num 认不出");
        Hotkey ops = ParseHotkey("Num/ | Num* | Ctrl+Num+ | Num+ | Num-+Num. | Numpad+");
        CHECK(ops.alts.size() == 6 && ops.bad.empty() && ops.alts[0].keys[0] == VK_DIVIDE && ops.alts[1].keys[0] == VK_MULTIPLY &&
                  ops.alts[2].keys.size() == 2 && ops.alts[2].keys[0] == VK_CONTROL && ops.alts[2].keys[1] == VK_ADD &&
                  ops.alts[3].keys.size() == 1 && ops.alts[3].keys[0] == VK_ADD &&
                  ops.alts[4].keys.size() == 2 && ops.alts[4].keys[0] == VK_SUBTRACT && ops.alts[4].keys[1] == VK_DECIMAL &&
                  ops.alts[5].keys[0] == VK_ADD,
              "小键盘符号键：Num/ Num* Ctrl+Num+ Num+ Num-+Num. Numpad+（%zu 组，认不出：'%s'）", ops.alts.size(), ops.bad.c_str());
        CHECK(ParseHotkey("Num++Ctrl").alts.size() == 1 && ParseHotkey("Num++Ctrl").alts[0].keys.size() == 2 &&
                  ParseHotkey("Num+ + Ctrl").alts.size() == 1, "Num+ 写在前面：Num++Ctrl、Num+ + Ctrl");
        const Hotkey amb = ParseHotkey("Num+Ctrl");
        CHECK(amb.alts.empty() && amb.bad == "Num ", "Num+Ctrl 不吞字母，Num 记为认不出：'%s'", amb.bad.c_str());
        g_down.clear();
        g_down = {'1', '2', VK_SHIFT};
        CHECK(!in.Fired(r) && r.blockedBy == VK_SHIFT, "多按着 Shift：不触发，记下是 Shift");
        r.blockedBy = 0;
        CHECK(!in.Fired(r) && r.blockedBy == 0, "一直按着只记一次");
        g_down = {'1', VK_SHIFT};
        CHECK(!in.Fired(r) && r.blockedBy == 0, "组合没按全：不算被挡");
        Hotkey ins = ParseHotkey("View+Menu | Insert");
        g_down = {VK_INSERT, VK_CONTROL};
        CHECK(!in.Fired(ins) && ins.blockedBy == VK_CONTROL, "手柄组 + 键盘组：键盘组被 Ctrl 挡住也记下");

        g_down = {VK_F22, 'Z', 'X'};
        std::vector<int> kh = KeysHeld();
        CHECK(kh.size() == 2 && kh[0] == 'X' && kh[1] == 'Z', "录键不收 F22");
        CHECK(ExtraFKeyHeld() == VK_F22 && KeyName(VK_F22) == "F22", "F22 单独报给日志");
        g_down = {VK_F12};
        CHECK(KeysHeld().size() == 1 && ExtraFKeyHeld() == 0, "F12 照常能录");
        std::string why;
        g_down = {VK_NUMPAD7};
        CHECK(KeyComboSpec(KeysHeld(), why) == "Num7", "小键盘单按就能录：'%s' %s", KeyComboSpec(KeysHeld(), why).c_str(), why.c_str());
        g_down = {'7'};
        CHECK(KeyComboSpec(KeysHeld(), why).empty(), "主键盘数字单按还是不行");
        CHECK(ParseHotkey(KeyComboText({VK_SHIFT, VK_NUMPAD3})).alts.size() == 1, "录出来的 Shift+Num3 能读回去");
        g_down = {VK_DIVIDE};
        CHECK(KeyComboSpec(KeysHeld(), why) == "Num/", "单按 Num/ 能录");
        g_down = {VK_ADD, VK_SHIFT};
        const std::string sp = KeyComboSpec(KeysHeld(), why);
        const Hotkey back = ParseHotkey(sp);
        CHECK(sp == "Shift+Num+" && back.alts.size() == 1 && back.alts[0].keys.size() == 2 && back.alts[0].keys[1] == VK_ADD,
              "录出来的 Shift+Num+ 能读回去：'%s'", sp.c_str());
        g_down.clear();
        SetKeyStateForTest(nullptr);
    }

    // 重开那一轮的闸门
    {
        FoodGate g;
        CHECK(!g.Step(true, 0), "没用过插件：自己接任务读盘，不归重开管");
        g.Arm();
        CHECK(g.Step(true, 2), "插件重开：重置那次读盘照写");
        CHECK(!g.Step(false, 3) && g.armed, "回据点、接任务途中：还上着膛");
        CHECK(g.Step(true, 0), "出发进任务那次读盘：写");
        CHECK(!g.Step(false, 0) && !g.armed, "读盘完：退膛");
        CHECK(!g.Step(true, 0), "之后自己接任务：不写");
        g.Arm();
        g.Disarm();
        CHECK(!g.Step(true, 0), "重开失败退膛：之后的读盘不写");
        g.Arm();
        CHECK(!g.Step(false, 0) && g.armed, "只接任务不出发：流程走完但还没读盘，等玩家自己出发");
        CHECK(g.Step(true, 0) && (g.Step(false, 0), !g.armed), "玩家出发那次写，之后退膛");
    }

    // 猫饭页「应用」的、套装里的、自己吃的，三样怎么算：照着游戏的样子一拍一拍走
    {
        struct Game {
            MealControl c;
            int meal[8] = {0, 0, 0, 0, 0, -1, -1, -1};   // 游戏里现在的
            int applied[8] = {}, preset[8] = {};
            bool hasApplied = false;
            int food = 0, restart = 0;
            bool base = true;
            bool Tick(bool loading)                       // 返回插件这一拍写没写
            {
                const int* w = c.Step(loading, restart, base, meal, hasApplied ? applied : nullptr, food, food > 0 ? preset : nullptr);
                if (c.restore) std::copy(c.restore, c.restore + 8, meal);
                if (w) std::copy(w, w + 8, meal);
                return w != nullptr;
            }
            void Set(const int* m) { std::copy(m, m + 8, meal); }
            void Clear() { const int none[8] = {0, 0, 0, 0, 0, -1, -1, -1}; Set(none); }
            void Idle(int n = 3) { while (n--) Tick(false); }
            // 一次读盘：中途游戏清一次的话，由插件补回来；自己带着的饭游戏不会清
            void Load(bool toBase)
            {
                const bool wrote = Tick(true);
                base = toBase;
                if (wrote) Clear();
                Tick(true);
                Tick(false);
                Idle();
            }
            void Eat(const int* m) { Set(m); Idle(); }
            void Depart() { Load(false); }
            void Finish() { Clear(); base = true; Idle(1); Load(true); }   // 打完：先清空，再读盘回据点
            void Apply(const int* m) { std::copy(m, m + 8, applied); hasApplied = true; c.Apply(restart); }
            // 按重开键（直接重开）：food 是 RestartFood 定的
            void Restart(int f, const int* p = nullptr)
            {
                food = f;
                if (p) std::copy(p, p + 8, preset);
                c.gate.Arm();
                restart = 4;
                Clear();
                Idle(2);
                Tick(true);
                restart = 0;
                base = false;
                Tick(true);
                Tick(false);
                Idle();
            }
            bool Is(const int* m) const { return std::equal(meal, meal + 8, m); }
            bool Hungry() const { return MealMemory::Empty(meal); }
        };
        const int A[8] = {5, 2, 3, 0, 0, 9, 32, 39}, B[8] = {5, 2, 0, 3, 0, 1, 2, 3}, X[8] = {5, 2, 3, 0, 3, 7, 8, -1}, S[8] = {3, 1, 0, 0, 0, 4, -1, -1};
        {
            Game g;
            g.Idle();
            g.Depart();
            CHECK(g.Hungry(), "没应用猫饭：自己接任务什么都不写");
            g.Finish();
            g.Eat(X);
            g.Depart();
            CHECK(g.Is(X), "没应用猫饭：自己吃的照旧");
        }
        {
            Game g;
            g.Idle();
            g.Apply(A);
            g.Depart();
            CHECK(g.Is(A), "应用 A 后正常进任务：吃的是 A");
            g.Finish();
            CHECK(g.Hungry(), "打完回据点：身上是空的，照样能在游戏里吃饭");
            g.Load(true);
            CHECK(g.Hungry(), "据点里换区域：也不留在身上");
            g.Depart();
            CHECK(g.Is(A), "下一个任务：还是 A");
            g.Finish();
            g.Eat(X);
            g.Depart();
            CHECK(g.Is(X), "在据点自己吃了 X：以自己吃的为准");
            g.Restart(kFoodMine);
            CHECK(g.c.turn.manual && g.Is(X), "套装没指定猫饭时重开：还是自己吃的 X");
            g.Finish();
            g.Depart();
            CHECK(!g.c.turn.manual && g.Is(A), "X 那个任务打完，再下一个：回到应用的 A");
        }
        {
            Game g;
            g.Idle();
            g.Apply(A);
            g.Restart(2, S);
            CHECK(g.Is(S), "套装里有猫饭，按重开键：吃套装的 S");
            g.Finish();
            g.Depart();
            CHECK(g.Is(A), "之后正常进任务：吃应用的 A，与套装的无关");
            g.Finish();
            g.Eat(X);
            g.Depart();
            g.Restart(2, S);
            CHECK(g.Is(S), "自己吃过 X 再按重开键：套装指定了猫饭，吃套装的 S");
        }
        {
            Game g;
            g.Idle();
            g.Eat(X);
            g.Apply(A);
            g.Load(true);
            CHECK(g.Is(X), "吃了 X 又应用 A，据点里换区域：身上还是 X");
            g.Depart();
            CHECK(g.Is(A), "后应用的算数：进任务吃 A");
            g.Finish();
            g.Apply(B);
            g.Depart();
            CHECK(g.Is(B), "换一份应用：下一个任务就是新的 B");
            g.hasApplied = false;
            g.Finish();
            g.Depart();
            CHECK(g.Hungry(), "取消应用：之后不再写");
        }
        {
            Game g;
            g.Idle();
            g.Apply(A);
            g.Depart();
            g.Eat(X);
            CHECK(g.c.turn.manual && g.Is(X), "任务里在营地吃了 X：认得出是自己吃的");
            const int used[8] = {5, 2, 3, 0, 3, -1, 8, -1};
            g.Set(used);
            g.Idle();
            g.Restart(kFoodMine);
            CHECK(g.Is(X), "技能用掉一个再重开：写回完整的 X");
        }
        {
            Game g;   // 原地换上套装的 S（写进身上、上膛），还没出发
            g.Idle();
            g.Apply(A);
            g.food = 2;
            std::copy(S, S + 8, g.preset);
            g.Set(S);
            g.c.turn.Placed(S);
            g.c.gate.Arm();
            g.Idle();
            g.Load(true);
            CHECK(g.Is(S), "在据点原地换上 S 再换区域：S 还在");
            g.Depart();
            CHECK(g.Is(S), "接着进任务：吃 S");
            g.Finish();
            g.Depart();
            CHECK(g.Is(A), "再下一个任务：回到应用的 A");
            // 任务里原地换上，打完回据点的那次读盘归它管，但不该留在身上
            g.Set(S);
            g.c.turn.Placed(S);
            g.c.gate.Arm();
            g.Finish();
            CHECK(g.Hungry(), "任务里原地换上 S，打完回据点：不留在身上");
            g.Depart();
            CHECK(g.Is(A), "正常进任务：吃应用的 A");
            // 原地换上之后又去猫饭页应用了 B，或者自己吃了 X
            g.Finish();
            g.Set(S);
            g.c.turn.Placed(S);
            g.c.gate.Arm();
            g.Apply(B);
            g.Depart();
            CHECK(g.Is(B), "原地换上之后又应用 B：进任务吃 B");
            g.Finish();
            g.c.gate.Arm();
            g.Eat(X);
            g.Depart();
            CHECK(g.Is(X), "只接了任务还没出发，自己吃了 X：吃 X");
        }
        {
            Game g;
            g.Idle();
            g.Eat(X);
            g.Depart();
            g.Restart(kFoodCurrent);
            CHECK(g.Is(X), "套装选「当前猫饭」：重开后还是自己吃的 X");
            g.Finish();
            g.Apply(A);
            g.Load(true);
            g.Restart(kFoodCurrent);
            CHECK(g.Is(X), "应用 A 后在据点换区域，写上又撤掉的不算「当前猫饭」：还是 X");
        }
    }

    // 配置：手柄按键的叫法、衣装修复；去掉的老选项还在文件里也不碍事
    {
        Config c;
        const std::wstring p = L"out\\config_test_fe.ini";
        SaveConfig(p, c);
        Config r;
        std::string err;
        LoadConfig(p, r, err);
        CHECK(r.mantleFix && !r.psPad, "默认：衣装修复开着，手柄按键按 Xbox 显示");
        c.mantleFix = false;
        c.psPad = true;
        c.quickBlackout = false;   // 面板上没有这项，只能在文件里改：面板存盘时不能冲掉
        SaveConfig(p, c);
        Config r2;
        LoadConfig(p, r2, err);
        CHECK(!r2.mantleFix && r2.psPad, "MantleFix=0、GamepadButtons=ps 存了能读回来");
        CHECK(r.quickBlackout && !r2.quickBlackout, "QuickBlackout：默认开，文件里关掉的存盘后还是关");
        WriteFile8(p, "[General]\r\nFood=1\r\nFoodEveryQuest=1\r\nQuickReset=0\r\nLanguage=en\r\n[Food.1]\r\nHP=5\r\n");
        Config r3;
        CHECK(LoadConfig(p, r3, err) && r3.food == 1 && r3.language == "en" && !r3.psPad, "老配置里的 FoodEveryQuest、QuickReset：忽略，别的照读（%s）", err.c_str());
        ::DeleteFileW(p.c_str());

        const unsigned all4 = XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER | kPadLT | kPadRT;
        CHECK(PadComboText(all4) == "LB+RB+LT+RT" && PadComboText(all4, true) == "L1+R1+L2+R2", "重开键：%s / %s",
              PadComboText(all4).c_str(), PadComboText(all4, true).c_str());
        const unsigned face = XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_Y;
        CHECK(PadComboText(face) == "A+B+X+Y" && PadComboText(face, true) == "×+○+□+△", "四个面键：%s", PadComboText(face, true).c_str());
        CHECK(PadComboText(XINPUT_GAMEPAD_BACK | XINPUT_GAMEPAD_START, true) == "Share+Options", "视图键、菜单键：Share、Options");
    }

    // 当前猫饭：全套的猫饭一栏里选，配置里是 -1；记住玩家自己吃的那份
    {
        Config c;
        c.food = kFoodCurrent;
        LoadoutSet s;
        s.name = "练习";
        s.food = kFoodCurrent;
        c.sets.push_back(s);
        c.foods[1].hp = 5;
        const std::wstring p = L"out\\config_test_cur.ini";
        SaveConfig(p, c);
        Config r;
        std::string err;
        LoadConfig(p, r, err);
        CHECK(r.food == 0 && r.sets.size() == 1 && r.sets[0].food == kFoodCurrent,
              "「当前猫饭」只在全套里选：全套的存了能读回来，全局的不认（%d）", r.food);
        CHECK(r.FoodName(kFoodCurrent) == "当前猫饭" && r.FoodName(1) == "猫饭 1", "显示的名字：%s", r.FoodName(kFoodCurrent).c_str());
        ::DeleteFileW(p.c_str());

        MealMemory mm;
        const int none[8] = {0, 0, 0, 0, 0, -1, -1, -1}, zero[8] = {0, 0, 0, 0, 0, 0, 0, 0};
        const int ate[8] = {5, 2, 3, 0, 0, 32, -1, 39}, ate2[8] = {3, 1, 0, 1, 0, -1, -1, -1};
        const int junk[8] = {5, 2, 3, 0, 0, 32, 9000, 39}, junk2[8] = {-7, 2, 3, 0, 0, 32, 9, 39};
        CHECK(!mm.Observe(none, false) && !mm.Observe(zero, false) && !mm.has, "没吃饭（技能 -1 或整块是 0）：不记");
        CHECK(!mm.Observe(junk, false) && !mm.Observe(junk2, false) && !mm.has, "不像猫饭的数（越界）：不记");
        CHECK(!mm.Observe(ate, true) && !mm.has, "读盘中：不记（那是插件自己正在写的）");
        CHECK(mm.Observe(ate, false) && mm.has && mm.v[0] == 5 && mm.v[5] == 32 && mm.v[6] == -1, "吃了一顿：记下");
        CHECK(!mm.Observe(ate, false), "还是那一顿：不重复记");
        CHECK(!mm.Observe(none, false) && mm.has && mm.v[0] == 5, "重开后游戏把饭清掉了：记着的还是刚才那份");
        CHECK(mm.Observe(ate2, false) && mm.v[0] == 3 && mm.v[3] == 1 && mm.v[5] == -1, "又吃了另一顿：换成新的");

        // 打的时候技能用掉（猫的大毅力触发后，游戏把那一格清成 -1）：记着的还是完整的那份
        MealMemory mu;
        const int full[8] = {5, 2, 3, 0, 0, 9, 32, 39}, used[8] = {5, 2, 3, 0, 0, 9, -1, 39}, used2[8] = {5, 2, 3, 0, 0, -1, -1, 39};
        CHECK(mu.Observe(full, false) && mu.v[6] == 32, "吃了带大毅力的饭：记下");
        CHECK(!mu.Observe(used, false) && mu.v[6] == 32, "大毅力触发掉了：不改记着的");
        CHECK(!mu.Observe(used, false) && mu.v[6] == 32, "之后每拍都是少一个技能的样子：还是不改");
        CHECK(!mu.Observe(used2, false) && mu.v[5] == 9 && mu.v[6] == 32, "又用掉一个：还是不改");
        CHECK(!mu.Observe(none, false) && !mu.Observe(full, true) && !mu.Observe(full, false) && mu.v[6] == 32, "重开写回完整的：不变");
        CHECK(!mu.Observe(used, false) && mu.v[6] == 32, "重开后又触发一次：还是完整的那份");
        CHECK(!mu.Observe(none, false) && mu.Observe(used, false) && mu.v[6] == -1, "没饭之后吃了一顿技能更少的：那是新的一顿，照记");
        CHECK(mu.Observe(full, false) && mu.v[6] == 32, "换成技能更多的：照记");

        // 猫饭写在名册里本机玩家的那一格，不是写死的第 3 格
        std::vector<std::uint8_t> ro(Roster::kBytes, 0);
        auto put = [&](int off, auto v) { std::memcpy(&ro[off], &v, sizeof(v)); };
        auto seat = [&](int i, std::uint64_t key, int a, int b) {
            const int e = Roster::kFirst + i * Roster::kSize;
            put(e + 8, key); put(e + 0x10, (std::int32_t)a); put(e + 0x14, (std::int32_t)b);
        };
        const std::uint64_t me = 0x0110000112345678ull, none64 = ~0ull;
        auto clear = [&] { for (int i = 0; i < Roster::kCount; ++i) seat(i, none64, -1, -1); };
        clear();
        put(Roster::kLocalKey, me);
        CHECK(Roster::LocalSlot(ro.data()) == -1, "本机玩家还没登记：找不到");
        for (int i = 0; i < 3; ++i) seat(i, i + 1, 100 + i, -1);
        seat(3, me, 0, 0);
        CHECK(Roster::LocalSlot(ro.data()) == 3 && Roster::MealOffset(3) == 0x19A8, "开游戏的样子：第 3 格，和老地址 +19A8 一致");
        clear();
        seat(0, me, -1, 2);
        seat(3, 0x0110000187654321ull, 1, -1);
        CHECK(Roster::LocalSlot(ro.data()) == 0 && Roster::MealOffset(0) == 0x3E8, "重新登记到第 0 格，第 3 格是队友：找到的是自己");
        clear();
        seat(5, me, -1, -1);
        seat(9, me, 4, -1);
        CHECK(Roster::LocalSlot(ro.data()) == 9 && !Roster::Used(ro.data(), 5), "空格里留着旧标识：不认");
        seat(9, none64, -1, -1);
        seat(23, me, 0, -1);
        CHECK(Roster::LocalSlot(ro.data()) == 23, "最后一格也找得到");
    }

    // 猫饭顺序：存了能读回来；顺序表里没有的排在后面，删掉的不出现
    {
        Config c;
        c.foods[1].hp = 1;
        c.foods[2].hp = 2;
        c.foods[3].hp = 3;
        c.foodOrder = {3, 9, 1};
        const std::vector<int> ids = c.FoodIds();
        CHECK(ids == std::vector<int>({3, 1, 2}), "顺序表 3,9,1 + 没列到的 2 → 3,1,2（9 不存在，跳过）");
        const std::wstring p = L"out\\config_test_order.ini";
        SaveConfig(p, c);
        Config r;
        std::string err;
        LoadConfig(p, r, err);
        CHECK(r.FoodIds() == std::vector<int>({3, 1, 2}), "存了读回来顺序不变");
        ::DeleteFileW(p.c_str());
    }

    // 0.6.4：任务「无」、猫饭名字、只重置回据点的快捷键，存了能原样读回来
    {
        Config c;
        c.questId = kQuestNone;
        c.hkResetOnly = "LB+RB+View | Ctrl+F5";
        LoadoutSet s;
        s.name = "原地";
        s.quest = kQuestNone;
        s.food = 2;
        c.sets.push_back(s);
        c.foods[2].name = "黑龙饭";
        c.foods[2].hp = 5;
        c.foods[3].hp = 1;                        // 没起名字的
        const std::wstring p = L"out\\config_test_064.ini";
        CHECK(SaveConfig(p, c), "存 0.6.4 的新字段");
        Config r;
        std::string err;
        CHECK(LoadConfig(p, r, err), "读回来");
        CHECK(r.questId == kQuestNone && r.EffectiveQuest() == kQuestNone, "全局任务「无」= %d", r.questId);
        CHECK(r.sets.size() == 1 && r.sets[0].quest == kQuestNone, "套装里的任务「无」");
        CHECK(r.hkResetOnly == "LB+RB+View | Ctrl+F5", "只重置回据点：%s", r.hkResetOnly.c_str());
        CHECK(r.foods[2].name == "黑龙饭" && r.foods[2].hp == 5, "猫饭名字：%s", r.foods[2].name.c_str());
        CHECK(r.FoodName(3) == "猫饭 3" && r.FoodName(2) == "黑龙饭", "没起名字的显示「猫饭 编号」");
        ::DeleteFileW(p.c_str());
    }

    std::printf("== 名字里的 # ;、重名、越界的猫饭\n");
    {
        Config c;
        LoadoutSet s;
        s.name = "大剑";
        s.equip = "#1 Rage";                      // 游戏里起的名字带 #
        s.item = "大剑 ; 爆破";
        c.sets.push_back(s);
        c.foods[1].name = "饭 #2";
        const std::wstring p = L"out\\config_test_names.ini";
        CHECK(SaveConfig(p, c), "存");
        Config r;
        std::string err;
        LoadConfig(p, r, err);
        CHECK(r.sets.size() == 1 && r.sets[0].equip == "#1 Rage" && r.sets[0].item == "大剑 ; 爆破",
              "套装名里的 # 和 ; 不当注释（%s / %s）", r.sets.empty() ? "" : r.sets[0].equip.c_str(),
              r.sets.empty() ? "" : r.sets[0].item.c_str());
        CHECK(r.foods[1].name == "饭 #2", "猫饭名里的 #：%s", r.foods[1].name.c_str());

        WriteFile8(p, "[Set.米拉]\r\nEquip=1\r\n[Set.米拉]\r\nEquip=2\r\n[Food.1]\r\nHP=50\r\nStamina=-3\r\nAttack=9\r\nSkills=99,-5,12\r\n");
        LoadConfig(p, r, err);
        CHECK(r.sets.size() == 2 && r.sets[0].name == "米拉" && r.sets[1].name == "米拉 (2)" && r.FindSet("米拉 (2)") == &r.sets[1],
              "手改出来的重名：后一个改成「米拉 (2)」");
        CHECK(r.foods[1].hp == 5 && r.foods[1].stamina == 0 && r.foods[1].attack == 3, "越界的数值夹回范围（HP 50 → 5）");
        CHECK(r.foods[1].skill[0] == 56 && r.foods[1].skill[1] == -1 && r.foods[1].skill[2] == 12, "技能编号夹到 -1~56");
        ::DeleteFileW(p.c_str());
    }

    // 界面语言：三种语言每句都有字，{0} {1} 这些空位对得上
    {
        int empty = 0, holes = 0;
        for (int i = 0; i < (int)Str::Count; ++i) {
            auto marks = [&](Lang l) {
                std::vector<char> r;
                for (const char* p = TextOf((Str)i, l); *p; ++p)
                    if (p[0] == '{' && p[1] && p[2] == '}') r.push_back(p[1]);
                std::sort(r.begin(), r.end());
                return r;
            };
            for (Lang l : {Lang::Zh, Lang::En, Lang::Ja}) empty += !*TextOf((Str)i, l);
            if (marks(Lang::En) != marks(Lang::Zh) || marks(Lang::Ja) != marks(Lang::Zh)) {
                ++holes;
                std::printf("  空位对不上：%s\n", TextOf((Str)i, Lang::Zh));
            }
        }
        CHECK(!empty && !holes, "%d 句文字三种语言都齐，空位一致", (int)Str::Count);

        Config c;
        SetLang(Lang::En);
        CHECK(c.FoodName(2) == "Meal 2" && TF(Str::SumBase, 50, 25) == "HP+50 Sta+25", "切到英文：%s", c.FoodName(2).c_str());
        SetLang(Lang::Ja);
        CHECK(c.FoodName(kFoodCurrent) == "現在のネコ飯", "切到日文：%s", c.FoodName(kFoodCurrent).c_str());
        SetLang(Lang::Zh);
        CHECK(TF(Str::DeleteWhat, "{0}{1}") == "删除「{0}{1}」？", "名字里碰巧有 {0} 也照原样显示");

        const std::wstring p = L"out\\config_test_lang.ini";
        std::string err;
        Config r;
        c.language = "ja";
        CHECK(SaveConfig(p, c) && LoadConfig(p, r, err) && r.language == "ja", "语言存了能读回来（%s）", r.language.c_str());
        WriteFile8(p, "[General]\r\nQuestID=1\r\n");
        CHECK(LoadConfig(p, r, err) && r.language == "zh", "老配置没有语言这一项：中文");
        WriteFile8(p, "[General]\r\nLanguage=fr\r\n");
        CHECK(LoadConfig(p, r, err) && r.language == "zh", "不认识的语言：中文");
        ::DeleteFileW(p.c_str());
        LoadConfig(p, r, err);
        const int sys = PRIMARYLANGID(::GetUserDefaultUILanguage());
        CHECK(r.language == (sys == LANG_CHINESE ? "zh" : sys == LANG_JAPANESE ? "ja" : "en"), "第一次运行：跟系统语言（%s）", r.language.c_str());
        ::DeleteFileW(p.c_str());
    }

    std::printf("\n%s（%d 项失败）\n", g_fail ? "有失败" : "全部通过", g_fail);
    return g_fail ? 1 : 0;
}
