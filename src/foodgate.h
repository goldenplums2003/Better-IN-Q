#pragma once
// ============================================================================
//  foodgate.h —— 什么时候把配置里的猫饭写进游戏
//
//  猫饭是在读盘（加载画面）期间写进去的，进任务时游戏按它给饭的效果。老 IN-Q 每逢读盘都写，
//  所以用过一次之后，自己吃了饭、正常接任务出发，也会被换成配置里的猫饭（或者写到一半效果没了）。
//  现在分两种：插件重开的那一轮归 FoodGate 管：发出重开请求时「上膛」，重开流程走完（状态机回到 0）
//  之后的那一次读盘结束就「退膛」，重开失败也退膛；自己正常进任务归 MealTurn 管。
// ============================================================================

#include <algorithm>
#include <cstdint>
#include <cstring>

// ============================================================================
//  猫饭写在哪：玩家名册里本机玩家的那一格
//
//  [exe+500ECA0] 是玩家名册，从 +40 起 24 格，每格 740 字节：+8 玩家标识，+10 / +14 在两种联机会话里的编号
//  （都小于 0 = 空格），+3A8 猫饭的 8 个数。本机玩家的标识在名册的 +AE40，游戏自己也是拿它一格格找的。
//  老 IN-Q（CT）写死了 +19A8，那是第 3 格：开游戏时选存档界面先占了 0、1、2 格，本机玩家排在后面正好是第 3 格。
//  可那三格后来会空出来，本机玩家要是重新登记过，就会换到前面的空格里，写第 3 格就吃不上了。
// ============================================================================
struct Roster {
    static constexpr int kCount = 24, kFirst = 0x40, kSize = 0x740, kMeal = 0x3A8, kLocalKey = 0xAE40;
    static constexpr int kBytes = kLocalKey + 8;   // 读名册要读到这里

    template <class T> static T At(const std::uint8_t* r, int off)
    {
        T v;
        std::memcpy(&v, r + off, sizeof(T));
        return v;
    }
    static bool Used(const std::uint8_t* r, int i)
    {
        const int e = kFirst + i * kSize;
        return At<std::int32_t>(r, e + 0x10) >= 0 || At<std::int32_t>(r, e + 0x14) >= 0;
    }
    // 本机玩家在第几格，不在册返回 -1
    static int LocalSlot(const std::uint8_t* r)
    {
        const std::uint64_t key = At<std::uint64_t>(r, kLocalKey);
        for (int i = 0; i < kCount; ++i)
            if (Used(r, i) && At<std::uint64_t>(r, kFirst + i * kSize + 8) == key) return i;
        return -1;
    }
    static int MealOffset(int slot) { return kFirst + slot * kSize + kMeal; }
};

// ============================================================================
//  「当前猫饭」：记住玩家自己吃的猫饭
//
//  游戏里生效的猫饭和预设是同一块 8 个数（体力、耐力、攻击、防御、属性耐性、技能×3）。
//  重开后游戏不再给饭的效果，所以平时（不在读盘时）每拍看一眼，有饭就记下；
//  选了「当前猫饭」的话，重开进任务的那次读盘把记下的写回去。
//  没饭（全 0、技能全是 -1 或全是 0）和不像猫饭的数（越界）不记：被游戏清掉之后，记着的还是上一份。
//  打的时候用掉的技能（猫的大毅力触发后），游戏会把那一格清成 -1：这不是新的一顿，记着的还是完整的那份。
// ============================================================================
struct MealMemory {
    bool has = false;
    int v[8] = {0, 0, 0, 0, 0, -1, -1, -1};
    int last[8] = {0, 0, 0, 0, 0, -1, -1, -1};   // 上一次看到的（不在读盘时），没饭也算

    // 范围同配置里的预设：体力 0~5，耐力 0~2，攻击 / 防御 / 耐性 0~3，技能 -1~56
    static bool Valid(const int* m)
    {
        static const int hi[5] = {5, 2, 3, 3, 3};
        for (int i = 0; i < 5; ++i) if (m[i] < 0 || m[i] > hi[i]) return false;
        for (int i = 5; i < 8; ++i) if (m[i] < -1 || m[i] > 56) return false;
        return true;
    }
    static bool Empty(const int* m)
    {
        for (int i = 0; i < 5; ++i) if (m[i] != 0) return false;
        const bool none = m[5] == -1 && m[6] == -1 && m[7] == -1;
        const bool zero = m[5] == 0 && m[6] == 0 && m[7] == 0;   // 整块清成 0 的情况（三个技能都是 0 号的饭不存在）
        return none || zero;
    }
    // m 是不是 from 用掉了技能的样子：别的都一样，只有技能变成了 -1
    static bool UsedUp(const int* m, const int* from)
    {
        if (!std::equal(m, m + 5, from)) return false;
        for (int i = 5; i < 8; ++i) if (m[i] != from[i] && m[i] != -1) return false;
        return true;
    }
    // 每拍把游戏里现在的 8 个数给它。返回 true = 记下了新的一份
    bool Observe(const int* m, bool loading)
    {
        if (loading || !Valid(m)) return false;
        const bool same = UsedUp(m, last);   // 和上一次一样，或者只是用掉了技能
        std::copy(m, m + 8, last);
        if (same || Empty(m)) return false;
        if (has && std::equal(m, m + 8, v)) return false;
        std::copy(m, m + 8, v);
        has = true;
        return true;
    }
};

struct FoodGate {
    bool armed = false;       // 这一轮重开还没进完任务
    bool finalLoad = false;   // 重开流程已经走完，正在进任务的那次读盘

    void Arm() { armed = true; finalLoad = false; }
    void Disarm() { armed = false; finalLoad = false; }

    // 每 100ms 调一次。loading = 正在读盘，restart = 重开状态机（0 = 空闲）。返回这一拍要不要写重开用的猫饭
    bool Step(bool loading, int restart)
    {
        if (armed && restart == 0 && loading) finalLoad = true;
        const bool write = loading && armed;
        if (armed && finalLoad && !loading) Disarm();   // 进任务那次读盘结束
        return write;
    }
};

// ============================================================================
//  自己正常进任务（不是插件重开）时吃什么
//
//  猫饭页「应用」= 之后每次进任务都吃这份，但自己在游戏里吃了就以自己吃的为准（后吃的算数）。
//  认得出自己吃的：一吃完那 8 个数当场就变（不在读盘时），而且不是插件写的那份。
//  打完、放弃任务时游戏先把它清空，再开始读盘；据点里吃的，出发时一直留着。
//  所以读盘开始时身上还有饭 = 这顿还没用掉，不动它；没饭才写「应用」的那份。
//
//  读盘开始时分不出是进任务还是换区域，都先写上；读完人在据点就恢复成读盘前的（见 MealControl），
//  不然人在据点时身上一直是吃过饭的样子。
// ============================================================================
struct MealTurn {
    bool manual = false;    // 最近一顿是自己吃的，回据点之前重开也以它为准
    int mine[8] = {0, 0, 0, 0, 0, -1, -1, -1};   // 自己吃的那份
    bool applied = false;   // 按了「应用」，还没进过任务：身上有之前吃的也换掉
    bool full = false;      // 上一次看到时身上有没有饭
    bool wroteOk = false;   // 插件写过，游戏还没清掉
    int wrote[8] = {0, 0, 0, 0, 0, -1, -1, -1};
    int last[8] = {0, 0, 0, 0, 0, -1, -1, -1};

    // 不在读盘时，每拍把游戏里现在的 8 个数给它。返回 true = 刚自己吃了一顿
    bool See(const int* m)
    {
        if (!MealMemory::Valid(m)) return false;
        const bool same = MealMemory::UsedUp(m, last) || (wroteOk && MealMemory::UsedUp(m, wrote));
        std::copy(m, m + 8, last);
        full = !MealMemory::Empty(m);
        if (!full) wroteOk = false;
        if (!full || same) return false;
        std::copy(m, m + 8, mine);
        manual = true;
        applied = false;
        return true;
    }
    // 插件往游戏里写了这一份
    void Wrote(const int* m)
    {
        std::copy(m, m + 8, wrote);
        wroteOk = true;
    }
    // 不等读盘，当场换成了这一份（原地换上）：最后动的算数，之前自己吃的、应用了还没用上的都不算
    void Placed(const int* m)
    {
        Wrote(m);
        manual = applied = false;
    }
    // 猫饭页按了「应用」
    void Apply()
    {
        applied = true;
        manual = false;
    }
    // 正常读盘开始时问一次：这次要不要写「应用」的那份
    bool Take()
    {
        if (!full) manual = false;   // 自己吃的那顿已经被游戏清掉了
        return applied || !full;
    }
    // 读盘完，人在任务里
    void Entered() { applied = false; }
};

// ============================================================================
//  把上面三样合起来：每 100ms 走一步，决定这一拍往游戏里写什么
//
//  读盘时要一直写着的那份由返回值给出（中途游戏会清一次，见 inq.cpp 的 FastMealThread）；
//  读完人在据点，要恢复成读盘前的样子，放在 restore 里，下一拍给（这一拍那条快线可能还差最后一笔）。
// ============================================================================
constexpr int kFoodMine = -2;   // 重开时写回自己吃的那份（应用了一份之后又自己吃了）；配置里没有这个值

struct MealControl {
    FoodGate gate;
    MealTurn turn;
    MealMemory memory;        // 「当前猫饭」

    // 这一步发生了什么，写日志用
    bool ate = false;         // 刚自己吃了一顿
    bool remembered = false;  // 「当前猫饭」换成新的了
    bool wroteApplied = false, keptOwn = false;   // 正常读盘开始：写「应用」的 / 身上有饭，不动它
    const int* restore = nullptr;   // 不为空：把游戏里的恢复成这份

    // now = 游戏里现在的 8 个数（读不到给 nullptr），applied = 「应用」的那份（没有给 nullptr），
    // food / preset = 重开时用的：编号大于 0 时 preset 是它的 8 个数。返回这一拍要写的，nullptr = 不写
    const int* Step(bool loading, int restart, bool atBase, const int* now, const int* applied, int food, const int* preset)
    {
        const bool begin = loading && !was, end = !loading && was;
        was = loading;
        ate = remembered = wroteApplied = keptOwn = false;
        restore = nullptr;
        if (undo) {
            undo = false;
            if (!loading && now && std::equal(now, now + 8, put)) now = restore = before;
        }
        // 读完人在据点，这次又不是重开途中路过：写上去的不算
        undo = end && wrote && atBase && (take || restart == 0) && !std::equal(put, put + 8, before);
        if (!loading && !undo && now) {
            remembered = memory.Observe(now, false);
            ate = turn.See(now);
            // 只接了任务、或者原地换装之后还没出发：出发时吃刚吃的这份，不写原来排好的
            if (ate && restart == 0) gate.Disarm();
        }
        const bool viaRestart = gate.Step(loading, restart);
        if (begin) {
            const int none[8] = {0, 0, 0, 0, 0, -1, -1, -1};   // 游戏自己清空时写的也是这个
            std::copy(turn.full ? turn.last : none, (turn.full ? turn.last : none) + 8, before);
            wrote = take = false;
            if (!viaRestart) {
                take = turn.Take() && applied;
                wroteApplied = take;
                keptOwn = applied && !take;
            }
        }
        const int* want = nullptr;
        if (viaRestart) want = food > 0 ? preset : food == kFoodMine ? turn.mine : food < 0 && memory.has ? memory.v : nullptr;
        else if (take && loading) want = applied;
        if (want) {
            std::copy(want, want + 8, put);
            turn.Wrote(put);
            wrote = true;
        }
        if (end) {
            if (!atBase) turn.Entered();
            take = false;
        }
        return want ? put : nullptr;
    }
    // 猫饭页按了「应用」：下次进任务吃它，之前自己吃的、原地换上还没出发的都不算了
    void Apply(int restart)
    {
        turn.Apply();
        if (restart == 0) gate.Disarm();
    }

private:
    bool was = false;     // 上一拍在读盘
    bool take = false;    // 这次是正常读盘，要写「应用」的那份（读盘开始时定，中途游戏会清一次，不能边读边看）
    bool wrote = false;   // 这次读盘写过
    bool undo = false;    // 下一拍恢复成读盘前的
    int before[8] = {0, 0, 0, 0, 0, -1, -1, -1}, put[8] = {0, 0, 0, 0, 0, -1, -1, -1};
};
