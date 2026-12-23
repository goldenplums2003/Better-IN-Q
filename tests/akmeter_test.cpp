// 底层电平计（akmeter）的测试：按反汇编认出来的偏移搭一套假的 Wwise 结构（声音、PBI、连接、总线、设备），
// 直接喂各个取样函数，看量出来的数和写出来的行。
#include "akmeter.h"

#include <windows.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

static int g_fail = 0;
#define CHECK(cond, ...) do { if (cond) std::printf("  ok   " __VA_ARGS__); \
    else { std::printf("  FAIL " __VA_ARGS__); ++g_fail; } std::printf("\n"); } while (0)

static std::uint32_t g_now = 1000;
static std::uint32_t Now() { return g_now; }
static std::vector<std::string> g_lines;
static void Line(const std::string& s) { g_lines.push_back(s); }

struct Mem {   // 一块清零的假内存，按偏移写
    std::vector<unsigned char> b;
    explicit Mem(std::size_t n) : b(n + 16) {}
    template <class T> void Put(int off, T v) { std::memcpy(b.data() + off, &v, sizeof(v)); }
    void* p(int off = 0) { return b.data() + off; }
};

static std::vector<std::string> Split(const std::string& s)
{
    std::vector<std::string> f;
    std::stringstream ss(s);
    for (std::string x; std::getline(ss, x, '\t');) f.push_back(x);
    return f;
}
static std::vector<std::string> Find(const char* kind, int nth = 0)
{
    for (const std::string& l : g_lines) {
        const auto f = Split(l);
        if (f.size() > 1 && f[1] == kind && nth-- == 0) return f;
    }
    return {};
}
static int CountKind(const char* kind)
{
    int n = 0;
    for (const std::string& l : g_lines) {
        const auto f = Split(l);
        n += f.size() > 1 && f[1] == kind;
    }
    return n;
}
static bool Near(const std::vector<std::string>& f, std::size_t i, double want, double eps = 0.11)
{
    return i < f.size() && std::fabs(std::atof(f[i].c_str()) - want) <= eps;
}

// 一套声音：节点、注册对象、射线、一条直达连接、一条辅助连接
struct FakeVoice {
    Mem v{0x700}, c{0x300}, node{0x40}, inst{0x40}, obj{0x100}, rays{0x4C}, dry{0xB0}, aux{0xB0}, mat{0x100}, st{0x60};
    std::vector<float> pcm = std::vector<float>(2 * 256);
    FakeVoice(std::uint32_t pid, std::uint32_t nodeId, Mem& bus, Mem& auxBus)
    {
        node.Put<std::uint32_t>(0x10, nodeId);
        inst.Put<std::uint32_t>(0x10, 777u);
        c.Put<std::uint32_t>(0x1B0, pid);
        c.Put<void*>(0x130, node.p());
        c.Put<void*>(0x1C8, inst.p());
        c.Put<void*>(0x28, obj.p());       // 参数块在 +18，对象指针是参数块 +10
        c.Put<float>(0x18 + 0x60, -3.f);   // 音量 dB
        c.Put<float>(0x18 + 0x64, 1.f);    // 淡变
        c.Put<float>(0x18 + 0x68, 50.f);   // 音高
        v.Put<void*>(0x10, c.p(0x18));
        v.Put<void*>(0x20, rays.p());
        v.Put<std::uint32_t>(0x28, 1u);
        rays.Put<float>(0, 500.f);
        rays.Put<float>(0x34, 0.5f);
        rays.Put<unsigned char>(0x44, 1);
        obj.Put<unsigned char>(0x68, 51);  // 遮挡 20%
        obj.Put<unsigned char>(0x70, 255); // 闭塞 100%
        obj.Put<unsigned char>(0x69, 200); // 1 号听者：不在掩码里，不算
        v.Put<float>(0x3C0, 10.f);
        v.Put<float>(0x3C4, 30.f);
        v.Put<void*>(0x40, dry.p());
        dry.Put<void*>(0x40, aux.p());
        dry.Put<void*>(0x50, bus.p());
        dry.Put<float>(0x90, 0.25f);
        dry.Put<float>(0x14, 0.5f);
        dry.Put<float>(0x1C, 1.f);
        dry.Put<std::uint32_t>(0x94, 2u);
        dry.Put<void*>(0x38, mat.p());
        mat.Put<float>(5 * 4, 0.8f);
        aux.Put<void*>(0x50, auxBus.p());
        aux.Put<float>(0x90, 0.1f);
        aux.Put<std::uint32_t>(0x98, 2u);
        st.Put<void*>(0, pcm.data());
        st.Put<std::uint32_t>(8, 2u);
        st.Put<std::uint16_t>(0x10, 256);
        st.Put<std::uint16_t>(0x12, 256);
        st.Put<std::uint32_t>(0x38, 0x2Du);
    }
    void Peak(float a)
    {
        std::fill(pcm.begin(), pcm.end(), 0.f);
        pcm[300] = -a;   // 第二个声道
    }
};

static void PutBuf(Mem& m, int off, float* data, std::uint32_t ch, std::uint16_t frames, std::uint16_t valid)
{
    m.Put<void*>(off, data);
    m.Put<std::uint32_t>(off + 8, ch);
    m.Put<std::uint16_t>(off + 0x10, frames);
    m.Put<std::uint16_t>(off + 0x12, valid);
}

int main()
{
    void *voiceHead = nullptr, *pbiHead = nullptr, *devHead = nullptr;
    float thr = 0.0001f;
    akmeter::Init(Now, Line);
    akmeter::test::Globals(&voiceHead, &pbiHead, &devHead, &thr);

    // 总线 2001（上级 2002，6 声道）、辅助总线 3001
    Mem bus(0x340), up(0x340), auxBus(0x340), ctx(0x40), upCtx(0x40), auxCtx(0x40), fx(0x200), fxState(0x200);
    ctx.Put<std::uint32_t>(0x10, 2001u);
    upCtx.Put<std::uint32_t>(0x10, 2002u);
    auxCtx.Put<std::uint32_t>(0x10, 3001u);
    bus.Put<void*>(0x88, ctx.p());
    up.Put<void*>(0x88, upCtx.p());
    auxBus.Put<void*>(0x88, auxCtx.p());
    bus.Put<void*>(0x2E0, up.p());
    bus.Put<std::uint32_t>(0xB0, 6u);
    auxBus.Put<std::uint32_t>(0xB0, 2u);
    bus.Put<float>(0xE0, -12.f);
    bus.Put<float>(0xE8, -2.f);
    fx.Put<std::uint64_t>(0, 0x143B38F90ull);
    fx.Put<void*>(0x58, fxState.p());
    fxState.Put<std::uint32_t>(0, 0x11223344u);
    bus.Put<void*>(0x158, fx.p());

    // 一个声音正常放 10 帧：8 帧出波形，2 帧转成虚拟（其间不混音）
    auto play = [&](FakeVoice& f, float peak, int frames, int virt) {
        voiceHead = f.v.p();
        f.Peak(peak);
        for (int i = 0; i < frames; ++i) {
            const bool vv = i < virt;
            f.v.Put<unsigned char>(0x109, vv ? 0 : 1);   // 位 0 = 真的在放
            f.dry.Put<std::uint32_t>(0x9C, vv ? 6u : 0u);
            f.aux.Put<std::uint32_t>(0x9C, vv ? 6u : 2u);
            if (!vv) akmeter::test::VoiceRan(f.v.p(), f.st.p());
            akmeter::test::FrameEnd();
            g_now += 21;
        }
        voiceHead = nullptr;
        akmeter::test::FrameEnd();   // 不在链表里了：结束
        g_now += 21;
        akmeter::Tick();
    };
    FakeVoice a(42, 5005, bus, auxBus);
    pbiHead = a.c.p();
    a.c.Put<unsigned char>(0x246, 8);     // 超出数量上限
    play(a, 0.5f, 10, 2);
    pbiHead = nullptr;
    a.c.Put<unsigned char>(0x246, 0);
    {
        const auto f = Find("V");
        CHECK(CountKind("V") == 1 && f.size() == 37, "放完写一行 V，37 列（%zu）", f.size());
        CHECK(f.size() == 37 && f[2] == "42" && f[3] == "5005" && f[4] == "777", "播放 ID、声音节点、点名的节点");
        CHECK(f.size() == 37 && f[5] == "189" && f[6] == "10" && f[7] == "8" && f[8] == "2" && f[9] == "2",
              "时长 189 毫秒、10 帧、8 帧出波形、2 帧虚拟、2 帧不可闻");
        CHECK(f.size() == 37 && f[10] == "0" && f[11] == "0" && f[12] == "0" && f[13] == "0", "没有静音、断流、失败、坏样本");
        CHECK(Near(f, 14, -6.02) && Near(f, 15, -18.06) && Near(f, 16, -12.04), "波形 -6、送出 -18、混音 -12 dB");
        CHECK(Near(f, 18, -20.0) && Near(f, 19, 20 * std::log10(0.4)), "辅助 -20 dB，声像 0.8×0.5");
        CHECK(Near(f, 20, -3) && Near(f, 21, -3) && Near(f, 22, 1) && Near(f, 23, -6.02), "节点音量、淡变、射线增益");
        CHECK(Near(f, 24, 500) && Near(f, 25, 500) && Near(f, 26, 20) && Near(f, 27, 100), "距离 500，遮挡 20，闭塞 100（别的听者不算）");
        CHECK(Near(f, 28, 30) && Near(f, 29, 30) && Near(f, 30, 0) && Near(f, 31, 50), "低通取当前和目标里大的，高通、音高");
        CHECK(f.size() == 37 && f[32] == "8" && f[33] == "2" && f[34] == "2" && f[35] == "2001" && Near(f, 36, -12),
              "超限标志、2 条连接、2 声道、直达总线 2001、累计增益 -12");
    }

    // 断流、解码失败、几乎全零、NaN
    FakeVoice b(43, 6006, bus, auxBus);
    voiceHead = b.v.p();
    const std::uint32_t res[] = {0x2B, 2, 0x2D, 0x2D};
    for (int i = 0; i < 4; ++i) {
        b.st.Put<std::uint32_t>(0x38, res[i]);
        b.Peak(0.f);
        if (i == 3) b.pcm[7] = std::numeric_limits<float>::quiet_NaN(), b.pcm[511] = std::numeric_limits<float>::infinity();
        akmeter::test::VoiceRan(b.v.p(), b.st.p());
        akmeter::test::FrameEnd();
        g_now += 21;
    }
    voiceHead = nullptr;
    akmeter::test::FrameEnd();
    akmeter::Tick();
    {
        const auto f = Find("V", 1);
        CHECK(f.size() == 37 && f[7] == "2" && f[10] == "2" && f[11] == "1" && f[12] == "1" && f[13] == "2",
              "断流 1、失败 1、静音 2、坏样本 2（NaN 和无穷大）");
        const auto n = Find("n");
        CHECK(n.size() == 5 && n[2] == "voice" && n[3] == "6006" && n[4] == "2", "坏样本第一次出现就写一行 n");
        CHECK(akmeter::TakeAlarm() && !akmeter::TakeAlarm(), "坏样本触发自动快照，问过就清");
    }

    // 同一个节点响过三次以后，突然轻了：写 ~，原因按信号断在哪一步给
    for (int i = 0; i < 3; ++i) {
        FakeVoice g(100 + i, 7007, bus, auxBus);
        play(g, 0.5f, 10, 0);
    }
    CHECK(CountKind("~") == 0 && !akmeter::TakeAlarm(), "正常响的不报");
    {
        FakeVoice g(110, 7007, bus, auxBus);
        g.dry.Put<float>(0x90, 0.0005f);
        play(g, 0.5f, 10, 0);
        FakeVoice h(111, 7007, bus, auxBus);
        play(h, 0.0001f, 10, 0);
        FakeVoice k(112, 7007, bus, auxBus);
        play(k, 0.5f, 10, 10);
        FakeVoice far1(113, 7007, bus, auxBus);
        far1.rays.Put<float>(0, 9000.f);
        far1.dry.Put<float>(0x90, 0.0005f);
        play(far1, 0.5f, 10, 0);
    }
    {
        const auto x = Find("~"), y = Find("~", 1), z = Find("~", 2);
        CHECK(x.size() == 7 && x[2] == "110" && x[6] == "混音音量低", "波形正常但混音音量低");
        CHECK(y.size() == 7 && y[2] == "111" && y[6] == "解码没声", "解码出来就没声");
        CHECK(z.size() == 7 && z[2] == "112" && z[6] == "虚拟声音", "整段都是虚拟声音");
        CHECK(CountKind("~") == 3, "离得远而变轻的不报");
        CHECK(akmeter::TakeAlarm(), "可疑的触发自动快照");
    }

    // 总线：进效果器 0.5，出来 0.05，2 秒一行；设备同理
    g_lines.clear();
    std::vector<float> in(6 * 128, 0.5f), out(6 * 128, 0.05f);
    Mem ob(0x40), dev(0xC0), sinkObj(0x40);
    PutBuf(bus, 0xA8, in.data(), 6, 128, 128);
    PutBuf(ob, 0, out.data(), 6, 128, 128);
    dev.Put<std::uint32_t>(0x18, 3u);
    dev.Put<float>(0x9C, 0.5f);
    dev.Put<void*>(0x90, sinkObj.p());
    devHead = dev.p();
    g_now = 20000;
    akmeter::test::Reset();
    akmeter::Tick();
    for (int i = 0; i < 120; ++i) {
        akmeter::test::BusIn(bus.p());
        akmeter::test::BusOut(bus.p(), ob.p());
        akmeter::test::DevOut(dev.p(), ob.p());
        akmeter::test::FrameEnd();
        g_now += 21;
        akmeter::Tick();
    }
    {
        const auto c = Find("c"), d = Find("d"), u = Find("u");
        CHECK(c.size() == 14 && c[2] == "2001" && Near(c, 5, -6.02) && Near(c, 6, -6.02) && Near(c, 7, -26.02) && Near(c, 8, -26.02),
              "总线 2001：入峰、入均 -6，出峰、出均 -26 dB");
        CHECK(Near(c, 9, -2) && Near(c, 10, -12) && c.size() == 14 && c[11] == "0" && c[12] == "0", "自身 -2、累计 -12、没有坏样本");
        CHECK(d.size() == 11 && d[2] == "3" && Near(d, 5, -26.02) && Near(d, 8, 0.5) && d[9] == "0" && d[10] == "6", "设备 3：电平、音量、6 声道");
        CHECK(u.size() == 12 && std::atoi(u[2].c_str()) >= 90 && std::atoi(u[2].c_str()) <= 100, "引擎状态：2 秒约 95 帧（%s）",
              u.size() > 2 ? u[2].c_str() : "?");
    }
    // 总线里冒出 NaN：立刻记，只记一次
    in[5] = std::numeric_limits<float>::quiet_NaN();
    akmeter::test::BusIn(bus.p());
    akmeter::test::BusIn(bus.p());
    akmeter::Tick();
    CHECK(CountKind("n") == 1 && Find("n").size() == 5 && Find("n")[2] == "busin" && Find("n")[3] == "2001", "总线里第一次出现坏样本：写一行 n");

    g_lines.clear();
    akmeter::Snapshot(true);
    {
        const auto t = Find("=T"), f = Find("=F"), c = Find("=c"), d = Find("=D");
        CHECK(t.size() == 12 && t[3] == "2001" && t[4] == "2002" && t[5] == "6" && t[11].find(":143b38f90:") != std::string::npos,
              "快照：总线、上级、声道、效果器");
        CHECK(f.size() >= 7 && f[2] == "2001" && f[3] == "0" && f[5] == "143b38f90" && f[7].compare(0, 13, "+58:44332211") == 0,
              "快照：效果器实例内存，指针指向的内容也带上");
        CHECK(c.size() == 4 && c[2] == "2001" && c[3].find("-6/-26 ") != std::string::npos, "快照：最近 16 秒每格的入 / 出电平");
        CHECK(d.size() == 8 && Near(d, 5, 0.5), "快照：输出设备");
    }

    // 开销：60 个声音 × 2 声道 × 512 采样 + 30 条总线 × 8 声道 × 512 采样 = 一帧的量
    {
        std::vector<float> big(8 * 512, 0.1f);
        Mem bb(0x340);
        bb.Put<void*>(0x88, ctx.p());
        PutBuf(bb, 0xA8, big.data(), 8, 512, 512);
        LARGE_INTEGER f, a0, a1;
        ::QueryPerformanceFrequency(&f);
        ::QueryPerformanceCounter(&a0);
        for (int i = 0; i < 100; ++i)
            for (int k = 0; k < 75; ++k) akmeter::test::BusIn(bb.p());
        ::QueryPerformanceCounter(&a1);
        const double us = (a1.QuadPart - a0.QuadPart) * 1e6 / f.QuadPart / 100;
        CHECK(us < 1000, "一帧的取样约 %.0f 微秒（一帧有一两万微秒）", us);
    }

    std::printf(g_fail ? "akmeter_test：%d 项失败\n" : "akmeter_test：全部通过\n", g_fail);
    return g_fail ? 1 : 0;
}
