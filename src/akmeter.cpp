// ============================================================================
//  akmeter.cpp —— 音效诊断的底层电平计（做什么、输出什么见 akmeter.h）
//
//  结构偏移都是反汇编 15.23.00 认的。装之前每个取样点先核对原始字节，不符就不装那一处。
// ============================================================================
#include "akmeter.h"
#include "lang.h"

#include <windows.h>

#include <emmintrin.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <vector>

#include "hook.h"

namespace akmeter {
namespace {

// ---- 全局变量（测试时换成假的）----
struct Globals {
    std::uintptr_t voiceHead = 0x1451F3E28;   // [ ] = 在播声音链表头（下一个在 +110）
    std::uintptr_t pbiHead = 0x1451F38C8;     // [ ] = 所有 PBI 的链表头（下一个在 +168）
    std::uintptr_t devHead = 0x1451F3D68;     // [ ] = 输出设备链表头（下一个在 +8）
    std::uintptr_t threshold = 0x144BF8370;   // 可闻门槛（线性）
    bool real = true;                         // 其余全局变量只有真游戏里才读
} g_g;
constexpr std::uintptr_t kAudioMgr = 0x1451F3738;    // [ ] = CAkAudioMgr 单例
constexpr std::uintptr_t kGlobalCs = 0x1451F3748;    // Wwise 全局锁：声音线程整帧拿着
constexpr std::uintptr_t kFrameLen = 0x144BF809C;    // u16：一帧多少采样
constexpr std::uintptr_t kMaster = 0x1451F3D50;      // f32 × 2：主音量（现在、下一帧）
constexpr std::uintptr_t kSuspend = 0x1451F3D36;     // u8：引擎挂起
constexpr std::uintptr_t kPoolArr = 0x1451F3578;     // [ ] = 内存池数组，每格 0x70，+64 已用
constexpr std::uintptr_t kPoolN = 0x1451F3570;
constexpr std::uintptr_t kPoolDef = 0x144BF8070;     // 默认池编号
constexpr std::uintptr_t kPoolLow = 0x144BF8368;     // 底层引擎池编号

Clock g_clock = nullptr;
Sink g_sink = nullptr;
LARGE_INTEGER g_qpf{};

template <class T>
inline T At(std::uintptr_t a)
{
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof(T));
    return v;
}
bool ReadMem(std::uintptr_t a, void* buf, std::size_t n)
{
    SIZE_T got = 0;
    return a > 0x10000 && ::ReadProcessMemory(::GetCurrentProcess(), reinterpret_cast<const void*>(a), buf, n, &got) && got == n;
}
template <class T>
T Safe(std::uintptr_t a, T def = T())
{
    T v;
    return ReadMem(a, &v, sizeof(v)) ? v : def;
}

// ---------------------------------------------------------------------------
//  量一块缓冲（浮点、按声道分块）
// ---------------------------------------------------------------------------
struct Level {
    float peak = 0;
    double sq = 0;
    std::uint32_t n = 0;     // 采样数（各声道合计）
    std::uint32_t bad = 0;   // NaN、无穷大或大得离谱的个数
};

Level Measure(std::uintptr_t buf)
{
    Level r;
    const float* data = At<const float*>(buf);
    const std::uint32_t ch = std::min<std::uint32_t>(At<std::uint32_t>(buf + 8) & 0xFF, 32);
    const std::uint32_t stride = At<std::uint16_t>(buf + 0x10), valid = std::min<std::uint32_t>(At<std::uint16_t>(buf + 0x12), stride);
    if (!data || !ch || !valid) return r;
    const __m128 absMask = _mm_castsi128_ps(_mm_set1_epi32(0x7FFFFFFF)), lim = _mm_set1_ps(1e6f);
    __m128 mx = _mm_setzero_ps(), sq = _mm_setzero_ps();
    __m128i okN = _mm_setzero_si128();
    std::uint32_t tail = 0, vec = 0;
    float tmp[4];
    for (std::uint32_t c = 0; c < ch; ++c) {
        const float* p = data + (std::size_t)c * stride;
        std::uint32_t i = 0;
        for (; i + 4 <= valid; i += 4) {
            const __m128 a = _mm_and_ps(_mm_loadu_ps(p + i), absMask);
            const __m128 ok = _mm_cmple_ps(a, lim);   // NaN 比较为假
            const __m128 v = _mm_and_ps(a, ok);
            okN = _mm_sub_epi32(okN, _mm_castps_si128(ok));
            mx = _mm_max_ps(mx, v);
            sq = _mm_add_ps(sq, _mm_mul_ps(v, v));
        }
        vec += i;
        for (; i < valid; ++i) {
            float a = std::fabs(p[i]);
            if (!(a <= 1e6f)) {
                ++tail;
                continue;
            }
            r.peak = std::max(r.peak, a);
            r.sq += (double)a * a;
        }
    }
    _mm_storeu_ps(tmp, mx);
    for (float f : tmp) r.peak = std::max(r.peak, f);
    _mm_storeu_ps(tmp, sq);
    for (float f : tmp) r.sq += f;
    std::uint32_t okv[4];
    _mm_storeu_si128(reinterpret_cast<__m128i*>(okv), okN);
    r.bad = vec - (okv[0] + okv[1] + okv[2] + okv[3]) + tail;
    r.n = ch * valid;
    return r;
}

// ---------------------------------------------------------------------------
//  声音线程写的表
// ---------------------------------------------------------------------------
struct Voice {
    std::uint32_t pid, node, inst, t0, t1, seen;
    std::uint32_t frames, ran, virt, mute, silent, starve, fail, bad;
    float raw, out, mixHi, mixLo, aux, pan;
    float volHi, volLo, fade, ray, distLo, distHi, lpfLo, lpfHi, hpfHi, pitch;
    std::uint32_t bus;
    float busCum;
    std::uint8_t obs, occ, flags, conns, ch;
};
constexpr int kVoices = 1024;
Voice g_v[kVoices];
std::uintptr_t g_vk[kVoices];
int g_vn = 0;
std::uint32_t g_frame = 1;

template <class T, std::uint32_t N>
struct Ring {   // 声音线程写、主循环读
    T a[N];
    std::atomic<std::uint32_t> h{0}, t{0};
    std::atomic<std::uint32_t> lost{0};
    void Put(const T& v)
    {
        const std::uint32_t i = h.load(std::memory_order_relaxed);
        if (i - t.load(std::memory_order_acquire) >= N) {
            lost.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        a[i % N] = v;
        h.store(i + 1, std::memory_order_release);
    }
    bool Get(T& v)
    {
        const std::uint32_t i = t.load(std::memory_order_relaxed);
        if (i == h.load(std::memory_order_acquire)) return false;
        v = a[i % N];
        t.store(i + 1, std::memory_order_release);
        return true;
    }
};
Ring<Voice, 4096> g_done;
struct BadEvt {
    std::uint32_t t, where, id, n;   // where：0 voice 1 busin 2 busout 3 dev
};
Ring<BadEvt, 64> g_bad;

// 每 250 毫秒一格，留 64 格（16 秒）。主循环只读已经过去的格，声音线程不会再动它
constexpr std::uint32_t kCell = 250, kCells = 64;
struct Cell {
    std::uint32_t k;       // 第几个 250 毫秒
    std::uint16_t frames, act;
    float inPk, outPk;
    double inSq, outSq;
    std::uint32_t inN, outN;
    std::uint32_t badIn, badOut;
    float self, cum;       // 总线：自身 / 累计增益 dB；设备：主音量 / 设备音量（线性）
};
struct Track {
    std::atomic<std::uintptr_t> ptr{0};
    std::uint32_t id = 0, last = 0;
    std::uint32_t state = 0, ch = 0;
    bool badSaid = false;
    Cell c[kCells];
};
constexpr int kBuses = 192, kDevs = 4;
Track g_bus[kBuses], g_dev[kDevs];

struct Stat {
    std::uint32_t k, frames, voices, virt, pbi, over, hookUs, hookMax, low, def;
};
Stat g_stat[kCells];

Cell& CellOf(Track& t, std::uint32_t now)
{
    const std::uint32_t k = now / kCell;
    Cell& c = t.c[k % kCells];
    if (c.k != k) {
        std::memset(&c, 0, sizeof(c));
        c.k = k;
    }
    return c;
}
Stat& StatOf(std::uint32_t now)
{
    const std::uint32_t k = now / kCell;
    Stat& s = g_stat[k % kCells];
    if (s.k != k) {
        std::memset(&s, 0, sizeof(s));
        s.k = k;
    }
    return s;
}

struct Timed {   // 取样花了多久
    LARGE_INTEGER a;
    std::uint32_t now;
    explicit Timed(std::uint32_t n) : now(n) { ::QueryPerformanceCounter(&a); }
    ~Timed()
    {
        LARGE_INTEGER b;
        ::QueryPerformanceCounter(&b);
        const std::uint32_t us = (std::uint32_t)((b.QuadPart - a.QuadPart) * 1000000 / g_qpf.QuadPart);
        Stat& s = StatOf(now);
        s.hookUs += us;
        s.hookMax = std::max(s.hookMax, us);
    }
};

std::uint32_t BusId(std::uintptr_t b)
{
    if (const std::uintptr_t ctx = At<std::uintptr_t>(b + 0x88)) return At<std::uint32_t>(ctx + 0x10);
    return At<std::uint8_t>(b + 0x98) ? 0xFFFFFFFFu : 0u;
}

Track* TrackOf(Track* arr, int n, std::uintptr_t p, std::uint32_t id, std::uint32_t now)
{
    Track* free = nullptr;
    for (int i = 0; i < n; ++i) {
        const std::uintptr_t q = arr[i].ptr.load(std::memory_order_relaxed);
        if (q == p) {
            if (arr[i].id != id) {   // 同一块内存换成了别的总线
                arr[i].id = id;
                arr[i].badSaid = false;
                std::memset(arr[i].c, 0, sizeof(arr[i].c));
            }
            arr[i].last = now;
            return &arr[i];
        }
        if (!free && (!q || now - arr[i].last > 20000)) free = &arr[i];
    }
    if (!free) return nullptr;
    free->ptr.store(0, std::memory_order_relaxed);
    std::memset(free->c, 0, sizeof(free->c));
    free->id = id;
    free->badSaid = false;
    free->last = now;
    free->ptr.store(p, std::memory_order_release);
    return free;
}

void SayBad(Track& t, std::uint32_t where, std::uint32_t n, std::uint32_t now)
{
    if (t.badSaid) return;
    t.badSaid = true;
    g_bad.Put({now, where, t.id, n});
}

void EndVoice(int i)
{
    g_done.Put(g_v[i]);
    --g_vn;
    if (i != g_vn) {
        g_v[i] = g_v[g_vn];
        g_vk[i] = g_vk[g_vn];
    }
}

Voice* VoiceOf(std::uintptr_t pbi, std::uint32_t now)
{
    const std::uint32_t pid = At<std::uint32_t>(pbi + 0x1B0);
    for (int i = 0; i < g_vn; ++i) {
        if (g_vk[i] != pbi) continue;
        if (g_v[i].pid == pid) return &g_v[i];
        EndVoice(i);   // 同一块内存换了一次播放
        break;
    }
    if (g_vn >= kVoices) return nullptr;
    Voice& e = g_v[g_vn];
    std::memset(&e, 0, sizeof(e));
    g_vk[g_vn++] = pbi;
    e.pid = pid;
    // 只在新来的时候读一次，用不会崩的读法：点名的节点 Wwise 不加引用
    if (const std::uintptr_t s = At<std::uintptr_t>(pbi + 0x130)) e.node = Safe<std::uint32_t>(s + 0x10);
    if (const std::uintptr_t s = At<std::uintptr_t>(pbi + 0x1C8)) e.inst = Safe<std::uint32_t>(s + 0x10);
    e.t0 = now;
    e.mixLo = e.volLo = e.fade = e.distLo = e.lpfLo = 1e9f;
    e.volHi = -1e9f;
    return &e;
}

// 一个声音这一帧的参数（解码的和虚拟的都量），返回直达连接的混音音量
float SampleParams(Voice& e, std::uintptr_t v, bool withMatrix, float* panOut)
{
    const std::uintptr_t p = At<std::uintptr_t>(v + 0x10);
    e.flags |= At<std::uint8_t>(p - 0x18 + 0x246);
    const float vol = At<float>(p + 0x60), fade = At<float>(p + 0x64), pitch = At<float>(p + 0x68);
    e.volHi = std::max(e.volHi, vol);
    e.volLo = std::min(e.volLo, vol);
    e.fade = std::min(e.fade, fade);
    if (std::fabs(pitch) > std::fabs(e.pitch)) e.pitch = pitch;
    // 射线：距离和直达增益；遮挡、闭塞存在注册对象里，每个听者一个字节
    const std::uintptr_t rays = At<std::uintptr_t>(v + 0x20);
    const std::uint32_t nr = std::min<std::uint32_t>(At<std::uint32_t>(v + 0x28), 8);
    std::uint8_t mask = 0;
    for (std::uint32_t i = 0; rays && i < nr; ++i) {
        const std::uintptr_t r = rays + i * 0x4C;
        const float d = At<float>(r);
        e.ray = std::max(e.ray, At<float>(r + 0x34));
        e.distLo = std::min(e.distLo, d);
        e.distHi = std::max(e.distHi, d);
        mask |= At<std::uint8_t>(r + 0x44);
    }
    if (const std::uintptr_t o = At<std::uintptr_t>(p + 0x10)) {
        for (int i = 0; i < 8; ++i) {
            if (!(mask >> i & 1)) continue;
            e.obs = std::max(e.obs, At<std::uint8_t>(o + 0x68 + i));
            e.occ = std::max(e.occ, At<std::uint8_t>(o + 0x70 + i));
        }
    }
    const float lpf = std::max(At<float>(v + 0x3C0), At<float>(v + 0x3C4)), hpf = std::max(At<float>(v + 0x3D0), At<float>(v + 0x3D4));
    e.lpfLo = std::min(e.lpfLo, lpf);
    e.lpfHi = std::max(e.lpfHi, lpf);
    e.hpfHi = std::max(e.hpfHi, hpf);
    // 连接：直达（类型 0 或 4）和辅助
    float dry = 0, pan = 0;
    bool any = false, mute = true;
    int n = 0;
    for (std::uintptr_t c = At<std::uintptr_t>(v + 0x40); c && n < 32; c = At<std::uintptr_t>(c + 0x40), ++n) {
        const float mix = At<float>(c + 0x90);
        const std::uint32_t type = At<std::uint32_t>(c + 0x98), fl = At<std::uint32_t>(c + 0x9C);
        any = true;
        if ((fl & 6) != 6) mute = false;
        if (type & ~4u) {
            e.aux = std::max(e.aux, mix);
            continue;
        }
        const std::uintptr_t b = At<std::uintptr_t>(c + 0x50);
        if (mix >= dry || !e.bus) {
            dry = std::max(dry, mix);
            if (b) {
                e.bus = BusId(b);
                e.busCum = At<float>(b + 0xE0);
            }
        }
        if (withMatrix && b) {   // 声道矩阵：每个输入声道一行，行长 = 总线声道数凑到 4 的倍数
            const std::uintptr_t m = At<std::uintptr_t>(c + 0x38);
            const std::uint32_t cnt = ((At<std::uint8_t>(b + 0xB0) + 3u) & ~3u) * std::min<std::uint32_t>(At<std::uint32_t>(c + 0x94), 16);
            float mm = 0;
            for (std::uint32_t i = 0; m && i < std::min<std::uint32_t>(cnt, 512); ++i) mm = std::max(mm, std::fabs(At<float>(m + 4 * i)));
            pan = std::max(pan, mm * At<float>(c + 0x14) * At<float>(c + 0x1C));
        }
    }
    e.conns = std::max<std::uint8_t>(e.conns, (std::uint8_t)n);
    e.mixHi = std::max(e.mixHi, dry);
    e.mixLo = std::min(e.mixLo, dry);
    if (panOut) *panOut = pan;
    if (!any || mute) ++e.mute;
    return dry;
}

// 出波形的那一帧：参数在 OnFrame 里还会再量一次（帧数只在那里加），这里只取波形相关的
void VoiceRan(std::uintptr_t v, std::uintptr_t st)
{
    const std::uint32_t now = g_clock();
    Timed tm(now);
    const std::uintptr_t p = At<std::uintptr_t>(v + 0x10);
    if (!p) return;
    Voice* e = VoiceOf(p - 0x18, now);
    if (!e) return;
    e->seen = g_frame;
    e->t1 = now;
    const std::uint32_t res = At<std::uint32_t>(st + 0x38);
    if (res == 2) ++e->fail;
    else if (res == 0x2B) ++e->starve;
    const Level l = (res == 0x2D || res == 0x11) ? Measure(st) : Level();
    if (!l.n) return;
    ++e->ran;
    e->ch = (std::uint8_t)(At<std::uint32_t>(st + 8) & 0xFF);
    if (l.bad) {
        if (!e->bad) g_bad.Put({now, 0, e->node, l.bad});
        e->bad += l.bad;
    }
    if (l.peak < 1e-5f) ++e->silent;
    e->raw = std::max(e->raw, l.peak);
    const std::uint32_t muteWas = e->mute;
    float pan = 0;
    const float dry = SampleParams(*e, v, true, &pan);
    e->mute = muteWas;
    e->pan = std::max(e->pan, pan);
    e->out = std::max(e->out, l.peak * dry);
}

void FrameEnd()
{
    const std::uint32_t now = g_clock();
    std::uint32_t nv = 0, virt = 0, pbi = 0, over = 0;
    {
        Timed tm(now);
        for (std::uintptr_t v = At<std::uintptr_t>(g_g.voiceHead); v && nv < 4096; v = At<std::uintptr_t>(v + 0x110)) {
            ++nv;
            const std::uintptr_t p = At<std::uintptr_t>(v + 0x10);
            const bool isVirt = !(At<std::uint8_t>(v + 0x109) & 1);   // 位 0 = 真的在放（12-23 实测：为 1 的都在解码，为 0 的都没有）
            virt += isVirt;
            if (!p) continue;
            Voice* e = VoiceOf(p - 0x18, now);
            if (!e) continue;
            e->seen = g_frame;
            e->t1 = now;
            ++e->frames;
            e->virt += isVirt;
            SampleParams(*e, v, false, nullptr);
        }
        for (std::uintptr_t c = At<std::uintptr_t>(g_g.pbiHead); c && pbi < 8192; c = At<std::uintptr_t>(c + 0x168)) {
            ++pbi;
            if (At<std::uint8_t>(c + 0x246) & 0x28) ++over;
        }
        for (int i = g_vn - 1; i >= 0; --i)
            if (g_v[i].seen != g_frame) EndVoice(i);
        ++g_frame;
    }
    Stat& s = StatOf(now);
    ++s.frames;
    s.voices = std::max(s.voices, nv);
    s.virt = std::max(s.virt, virt);
    s.pbi = std::max(s.pbi, pbi);
    s.over = std::max(s.over, over);
    if (g_g.real) {
        const std::uintptr_t arr = At<std::uintptr_t>(kPoolArr);
        const std::uint32_t cap = At<std::uint32_t>(kPoolN), lo = At<std::uint32_t>(kPoolLow), de = At<std::uint32_t>(kPoolDef);
        if (arr && lo < cap) s.low = std::max(s.low, At<std::uint32_t>(arr + lo * 0x70 + 0x64));
        if (arr && de < cap) s.def = std::max(s.def, At<std::uint32_t>(arr + de * 0x70 + 0x64));
    }
}

void BusIn(std::uintptr_t b)
{
    const std::uint32_t now = g_clock();
    Timed tm(now);
    Track* t = TrackOf(g_bus, kBuses, b, BusId(b), now);
    if (!t) return;
    Cell& c = CellOf(*t, now);
    ++c.frames;
    const Level l = Measure(b + 0xA8);
    c.inPk = std::max(c.inPk, l.peak);
    c.inSq += l.sq;
    c.inN += l.n;
    if (l.bad) {
        c.badIn += l.bad;
        SayBad(*t, 1, l.bad, now);
    }
}
void BusOut(std::uintptr_t b, std::uintptr_t buf)
{
    const std::uint32_t now = g_clock();
    Timed tm(now);
    Track* t = TrackOf(g_bus, kBuses, b, BusId(b), now);
    if (!t || !buf) return;
    Cell& c = CellOf(*t, now);
    const Level l = Measure(buf);
    c.outPk = std::max(c.outPk, l.peak);
    c.outSq += l.sq;
    c.outN += l.n;
    if (l.n) ++c.act;
    c.self = At<float>(b + 0xE8);
    c.cum = At<float>(b + 0xE0);
    t->state = At<std::uint32_t>(b + 0x2D8);
    if (l.bad) {
        c.badOut += l.bad;
        SayBad(*t, 2, l.bad, now);
    }
}
void DevOut(std::uintptr_t dev, std::uintptr_t buf)
{
    const std::uint32_t now = g_clock();
    Timed tm(now);
    Track* t = TrackOf(g_dev, kDevs, dev, At<std::uint32_t>(dev + 0x18), now);
    if (!t || !buf) return;
    Cell& c = CellOf(*t, now);
    ++c.frames;
    const Level l = Measure(buf);
    c.outPk = std::max(c.outPk, l.peak);
    c.outSq += l.sq;
    c.outN += l.n;
    if (l.n) ++c.act;
    c.self = g_g.real ? At<float>(kMaster + 4) : 1.f;
    c.cum = At<float>(dev + 0x9C);
    t->ch = At<std::uint32_t>(buf + 8);
    if (l.bad) {
        c.badOut += l.bad;
        SayBad(*t, 3, l.bad, now);
    }
}

// ---- 钩子入口 ----
void OnVoice(hook::Ctx* c) { VoiceRan(c->rbx, c->rbp - 0x59); }        // RunVPL 刚返回：rbx = 声音，[rbp-59] = 状态
void OnFrame(hook::Ctx*) { FrameEnd(); }                               // 所有声音都混进总线了，准备处理总线
void OnBusIn(hook::Ctx* c) { BusIn(c->rcx); }                          // 总线取缓冲：进效果器之前
void OnBusOut(hook::Ctx* c) { BusOut(c->rdi, At<std::uintptr_t>(c->r12)); }   // 过完效果器：[r12] = 输出缓冲
void OnDev(hook::Ctx* c) { DevOut(c->rcx, c->rdx); }                   // 送设备

struct Site {
    const char* name;
    std::uintptr_t at;
    std::size_t len;
    hook::Handler h;
    std::uint8_t want[8];
    bool done;
};
Site g_sites[] = {
    {"声音", 0x14290FF6B, 8, OnVoice, {0x83, 0x7D, 0xDF, 0x2E, 0x48, 0x8B, 0x4D, 0xE7}, false},
    {"每帧", 0x14290F9F0, 5, OnFrame, {0x48, 0x89, 0x5C, 0x24, 0x18}, false},
    {"总线入", 0x142949850, 8, OnBusIn, {0x40, 0x57, 0x41, 0x54, 0x48, 0x83, 0xEC, 0x38}, false},
    {"总线出", 0x142949A5C, 8, OnBusOut, {0x49, 0x8B, 0x04, 0x24, 0x4C, 0x8B, 0x40, 0x20}, false},
    {"设备", 0x14290A5D0, 5, OnDev, {0x48, 0x89, 0x5C, 0x24, 0x08}, false},
};
bool g_settled = false, g_allOk = false;

// ---------------------------------------------------------------------------
//  主循环这边
// ---------------------------------------------------------------------------
std::string F(const char* fmt, ...) __attribute__((format(gnu_printf, 1, 2)));
std::string F(const char* fmt, ...)
{
    char b[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    return b;
}
double Db(double x) { return x > 1e-10 ? 20.0 * std::log10(x) : -200.0; }
double RmsDb(double sq, double n) { return n > 0 ? Db(std::sqrt(sq / n)) : -200.0; }
float Unset(float v) { return std::fabs(v) >= 1e9f ? 0.f : v; }

bool g_alarm = false;
std::uint32_t g_nextWin = 0;   // 下一个要写的 2 秒窗口（以 250 毫秒格计）
constexpr std::uint32_t kWin = 8;

// 同一个节点平时有多响（送出电平的最大值）：明显比平时轻就写一行 ~
struct Usual {
    std::uint32_t n;
    double best;      // dB
    float dist;       // 那一次最近的距离
};
std::unordered_map<std::uint32_t, Usual> g_usual;
int g_suspects = 0;

void WriteVoice(const Voice& e)
{
    g_sink(F("%u\tV\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u"
             "\t%.1f\t%.1f\t%.1f\t%.1f\t%.1f\t%.1f\t%.1f\t%.1f\t%.3g\t%.1f"
             "\t%.0f\t%.0f\t%.0f\t%.0f\t%.0f\t%.0f\t%.0f\t%.0f\t%x\t%u\t%u\t%u\t%.1f",
             e.t0, e.pid, e.node, e.inst, e.t1 - e.t0, e.frames, e.ran, e.virt, e.mute, e.silent, e.starve, e.fail, e.bad, Db(e.raw),
             Db(e.out), Db(e.mixHi), Db(Unset(e.mixLo)), Db(e.aux), Db(e.pan), Unset(e.volHi), Unset(e.volLo), Unset(e.fade), Db(e.ray),
             Unset(e.distLo), e.distHi, e.obs / 2.55, e.occ / 2.55, Unset(e.lpfLo), e.lpfHi, e.hpfHi, e.pitch, e.flags, e.conns, e.ch,
             e.bus, e.busCum));
    if (!e.node || e.frames < 5) return;
    // 主动淡出、超出数量上限、离得远的不算；同一个节点至少正常响过三次才有得比
    const double out = Db(e.out);
    const float dist = Unset(e.distLo);
    if (g_usual.size() > 20000 && !g_usual.count(e.node)) return;
    Usual& u = g_usual[e.node];
    if (u.n >= 3 && u.best > -50 && out < u.best - 24 && dist < u.dist * 1.5f + 300 && !e.starve) {
        const char* why = e.bad ? "坏样本" : e.fail ? "解码失败" : e.virt * 2 > e.frames ? "虚拟声音" : e.raw < 1e-3f ? "解码没声" :
                          e.volHi < -60 ? "节点音量低" : Db(e.ray) < -40 ? "距离或遮挡" : e.lpfHi > 60 ? "低通" : "混音音量低";
        ++g_suspects;
        if (g_suspects <= 2000)
            g_sink(F("%u\t~\t%u\t%u\t%.1f\t%.1f\t%s", e.t1, e.pid, e.node, out, u.best, why));
        g_alarm = true;
    } else {
        ++u.n;
    }
    if (out > u.best || u.n <= 1) {
        u.best = u.n <= 1 ? out : std::max(u.best, out);
        u.dist = dist;
    }
}

bool SumTrack(const Track& t, std::uint32_t k0, Cell& s)
{
    std::memset(&s, 0, sizeof(s));
    for (std::uint32_t k = k0; k < k0 + kWin; ++k) {
        const Cell& c = t.c[k % kCells];
        if (c.k != k) continue;
        s.frames += c.frames;
        s.act += c.act;
        s.inPk = std::max(s.inPk, c.inPk);
        s.outPk = std::max(s.outPk, c.outPk);
        s.inSq += c.inSq;
        s.outSq += c.outSq;
        s.inN += c.inN;
        s.outN += c.outN;
        s.badIn += c.badIn;
        s.badOut += c.badOut;
        s.self = c.self;
        s.cum = c.cum;
    }
    return s.frames || s.act;
}

void WriteWindow(std::uint32_t k0)
{
    const std::uint32_t t = (k0 + kWin) * kCell;
    Stat s{};
    for (std::uint32_t k = k0; k < k0 + kWin; ++k) {
        const Stat& c = g_stat[k % kCells];
        if (c.k != k) continue;
        s.frames += c.frames;
        s.voices = std::max(s.voices, c.voices);
        s.virt = std::max(s.virt, c.virt);
        s.pbi = std::max(s.pbi, c.pbi);
        s.over = std::max(s.over, c.over);
        s.hookUs += c.hookUs;
        s.hookMax = std::max(s.hookMax, c.hookMax);
        s.low = std::max(s.low, c.low);
        s.def = std::max(s.def, c.def);
    }
    g_sink(F("%u\tu\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u", t, s.frames, s.voices, s.virt, s.pbi, s.over, s.hookUs, s.hookMax,
             s.low >> 10, s.def >> 10, g_done.lost.load(std::memory_order_relaxed)));
    Cell c;
    for (const Track& tr : g_dev) {
        if (!tr.ptr.load(std::memory_order_acquire) || !SumTrack(tr, k0, c)) continue;
        g_sink(F("%u\td\t%u\t%u\t%u\t%.1f\t%.1f\t%.3g\t%.3g\t%u\t%x", t, tr.id, c.frames, c.act, Db(c.outPk), RmsDb(c.outSq, c.outN),
                 c.self, c.cum, c.badOut, tr.ch));
    }
    for (const Track& tr : g_bus) {
        if (!tr.ptr.load(std::memory_order_acquire) || !SumTrack(tr, k0, c)) continue;
        if (c.inPk < 1e-4f && c.outPk < 1e-4f && !c.badIn && !c.badOut) continue;
        g_sink(F("%u\tc\t%u\t%u\t%u\t%.1f\t%.1f\t%.1f\t%.1f\t%.1f\t%.1f\t%u\t%u\t%u", t, tr.id, c.frames, c.act, Db(c.inPk),
                 RmsDb(c.inSq, c.inN), Db(c.outPk), RmsDb(c.outSq, c.outN), c.self, c.cum, c.badIn, c.badOut, tr.state));
    }
}

std::string Hex(const std::uint8_t* p, std::size_t n)
{
    while (n && !p[n - 1]) --n;   // 末尾的零不写
    static const char d[] = "0123456789abcdef";
    std::string s;
    s.reserve(n * 2);
    for (std::size_t i = 0; i < n; ++i) {
        s += d[p[i] >> 4];
        s += d[p[i] & 15];
    }
    return s.empty() ? "0" : s;
}

// 效果器实例：前 0xC0 字节，加上里面每个像指针的字段指向的 0x180 字节（延迟线、包络、参数都在那里）
void WriteFx(std::uint32_t bus, int slot, std::uintptr_t fx)
{
    std::uint8_t m[0xC0];
    if (!ReadMem(fx, m, sizeof(m))) return;
    std::uintptr_t vt;
    std::memcpy(&vt, m, 8);
    std::string s = F("%u\t=F\t%u\t%d\t%llx\t%llx\t", g_clock(), bus, slot, (unsigned long long)fx, (unsigned long long)vt) + Hex(m, sizeof(m));
    int n = 0;
    for (std::size_t o = 8; o + 8 <= sizeof(m) && n < 10; o += 8) {
        std::uintptr_t q;
        std::memcpy(&q, m + o, 8);
        if (q < 0x10000 || q > 0x7FFFFFFFFFFFull || (q & 3) || (q >= 0x140000000 && q < 0x146000000)) continue;
        std::uint8_t b[0x180];
        if (!ReadMem(q, b, sizeof(b))) continue;
        s += F("\t+%zx:", o) + Hex(b, sizeof(b));
        ++n;
    }
    g_sink(s);
}

} // namespace

void Init(Clock clock, Sink sink)
{
    g_clock = clock;
    g_sink = sink;
    ::QueryPerformanceFrequency(&g_qpf);
}

bool Install(std::string& info, bool& retry)
{
    info.clear();
    retry = false;
    if (g_settled) return g_allOk;
    if (!Safe<std::uintptr_t>(kAudioMgr)) {
        retry = true;
        info = Tr("Wwise 还没初始化");
        return false;
    }
    // 声音线程整帧拿着这把锁：拿到它，就没有线程正在执行要改的代码
    CRITICAL_SECTION* cs = reinterpret_cast<CRITICAL_SECTION*>(kGlobalCs);
    const ULONGLONG t0 = ::GetTickCount64();
    while (!::TryEnterCriticalSection(cs)) {
        if (::GetTickCount64() - t0 > 3000) {
            retry = true;
            info = Tr("拿不到 Wwise 的锁");
            return false;
        }
        ::Sleep(0);
    }
    g_allOk = true;
    for (Site& s : g_sites) {
        std::string why;
        const int r = hook::InstallCtxHookChain(s.at, s.len, s.h, s.want, s.len, why);
        s.done = r != 0;
        if (!s.done) g_allOk = false;
        if (r != 1) info += std::string(Tr(s.name)) + Tr("：") + why + Tr("；");
    }
    ::LeaveCriticalSection(cs);
    g_settled = true;
    if (info.empty()) info = Tr("已开启");
    return g_allOk;
}

void Tick()
{
    if (!g_clock) return;
    Voice e;
    while (g_done.Get(e)) WriteVoice(e);
    BadEvt b;
    static const char* const kWhere[] = {"voice", "busin", "busout", "dev"};
    while (g_bad.Get(b)) {
        g_sink(F("%u\tn\t%s\t%u\t%u", b.t, kWhere[b.where & 3], b.id, b.n));
        g_alarm = true;
    }
    const std::uint32_t k = g_clock() / kCell;
    if (!g_nextWin) g_nextWin = k / kWin * kWin;
    while (g_nextWin + kWin < k) {   // 多等一格，声音线程肯定写完了
        if (k - g_nextWin < kCells - 2) WriteWindow(g_nextWin);
        g_nextWin += kWin;
    }
}

bool TakeAlarm()
{
    const bool a = g_alarm;
    g_alarm = false;
    return a;
}

void Snapshot(bool detail)
{
    if (!g_clock) return;
    const std::uint32_t now = g_clock(), k = now / kCell;
    for (std::uintptr_t d = Safe<std::uintptr_t>(g_g.devHead), n = 0; d && n < 8; d = Safe<std::uintptr_t>(d + 8), ++n) {
        const std::uintptr_t sink = Safe<std::uintptr_t>(d + 0x90), fin = Safe<std::uintptr_t>(d + 0xA8);
        std::string s = F("%u\t=D\t%llx\t%llx\t%x\t%.3g\t%llx\t%x", now, (unsigned long long)d, Safe<unsigned long long>(d + 0x18),
                          Safe<std::uint32_t>(d + 0x20), Safe<float>(d + 0x9C), (unsigned long long)Safe<std::uintptr_t>(sink),
                          Safe<std::uint32_t>(fin + 8));
        if (g_g.real)
            s += F("\t%.3g\t%.3g\t%u\t%u", Safe<float>(kMaster + 4), Safe<float>(g_g.threshold), Safe<std::uint16_t>(kFrameLen),
                   Safe<std::uint8_t>(kSuspend));
        g_sink(s);
    }
    for (const Track& t : g_bus) {
        const std::uintptr_t b = t.ptr.load(std::memory_order_acquire);
        if (!b || now - t.last > 16000) continue;
        const std::uintptr_t ctx = Safe<std::uintptr_t>(b + 0x88);
        if (ctx && Safe<std::uint32_t>(ctx + 0x10) != t.id) continue;   // 已经销毁，内存换了别的用途
        if (!ctx && t.id && t.id != 0xFFFFFFFFu) continue;
        const std::uintptr_t up = Safe<std::uintptr_t>(b + 0x2E0);
        const std::uintptr_t upCtx = up ? Safe<std::uintptr_t>(up + 0x88) : 0;
        std::string s = F("%u\t=T\t%llx\t%u\t%u\t%x\t%u\t%x\t%.1f\t%.1f\t%u", now, (unsigned long long)b, t.id,
                          upCtx ? Safe<std::uint32_t>(upCtx + 0x10) : 0, Safe<std::uint32_t>(b + 0xB0), Safe<std::uint32_t>(b + 0x2D8),
                          Safe<std::uint8_t>(b + 0x2E8), Safe<float>(b + 0xE8), Safe<float>(b + 0xE0), Safe<std::uint32_t>(b + 0x2DC));
        std::uintptr_t fx[4];
        for (int i = 0; i < 4; ++i) {
            fx[i] = Safe<std::uintptr_t>(b + 0x158 + i * 0x38);
            if (fx[i])
                s += F("\t%llx:%llx:%x", (unsigned long long)fx[i], (unsigned long long)Safe<std::uintptr_t>(fx[i]),
                       Safe<std::uint8_t>(b + 0x168 + i * 0x38));
        }
        g_sink(s);
        if (!detail) continue;
        for (int i = 0; i < 4; ++i)
            if (fx[i]) WriteFx(t.id, i, fx[i]);
        // 最近 16 秒每格的入 / 出峰值（整数 dB）
        std::string c = F("%u\t=c\t%u\t", now, t.id);
        bool any = false;
        for (std::uint32_t i = kCells - 1; i >= 1; --i) {
            const Cell& q = t.c[(k - i) % kCells];
            if (k < i || q.k != k - i || (q.inPk < 1e-4f && q.outPk < 1e-4f)) {
                c += ". ";
                continue;
            }
            any = true;
            c += F("%.0f/%.0f ", Db(q.inPk), Db(q.outPk));
        }
        if (any) g_sink(c);
    }
}

// ---------------------------------------------------------------------------
namespace test {
void Globals(void** voiceHead, void** pbiHead, void** devHead, float* threshold)
{
    g_g.voiceHead = reinterpret_cast<std::uintptr_t>(voiceHead);
    g_g.pbiHead = reinterpret_cast<std::uintptr_t>(pbiHead);
    g_g.devHead = reinterpret_cast<std::uintptr_t>(devHead);
    g_g.threshold = reinterpret_cast<std::uintptr_t>(threshold);
    g_g.real = false;
}
void VoiceRan(void* voice, void* state)
{
    akmeter::VoiceRan(reinterpret_cast<std::uintptr_t>(voice), reinterpret_cast<std::uintptr_t>(state));
}
void BusIn(void* bus) { akmeter::BusIn(reinterpret_cast<std::uintptr_t>(bus)); }
void BusOut(void* bus, void* buffer)
{
    akmeter::BusOut(reinterpret_cast<std::uintptr_t>(bus), reinterpret_cast<std::uintptr_t>(buffer));
}
void DevOut(void* dev, void* buffer)
{
    akmeter::DevOut(reinterpret_cast<std::uintptr_t>(dev), reinterpret_cast<std::uintptr_t>(buffer));
}
void FrameEnd() { akmeter::FrameEnd(); }
void Reset()
{
    g_vn = 0;
    g_usual.clear();
    g_alarm = false;
    g_nextWin = 0;
}
} // namespace test

} // namespace akmeter
