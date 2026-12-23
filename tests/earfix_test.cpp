// 音效开关修复（earfix）的测试：自己摆一个假的音效管理器，走一遍「击杀镜头关掉 → 按重开 → 读盘」
#include "earfix.h"

#include <cstdio>
#include <vector>

static int g_fail = 0;
#define CHECK(cond, ...) do { if (cond) std::printf("  ok   " __VA_ARGS__); \
    else { std::printf("  FAIL " __VA_ARGS__); ++g_fail; } std::printf("\n"); } while (0)

int main()
{
    using earfix::Keeper;
    std::vector<std::uint8_t> obj(0x1000, 0xAB);
    std::uintptr_t ptr = reinterpret_cast<std::uintptr_t>(obj.data());
    const std::uintptr_t mgr = reinterpret_cast<std::uintptr_t>(&ptr);
    std::uint8_t& flag = obj[earfix::kFlag];
    std::uint64_t now = 1000;

    {
        flag = 1;
        Keeper k;
        CHECK(k.Step(false, now, mgr) == Keeper::kChanged && k.last == 1, "第一次看到：记下初值");
        CHECK(k.Step(false, now, mgr) == Keeper::kNone, "没变就不动");
        CHECK(k.Step(true, now, mgr) == Keeper::kNone && flag == 1, "平时读盘：开关本来就开着，不写");
        k.Step(false, now, mgr);
        flag = 0;   // 击杀镜头开始
        CHECK(k.Step(false, now, mgr) == Keeper::kChanged && flag == 0, "击杀镜头期间不碰（没在读盘）");
        for (int i = 0; i < 50; ++i) k.Step(false, now, mgr);
        CHECK(flag == 0, "没开始读盘就一直不碰");
        CHECK(k.Step(true, now, mgr) == Keeper::kRestored && flag == 1, "开始读盘：停在关，拨回开");
        CHECK(k.Step(true, now, mgr) == Keeper::kNone, "自己拨的不再当成变化");
        flag = 0;   // 新场景的开场演出在读盘途中关掉
        CHECK(k.Step(true, now, mgr) == Keeper::kChanged && flag == 0, "读盘途中新场景自己关的：不抢");
        CHECK(k.Step(false, now, mgr) == Keeper::kNone && flag == 0, "读盘完也不抢，等演出自己打开");
        flag = 1;
        CHECK(k.Step(false, now, mgr) == Keeper::kChanged, "演出放完打开");
        bool same = true;
        for (std::size_t i = 0; i < obj.size(); ++i)
            if (i != earfix::kFlag && obj[i] != 0xAB) same = false;
        CHECK(same, "只写这一个字节");
    }
    {
        flag = 0;
        Keeper k;
        now = 1000;
        k.Step(false, now, mgr);
        now += 29000;
        CHECK(k.Step(false, now, mgr) == Keeper::kNone && flag == 0, "关了 29 秒：不碰");
        now += 2000;
        CHECK(k.Step(false, now, mgr) == Keeper::kTimeout && flag == 1, "关了 31 秒：拨回开");
        flag = 0;
        k.Step(false, now, mgr);
        now += 20000;
        flag = 1;
        k.Step(false, now, mgr);
        flag = 0;
        k.Step(false, now, mgr);
        now += 20000;
        CHECK(k.Step(false, now, mgr) == Keeper::kNone && flag == 0, "中间打开过：重新计时");
        k.Step(true, now, mgr);
        flag = 0;
        now += 60000;
        CHECK(!(k.Step(true, now, mgr) & Keeper::kTimeout) && flag == 0, "读盘的时间不算");
        CHECK(!(k.Step(false, now, mgr) & Keeper::kTimeout) && flag == 0, "读盘完从头计时");
    }
    {
        flag = 7;
        Keeper k;
        k.Step(false, now, mgr);
        CHECK(k.Step(true, now, mgr) == Keeper::kNone && flag == 7, "值不是 0 / 1：不认识，不写");
        std::uintptr_t none = 0;
        Keeper k2;
        CHECK(k2.Step(true, now, reinterpret_cast<std::uintptr_t>(&none)) == Keeper::kNone, "管理器还没建好：什么都不做");
        CHECK(earfix::State(0x10) == -1, "地址读不到：返回 -1");
    }
    {
        std::uint8_t on[16], off[16];
        std::memcpy(on, earfix::kOnBytes, 8);
        std::memcpy(off, earfix::kOffBytes, 8);
        const auto a = reinterpret_cast<std::uintptr_t>(on), b = reinterpret_cast<std::uintptr_t>(off);
        CHECK(earfix::Known(a, b), "原始字节：认得");
        on[0] = 0xE9;
        CHECK(!earfix::Known(a, b), "被别的模组改过：不认");
        CHECK(!earfix::Known(0x10, b), "读不到：不认");
    }
    std::printf(g_fail ? "earfix：%d 项失败\n" : "earfix：全部通过\n", g_fail);
    return g_fail ? 1 : 0;
}
