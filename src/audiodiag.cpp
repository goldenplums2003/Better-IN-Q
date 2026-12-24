// ============================================================================
//  audiodiag.cpp —— 音效诊断（做什么见 audiodiag.h）
//
//  记录文件一行一条，制表符分隔，第一列是开记录后的毫秒数：
//    E  evt obj flags pid        PostEvent（pid 0 = 失败：Wwise 里没有这个事件，多半是它所在的音效库没加载）
//    X  pid obj evt ms d obs occ nr
//                                播放结束（ms = 从 PostEvent 到结束；evt、ms 为 - = 开始没记到）。后四列是这个对象结束时的
//                                空间参数：离 0 号听者多远（游戏坐标，- = 没设过位置）、对 0 号听者的遮挡 / 闭塞（0~1，
//                                - = 没设过）、对象级 RTPC 设过几个。声音「在播但听不见、发闷」就看这几列
//    J  pid obj evt ms 位置 听者位置 obs occ rtpc...
//                                按标记键时写出最近 256 次播放结束的完整空间参数（rtpc 是 id:值）
//    S  group state              SetState（全局）
//    W  group state obj          SetSwitch（同一对象同一组的值变了才记）
//    R  id value                 全局 RTPC（值变了才记）
//    T  trigger obj              PostTrigger
//    P  pid ms curve             StopPlayingID
//    A  obj                      StopAll（obj 为 - = 全部）
//    O  evt action obj           ExecuteActionOnEvent（action 0 停 1 暂停 2 恢复 3 打断 4 释放包络）
//    G  obj mask result          注册游戏对象
//    g  obj result               注销游戏对象
//    L  id akres size path       Wwise 加载音效库（akres 1 = 成功，-1 = 没拿到；path 是触发它的资源，- = 不是资源触发的）
//    U  id akres path            Wwise 卸载音效库
//    B  ok id ref path           音效库资源加载完（ok 0 = 失败；ref = 资源引用计数）
//    b  id ref path              音效库资源开始卸载
//    I  id 首偏移 末偏移 格数 段 wem path 字节
//                                库内存被改了（还加载着的库；偏移从库开头算，256 字节一格；段是首个变了的格所在的
//                                BKHD/DIDX/DATA/HIRC，在 DATA 里时 wem 是这一格碰到的声音 id，逗号隔开；字节是这一格
//                                现在的全部内容，和库文件一比就知道改了哪几个字节、改成了什么）。
//                                整块读不了时：I id - - 0 读不了 - path 地址
//    i  id 旧地址 新地址 path     库已经加载着，又用另一块内存加载了一次（Wwise 只加引用，继续读旧的那块）
//    D  type evt obj fill        指令队列已满，这条指令被丢掉（type 9 = 放音效）
//    Z  type evt obj why         指令出队时被跳过（why 1 = 已取消，2 = 游戏对象或事件 ID 无效）
//    M  slot obj value           平时从不调用的几个接口（调了就值得看）：36 按对象设听者掩码，50 / 52 按对象调音量，
//                                62 挂起引擎，63 恢复
//    ?  类别 ...                  这台机器的情况（系统、输出设备、模块、插件、音效模组），开局写一次；标记时补写新加载的模块
//    V c d u n ~  =T =F =D =c     底层电平计：每个声音、每条总线实际有多响，见 akmeter.h
//    C  key value                游戏状态变化：load 读盘 / scene 任务状态 / restart 插件重开步骤 / act 玩家动作 / quick 快速重置 /
//                                ear 近身听声开关（0 = 停在关，近身的声音按到镜头的距离衰减）
//    #  文字                      插件自己的事
//    !  n                        标记键
//    =? ...                      快照，见 Snapshot()
//  Wwise 的 id 都是名字的 FNV-1 散列，名字本身游戏里没有；对应关系靠音效库文件和前后文去认。
// ============================================================================
#include "audiodiag.h"

#include <windows.h>

#include <psapi.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include "akmeter.h"
#include "earfix.h"
#include "envinfo.h"
#include "game.h"
#include "hook.h"
#include "inq.h"
#include "log.h"

namespace audiodiag {
namespace {

using game::P;
using game::Rd;

// ---- 地址（游戏版本 15.23.00，静态分析得来）----
constexpr std::uintptr_t kLibVt = 0x14358F3E0;      // sWwiseLib 虚表：游戏对 AK::SoundEngine 包的一层
constexpr std::uintptr_t kLibPtr = 0x1451CC458;     // [ ] = sWwiseLib 单例
// 播放结束的处理函数（pid, 对象）。Wwise 回调进 sWwiseLib 的分派（1426D43F0），分派再调 sWwiseLib+38 里存的它。
// +38 游戏每帧都重设一遍，所以挂在函数本身
constexpr std::uintptr_t kEndHandler = 0x142652F60;
constexpr std::uintptr_t kLibCodeLo = 0x1426D3000;  // sWwiseLib 自己的函数都在这一段（之外的是基类的通用函数，不挂）
constexpr std::uintptr_t kLibCodeHi = 0x1426D6000;
constexpr std::uintptr_t kBankVt = 0x14357EFE0;     // rWwiseBank 虚表：+50 加载 +70 卸载
constexpr std::uintptr_t kMgrPtr = 0x1451C5938;     // [ ] = sWwiseManager 单例
constexpr std::uintptr_t kMtArrayVt = 0x142F0EFF8;  // MtArray 的虚表，用来认 sWwiseManager 里的表
constexpr std::uintptr_t kQueue = 0x144BF0CB0;      // 声音指令环形队列：+28 头 +2C 尾 +58 容量
constexpr std::uintptr_t kQueuePush = 0x142650C50;  // 入队（满了返回 false，调用方不看）
constexpr std::uintptr_t kQueueExec = 0x142650E50;  // 执行一条出队的指令（按类型调 sWwiseLib）
constexpr std::uintptr_t kAkLoadBank = 0x1428B8110;    // AK::SoundEngine::LoadBank(内存, 大小, &id)
constexpr std::uintptr_t kAkUnloadBank = 0x1428BE910;  // AK::SoundEngine::UnloadBank(id, 内存, nullptr)
constexpr std::uintptr_t kAkPoolCount = 0x1451F3570;   // Wwise 内存池数组的格数（游戏里是 200），+4 是在用的个数
constexpr std::uintptr_t kAkPoolArray = 0x1451F3578;   // [ ] = 内存池数组，每格 0x70：+0 非 0 = 在用，+64 已用字节，+68 池大小
// sWwiseManager 里的 12 张表（MtArray：+8 长度，+18 数据）。+F0 那张的元素自己还带一张表（+30 长度）
constexpr std::uint32_t kMgrArrays[] = {0x68, 0xB0, 0xD0, 0xF0, 0x138, 0x180, 0x1C8, 0x210, 0x258, 0x2A0, 0x2E8, 0x330};

// 核对用的原始字节：两个包装函数（我们直接调 Wwise 拿错误码，要确认包装里没别的事），两个挂钩点
constexpr std::uint8_t kLoadBankWrap[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x49, 0x8B, 0xC0, 0xC7, 0x44, 0x24, 0x20, 0xFF,
                                          0xFF, 0xFF, 0xFF, 0x48, 0x8B, 0xCA, 0x4C, 0x8D, 0x44, 0x24, 0x20, 0x8B, 0xD0, 0x49,
                                          0x8B, 0xD9, 0xE8, 0x9D, 0x35, 0x1E, 0x00, 0x83, 0xF8, 0x01, 0x74, 0x08, 0x32, 0xC0};
constexpr std::uint8_t kUnloadBankWrap[] = {0x48, 0x83, 0xEC, 0x28, 0x49, 0x8B, 0xC0, 0x8B, 0xCA, 0x48, 0x8B, 0xD0, 0x45,
                                            0x33, 0xC0, 0xE8, 0x4C, 0x96, 0x1E, 0x00, 0x83, 0xF8, 0x01, 0x0F, 0x94, 0xC0};
constexpr std::uint8_t kPushHead[] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x8B, 0x41, 0x58};
constexpr std::uint8_t kEndHead[] = {0x44, 0x8B, 0xC2, 0x8B, 0xD1};   // mov r8d,edx ; mov edx,ecx（不含 RIP 相对，原样搬）
constexpr std::uint8_t kExecHead[] = {0x4C, 0x8B, 0xDC, 0x49, 0x89, 0x7B, 0x20, 0x55, 0x48, 0x8B, 0xEC};

// ---------------------------------------------------------------------------
//  记录：钩子在游戏线程（含 Wwise 的声音线程）里只往环形缓冲写一格，主循环里再写文件
// ---------------------------------------------------------------------------
enum Kind : std::uint8_t {
    kPost = 1, kEnd, kState, kSwitch, kRtpcG, kTrigger, kStopPid, kStopAll, kAction, kReg, kUnreg, kDrop, kSkip, kMisc
};
struct Rec {
    std::atomic<std::uint64_t> seq;   // 写完 = 序号 + 1，正在写 = 0
    std::uint32_t t;
    std::uint8_t kind;
    std::uint32_t a, b, c, d;
    float f;
};
struct RecCopy {
    std::uint32_t t;
    std::uint8_t kind;
    std::uint32_t a, b, c, d;
    float f;
};
constexpr std::size_t kRing = 1u << 16;
Rec g_ring[kRing];
std::atomic<std::uint64_t> g_head{0};
std::uint64_t g_tail = 0;           // 只有主循环动
std::uint64_t g_lost = 0;           // 来不及写、被覆盖掉的格数
std::uint64_t g_stuckIdx = ~0ull;   // 卡在某一格（写的线程停住了）多久
ULONGLONG g_stuckSince = 0;

std::atomic<bool> g_on{false};
LARGE_INTEGER g_qpf{}, g_qp0{};

inline std::uint32_t NowMs()
{
    LARGE_INTEGER q;
    ::QueryPerformanceCounter(&q);
    return (std::uint32_t)((q.QuadPart - g_qp0.QuadPart) * 1000 / g_qpf.QuadPart);
}

inline void Push(Kind k, std::uint32_t a, std::uint32_t b = 0, std::uint32_t c = 0, std::uint32_t d = 0, float f = 0)
{
    if (!g_on.load(std::memory_order_relaxed)) return;
    const std::uint64_t i = g_head.fetch_add(1, std::memory_order_relaxed);
    Rec& r = g_ring[i & (kRing - 1)];
    r.seq.store(0, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    r.t = NowMs();
    r.kind = k;
    r.a = a;
    r.b = b;
    r.c = c;
    r.d = d;
    r.f = f;
    r.seq.store(i + 1, std::memory_order_release);
}

// 带文字的记录（音效库、说明、标记）：很少，用锁
struct StrRec {
    std::uint32_t t;
    char kind;            // L U B b # !
    std::uint32_t id;
    std::int32_t res;
    std::uint32_t extra;  // L：大小；B/b：引用计数；!：第几次
    std::string text;     // 路径或说明
    std::uintptr_t ptr;   // L / U：游戏交给 Wwise 的那块库内存
};
std::mutex g_strMx;
std::vector<StrRec> g_str;

void PushStr(char kind, std::uint32_t id, std::int32_t res, std::uint32_t extra, std::string text, std::uintptr_t ptr = 0)
{
    if (!g_on.load(std::memory_order_relaxed)) return;
    StrRec r{NowMs(), kind, id, res, extra, std::move(text), ptr};
    std::lock_guard<std::mutex> lk(g_strMx);
    g_str.push_back(std::move(r));
}

// ---- 发声对象的空间参数：位置、遮挡、对象级 RTPC ----
// 这几个接口每秒调几千次，不逐条记，只在表里留每个对象的最新值，播放结束时连同结束记录一起写出。
// 按对象 id 的低位放格子，格子里记着是哪个对象；对象注册时清空。多线程同时写同一格只会让诊断数据
// 偶尔不准，不影响游戏
constexpr int kSpaceR = 6;
struct Space {
    std::atomic<std::uint32_t> obj{0xFFFFFFFF};
    float pos[3];
    float obs, occ;           // 对 0 号听者
    std::uint8_t hasPos, hasOcc, nr, over;
    std::uint32_t rid[kSpaceR];
    float rv[kSpaceR];
};
constexpr std::size_t kSpaceN = 1u << 15;
Space g_space[kSpaceN];
struct Listener {
    float pos[3];
    std::atomic<std::uint8_t> set{0};
};
Listener g_lis[8];

void SpaceReset(Space& s, std::uint32_t obj)
{
    s.hasPos = s.hasOcc = s.nr = s.over = 0;
    s.obj.store(obj, std::memory_order_relaxed);
}
Space& SpaceOf(std::uint32_t obj)
{
    Space& s = g_space[obj & (kSpaceN - 1)];
    if (s.obj.load(std::memory_order_relaxed) != obj) SpaceReset(s, obj);
    return s;
}
// 读一份（主循环用）：格子已经换给别的对象了就返回 false
bool SpaceGet(std::uint32_t obj, Space& out)
{
    const Space& s = g_space[obj & (kSpaceN - 1)];
    if (s.obj.load(std::memory_order_relaxed) != obj) return false;
    std::memcpy(out.pos, s.pos, sizeof(out.pos));
    out.obs = s.obs;
    out.occ = s.occ;
    out.hasPos = s.hasPos;
    out.hasOcc = s.hasOcc;
    out.nr = std::min<std::uint8_t>(s.nr, kSpaceR);
    out.over = s.over;
    std::memcpy(out.rid, s.rid, sizeof(out.rid));
    std::memcpy(out.rv, s.rv, sizeof(out.rv));
    return true;
}

// 计数：sWwiseLib 每个接口被调了几次，指令按类型入队 / 执行了几次
constexpr int kSlotN = 71;
std::atomic<std::uint64_t> g_slotCnt[kSlotN];
std::atomic<std::uint64_t> g_pushCnt[32], g_execCnt[32];
std::atomic<std::uint64_t> g_drops{0};
std::atomic<std::uint32_t> g_peakFill{0};

// ---------------------------------------------------------------------------
//  钩子
// ---------------------------------------------------------------------------
struct Orig {
    bool (*loadBank)(void*, const void*, std::uint32_t, std::uint32_t*) = nullptr;
    bool (*unloadBank)(void*, std::uint32_t, const void*) = nullptr;
    int (*akLoadBank)(const void*, std::uint32_t, std::uint32_t*) = nullptr;   // 有它就不走上面两个，直接拿 Wwise 的错误码
    int (*akUnloadBank)(std::uint32_t, const void*, void*) = nullptr;
    int (*regObjN)(void*, std::uint32_t, const char*, std::uint32_t) = nullptr;
    int (*regObj)(void*, std::uint32_t, std::uint32_t) = nullptr;
    int (*unregObj)(void*, std::uint32_t) = nullptr;
    int (*rtpcG)(void*, std::uint32_t, float) = nullptr;
    int (*setState)(void*, std::uint32_t, std::uint32_t) = nullptr;
    int (*setSwitch)(void*, std::uint32_t, std::uint32_t, std::uint32_t) = nullptr;
    std::uint32_t (*postEvent)(void*, std::uint32_t, std::uint32_t, std::uint32_t) = nullptr;
    int (*trigger)(void*, std::uint32_t, std::uint32_t) = nullptr;
    int (*stopPid)(void*, std::uint32_t, std::int32_t, std::int32_t) = nullptr;
    int (*stopAllObj)(void*, std::uint32_t) = nullptr;
    int (*stopAll)(void*) = nullptr;
    int (*action)(void*, std::uint32_t, std::uint32_t, std::uint32_t) = nullptr;
    int (*setPos)(void*, std::uint32_t, const float*, const float*) = nullptr;
    int (*setListener)(void*, const float*, const float*, const float*, std::uint32_t) = nullptr;
    int (*rtpcObj)(void*, std::uint32_t, float, std::uint32_t) = nullptr;
    int (*obsOcc)(void*, std::uint32_t, std::uint32_t, float, float) = nullptr;
    int (*obj36)(void*, std::uint32_t, std::uint32_t) = nullptr;
    int (*obj50)(void*, std::uint32_t, float) = nullptr;
    int (*obj52)(void*, std::uint32_t, float) = nullptr;
    int (*suspend)(void*, std::uint32_t) = nullptr;
    int (*wake)(void*) = nullptr;
    bool (*resLoad)(void*, void*) = nullptr;
    void (*resUnload)(void*) = nullptr;
};
Orig g_o;

thread_local std::uintptr_t t_res = 0;   // 正在加载 / 卸载的音效库资源（让 Wwise 那一层的记录带上路径）

std::string ResPath(std::uintptr_t res)
{
    if (!res) return "-";
    char buf[81] = {};
    std::memcpy(buf, reinterpret_cast<const void*>(res + 0x0C), 80);   // cResource 的路径
    std::string s;
    for (int i = 0; i < 80 && buf[i]; ++i) s += (buf[i] < 0x20 || buf[i] == 0x7F) ? '?' : buf[i];
    return s.empty() ? "?" : s;
}

bool HkLoadBank(void* self, const void* data, std::uint32_t size, std::uint32_t* outId)
{
    const std::string path = ResPath(t_res);
    if (g_o.akLoadBank) {   // 和游戏的包装函数一样，只是多拿到 Wwise 的错误码
        std::uint32_t id = 0xFFFFFFFF;
        const int r = g_o.akLoadBank(data, size, &id);
        if (r == 1) *outId = id;
        PushStr('L', id, r, size, path, reinterpret_cast<std::uintptr_t>(data));
        return r == 1;
    }
    const bool ok = g_o.loadBank(self, data, size, outId);
    PushStr('L', ok ? *outId : 0xFFFFFFFF, ok ? 1 : -1, size, path, reinterpret_cast<std::uintptr_t>(data));
    return ok;
}
// 卸载的记录在 Wwise 卸完、游戏释放那块内存之前写进队列：主循环看到库内存变了时再收一次记录，
// 这个库要是已经卸了就不算（见 ConfirmSuspects）
bool HkUnloadBank(void* self, std::uint32_t id, const void* data)
{
    const std::string path = ResPath(t_res);
    if (g_o.akUnloadBank) {
        const int r = g_o.akUnloadBank(id, data, nullptr);
        PushStr('U', id, r, 0, path, reinterpret_cast<std::uintptr_t>(data));
        return r == 1;
    }
    const bool ok = g_o.unloadBank(self, id, data);
    PushStr('U', id, ok ? 1 : -1, 0, path, reinterpret_cast<std::uintptr_t>(data));
    return ok;
}
bool HkResLoad(void* res, void* stream)
{
    const std::uintptr_t r = reinterpret_cast<std::uintptr_t>(res);
    t_res = r;
    const bool ok = g_o.resLoad(res, stream);
    t_res = 0;
    PushStr('B', Rd<std::uint32_t>(r + 0xB0), ok ? 1 : 0, Rd<std::uint32_t>(r + 0x5C), ResPath(r));
    return ok;
}
void HkResUnload(void* res)
{
    const std::uintptr_t r = reinterpret_cast<std::uintptr_t>(res);
    PushStr('b', Rd<std::uint32_t>(r + 0xB0), 0, Rd<std::uint32_t>(r + 0x5C), ResPath(r));
    t_res = r;
    g_o.resUnload(res);
    t_res = 0;
}
int HkRegObjN(void* s, std::uint32_t obj, const char* name, std::uint32_t mask)
{
    SpaceReset(g_space[obj & (kSpaceN - 1)], obj);
    const int r = g_o.regObjN(s, obj, name, mask);
    Push(kReg, obj, mask, (std::uint32_t)r);
    return r;
}
int HkRegObj(void* s, std::uint32_t obj, std::uint32_t mask)
{
    SpaceReset(g_space[obj & (kSpaceN - 1)], obj);
    const int r = g_o.regObj(s, obj, mask);
    Push(kReg, obj, mask, (std::uint32_t)r);
    return r;
}
int HkUnregObj(void* s, std::uint32_t obj)
{
    const int r = g_o.unregObj(s, obj);
    Push(kUnreg, obj, (std::uint32_t)r);
    return r;
}
int HkRtpcG(void* s, std::uint32_t id, float v)
{
    const int r = g_o.rtpcG(s, id, v);
    Push(kRtpcG, id, 0, 0, 0, v);
    return r;
}
int HkSetState(void* s, std::uint32_t group, std::uint32_t state)
{
    const int r = g_o.setState(s, group, state);
    Push(kState, group, state);
    return r;
}
int HkSetSwitch(void* s, std::uint32_t group, std::uint32_t state, std::uint32_t obj)
{
    const int r = g_o.setSwitch(s, group, state, obj);
    Push(kSwitch, group, state, obj);
    return r;
}
std::uint32_t HkPostEvent(void* s, std::uint32_t evt, std::uint32_t obj, std::uint32_t flags)
{
    const std::uint32_t pid = g_o.postEvent(s, evt, obj, flags);
    Push(kPost, evt, obj, flags, pid);
    return pid;
}
int HkTrigger(void* s, std::uint32_t trig, std::uint32_t obj)
{
    const int r = g_o.trigger(s, trig, obj);
    Push(kTrigger, trig, obj);
    return r;
}
int HkStopPid(void* s, std::uint32_t pid, std::int32_t ms, std::int32_t curve)
{
    const int r = g_o.stopPid(s, pid, ms, curve);
    Push(kStopPid, pid, (std::uint32_t)ms, (std::uint32_t)curve);
    return r;
}
int HkStopAllObj(void* s, std::uint32_t obj)
{
    const int r = g_o.stopAllObj(s, obj);
    Push(kStopAll, obj);
    return r;
}
int HkStopAll(void* s)
{
    const int r = g_o.stopAll(s);
    Push(kStopAll, 0xFFFFFFFF);
    return r;
}
int HkAction(void* s, std::uint32_t evt, std::uint32_t action, std::uint32_t obj)
{
    const int r = g_o.action(s, evt, action, obj);
    Push(kAction, evt, action, obj);
    return r;
}
// 空间参数：只更新表，不记流水
void NoteObjPos(std::uint32_t obj, const float* pos)
{
    if (!pos) return;
    Space& sp = SpaceOf(obj);
    sp.pos[0] = pos[0];
    sp.pos[1] = pos[1];
    sp.pos[2] = pos[2];
    sp.hasPos = 1;
}
void NoteListener(const float* pos, std::uint32_t idx)
{
    if (!pos || idx >= 8) return;
    Listener& l = g_lis[idx];
    l.pos[0] = pos[0];
    l.pos[1] = pos[1];
    l.pos[2] = pos[2];
    l.set.store(1, std::memory_order_release);
}
void NoteObsOcc(std::uint32_t obj, std::uint32_t listener, float obs, float occ)
{
    if (listener != 0) return;
    Space& sp = SpaceOf(obj);
    sp.obs = obs;
    sp.occ = occ;
    sp.hasOcc = 1;
}
void NoteRtpcObj(std::uint32_t id, float v, std::uint32_t obj)
{
    Space& sp = SpaceOf(obj);
    const int n = std::min<int>(sp.nr, kSpaceR);
    for (int i = 0; i < n; ++i) {
        if (sp.rid[i] == id) {
            sp.rv[i] = v;
            return;
        }
    }
    if (n < kSpaceR) {
        sp.rid[n] = id;
        sp.rv[n] = v;
        sp.nr = (std::uint8_t)(n + 1);
    } else {
        sp.over = 1;
    }
}
// 设位置（游戏坐标，包装里再把 x 取反交给 Wwise）：pos 是位置，front 是朝向
int HkSetPos(void* s, std::uint32_t obj, const float* pos, const float* front)
{
    NoteObjPos(obj, pos);
    return g_o.setPos(s, obj, pos, front);
}
int HkSetListener(void* s, const float* pos, const float* front, const float* top, std::uint32_t idx)
{
    NoteListener(pos, idx);
    return g_o.setListener(s, pos, front, top, idx);
}
int HkRtpcObj(void* s, std::uint32_t id, float v, std::uint32_t obj)
{
    NoteRtpcObj(id, v, obj);
    return g_o.rtpcObj(s, id, v, obj);
}
int HkObsOcc(void* s, std::uint32_t obj, std::uint32_t listener, float obs, float occ)
{
    NoteObsOcc(obj, listener, obs, occ);
    return g_o.obsOcc(s, obj, listener, obs, occ);
}

// 平时从不调用的几个：调了就记
int HkObj36(void* s, std::uint32_t obj, std::uint32_t mask)
{
    Push(kMisc, 36, obj, 0, 0, (float)mask);
    return g_o.obj36(s, obj, mask);
}
int HkObj50(void* s, std::uint32_t obj, float v)
{
    Push(kMisc, 50, obj, 0, 0, v);
    return g_o.obj50(s, obj, v);
}
int HkObj52(void* s, std::uint32_t obj, float v)
{
    Push(kMisc, 52, obj, 0, 0, v);
    return g_o.obj52(s, obj, v);
}
int HkSuspend(void* s, std::uint32_t partial)
{
    Push(kMisc, 62, 0xFFFFFFFF, 0, 0, (float)(partial & 0xFF));
    return g_o.suspend(s, partial);
}
int HkWake(void* s)
{
    Push(kMisc, 63, 0xFFFFFFFF);
    return g_o.wake(s);
}

// 播放结束（声音线程）：进到游戏的处理函数时 ecx = 播放 ID，edx = 游戏对象
void OnEnd(hook::Ctx* c)
{
    Push(kEnd, (std::uint32_t)c->rcx, (std::uint32_t)c->rdx);
}

// 入队（游戏各线程）：队列满了这条就丢了。读头尾不加锁，偶尔差一格无所谓
void OnPush(hook::Ctx* c)
{
    const std::uintptr_t q = c->rcx, cmd = c->rdx;
    const std::uint32_t type = *reinterpret_cast<const std::uint32_t*>(cmd + 0xC);
    g_pushCnt[type & 31].fetch_add(1, std::memory_order_relaxed);
    const std::uint32_t size = *reinterpret_cast<const std::uint32_t*>(q + 0x58);
    const std::uint32_t head = *reinterpret_cast<const std::uint32_t*>(q + 0x28);
    const std::uint32_t tail = *reinterpret_cast<const std::uint32_t*>(q + 0x2C);
    if (!size || head >= size || tail >= size) return;   // 还没初始化：游戏自己也会直接返回
    const std::uint32_t next = head < size - 1 ? head + 1 : 0;
    const std::uint32_t fill = head >= tail ? head - tail : head + size - tail;
    std::uint32_t peak = g_peakFill.load(std::memory_order_relaxed);
    while (fill > peak && !g_peakFill.compare_exchange_weak(peak, fill, std::memory_order_relaxed)) {
    }
    if (next == tail) {
        g_drops.fetch_add(1, std::memory_order_relaxed);
        Push(kDrop, type, *reinterpret_cast<const std::uint32_t*>(cmd + 0x20), *reinterpret_cast<const std::uint32_t*>(cmd + 8),
             fill);
    }
}
// 出队执行（声音线程）：被取消的、游戏对象 / 事件 ID 无效的指令，游戏不报错直接跳过
void OnExec(hook::Ctx* c)
{
    const std::uintptr_t cmd = c->rdx;
    const std::uint32_t type = *reinterpret_cast<const std::uint32_t*>(cmd + 0xC);
    g_execCnt[type & 31].fetch_add(1, std::memory_order_relaxed);
    const std::uint32_t obj = *reinterpret_cast<const std::uint32_t*>(cmd + 8);
    const std::uint32_t evt = *reinterpret_cast<const std::uint32_t*>(cmd + 0x20);
    if (*reinterpret_cast<const std::uint8_t*>(cmd + 0xC4) == 1) Push(kSkip, type, evt, obj, 1);
    else if (type == 9 && (obj == 0xFFFFFFFF || evt == 0xFFFFFFFF)) Push(kSkip, type, evt, obj, 2);
}

// ---------------------------------------------------------------------------
//  安装
// ---------------------------------------------------------------------------
bool g_vtDone = false, g_bankDone = false, g_pushDone = false, g_execDone = false, g_endDone = false, g_installed = false;
std::uintptr_t g_textLo = 0, g_textHi = 0;

bool SameBytes(std::uintptr_t a, const std::uint8_t* want, std::size_t n)
{
    return game::Readable(a, n) && std::memcmp(reinterpret_cast<const void*>(a), want, n) == 0;
}

// 换一组指针（虚表在只读段里）。每格用原子交换，别的线程这时候调进来也读不到半截指针
bool SwapPtrs(const std::vector<std::pair<std::uintptr_t, std::uintptr_t>>& w)
{
    for (const auto& p : w) {
        DWORD old = 0, tmp = 0;
        if (!::VirtualProtect(reinterpret_cast<void*>(p.first), 8, PAGE_READWRITE, &old)) return false;
        ::InterlockedExchangePointer(reinterpret_cast<void* volatile*>(p.first), reinterpret_cast<void*>(p.second));
        ::VirtualProtect(reinterpret_cast<void*>(p.first), 8, old, &tmp);
    }
    return true;
}

struct SemSlot {
    int slot;
    std::uintptr_t expect;
    void* hook;
    void** orig;
};

bool InstallLib(std::string& why)
{
    const SemSlot sem[] = {
        {23, 0x1426D4B50, reinterpret_cast<void*>(HkLoadBank), reinterpret_cast<void**>(&g_o.loadBank)},
        {24, 0x1426D52B0, reinterpret_cast<void*>(HkUnloadBank), reinterpret_cast<void**>(&g_o.unloadBank)},
        {28, 0x1426D4CB0, reinterpret_cast<void*>(HkRegObjN), reinterpret_cast<void**>(&g_o.regObjN)},
        {29, 0x1426D4CA0, reinterpret_cast<void*>(HkRegObj), reinterpret_cast<void**>(&g_o.regObj)},
        {30, 0x1426D52F0, reinterpret_cast<void*>(HkUnregObj), reinterpret_cast<void**>(&g_o.unregObj)},
        {39, 0x1426D5080, reinterpret_cast<void*>(HkRtpcG), reinterpret_cast<void**>(&g_o.rtpcG)},
        {40, 0x1426D5110, reinterpret_cast<void*>(HkSetState), reinterpret_cast<void**>(&g_o.setState)},
        {41, 0x1426D5120, reinterpret_cast<void*>(HkSetSwitch), reinterpret_cast<void**>(&g_o.setSwitch)},
        {42, 0x1426D4C50, reinterpret_cast<void*>(HkPostEvent), reinterpret_cast<void**>(&g_o.postEvent)},
        {43, 0x1426D4C90, reinterpret_cast<void*>(HkTrigger), reinterpret_cast<void**>(&g_o.trigger)},
        {44, 0x1426D5150, reinterpret_cast<void*>(HkStopPid), reinterpret_cast<void**>(&g_o.stopPid)},
        {45, 0x1426D5130, reinterpret_cast<void*>(HkStopAllObj), reinterpret_cast<void**>(&g_o.stopAllObj)},
        {46, 0x1426D5140, reinterpret_cast<void*>(HkStopAll), reinterpret_cast<void**>(&g_o.stopAll)},
        {54, 0x1426D43C0, reinterpret_cast<void*>(HkAction), reinterpret_cast<void**>(&g_o.action)},
        // 空间参数（反汇编认的）：35 SetListenerPosition(位置, 前, 上, 听者号)，37 SetPosition(对象, 位置, 朝向)，
        // 38 对象级 SetRTPCValue(id, 值, 对象)，53 SetObjectObstructionAndOcclusion(对象, 听者号, 遮挡, 闭塞)
        {35, 0x1426D4F50, reinterpret_cast<void*>(HkSetListener), reinterpret_cast<void**>(&g_o.setListener)},
        {37, 0x1426D5000, reinterpret_cast<void*>(HkSetPos), reinterpret_cast<void**>(&g_o.setPos)},
        {38, 0x1426D50B0, reinterpret_cast<void*>(HkRtpcObj), reinterpret_cast<void**>(&g_o.rtpcObj)},
        {53, 0x1426D4FE0, reinterpret_cast<void*>(HkObsOcc), reinterpret_cast<void**>(&g_o.obsOcc)},
        {36, 0x1426D4D10, reinterpret_cast<void*>(HkObj36), reinterpret_cast<void**>(&g_o.obj36)},
        {50, 0x1426D4F40, reinterpret_cast<void*>(HkObj50), reinterpret_cast<void**>(&g_o.obj50)},
        {52, 0x1426D4D20, reinterpret_cast<void*>(HkObj52), reinterpret_cast<void**>(&g_o.obj52)},
        {62, 0x1426D5170, reinterpret_cast<void*>(HkSuspend), reinterpret_cast<void**>(&g_o.suspend)},
        {63, 0x1426D5300, reinterpret_cast<void*>(HkWake), reinterpret_cast<void**>(&g_o.wake)},
    };
    if (!game::Readable(kLibVt, kSlotN * 8)) { why = Tr("sWwiseLib 虚表读不了"); return false; }
    // 先全部核对：PostEvent 那一格不对就说明版本不对或被别的模组换过，整个不装
    if (Rd<std::uintptr_t>(kLibVt + 42 * 8) != 0x1426D4C50) {
        char b[160];
        std::snprintf(b, sizeof(b), Tr("sWwiseLib 虚表和预期不符（PostEvent 格是 %llx）"),
                      (unsigned long long)Rd<std::uintptr_t>(kLibVt + 42 * 8));
        why = b;
        return false;
    }
    // 计数桩：push rax / mov rax,&计数 / lock inc [rax] / pop rax / jmp [rip+0] 目标。每个 32 字节
    std::uint8_t* mem = static_cast<std::uint8_t*>(::VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!mem) { why = Tr("计数桩内存申请失败"); return false; }
    std::vector<std::pair<std::uintptr_t, std::uintptr_t>> swaps;
    std::string skipped;
    int n = 0;
    for (int i = 9; i < kSlotN; ++i) {
        const std::uintptr_t f = Rd<std::uintptr_t>(kLibVt + 8 * i);
        if (f < kLibCodeLo || f >= kLibCodeHi) continue;   // 基类的通用函数：不是 Wwise 接口
        std::uintptr_t target = f;
        for (const SemSlot& s : sem) {
            if (s.slot != i) continue;
            if (f == s.expect) {
                *s.orig = reinterpret_cast<void*>(f);
                target = reinterpret_cast<std::uintptr_t>(s.hook);
            } else {
                skipped += " " + std::to_string(i);
            }
        }
        std::uint8_t* p = mem + 32 * n++;
        const std::uint64_t cnt = reinterpret_cast<std::uint64_t>(&g_slotCnt[i]);
        p[0] = 0x50;
        p[1] = 0x48;
        p[2] = 0xB8;
        std::memcpy(p + 3, &cnt, 8);
        p[11] = 0xF0;
        p[12] = 0x48;
        p[13] = 0xFF;
        p[14] = 0x00;
        p[15] = 0x58;
        p[16] = 0xFF;
        p[17] = 0x25;
        std::memset(p + 18, 0, 4);
        std::memcpy(p + 22, &target, 8);
        swaps.push_back({kLibVt + 8 * i, reinterpret_cast<std::uintptr_t>(p)});
    }
    DWORD old = 0;
    ::VirtualProtect(mem, 4096, PAGE_EXECUTE_READ, &old);
    ::FlushInstructionCache(::GetCurrentProcess(), mem, 4096);
    // 读卸音效库：包装函数和分析时一样，就绕过它直接调 Wwise，好拿到错误码
    if (g_o.loadBank && SameBytes(0x1426D4B50, kLoadBankWrap, sizeof(kLoadBankWrap)))
        g_o.akLoadBank = reinterpret_cast<int (*)(const void*, std::uint32_t, std::uint32_t*)>(kAkLoadBank);
    if (g_o.unloadBank && SameBytes(0x1426D52B0, kUnloadBankWrap, sizeof(kUnloadBankWrap)))
        g_o.akUnloadBank = reinterpret_cast<int (*)(std::uint32_t, const void*, void*)>(kAkUnloadBank);
    if (!SwapPtrs(swaps)) { why = Tr("改虚表失败"); return false; }
    Log("音效诊断：sWwiseLib 挂了 %d 个接口%s%s，读卸音效库%s", n, skipped.empty() ? "" : Tr("，这几格和预期不符只计数："),
        skipped.c_str(), g_o.akLoadBank && g_o.akUnloadBank ? Tr("直接调 Wwise") : Tr("走游戏的包装（拿不到错误码）"));
    return true;
}

bool InstallBank(std::string& why)
{
    if (Rd<std::uintptr_t>(kBankVt + 0x50) != 0x1426532A0 || Rd<std::uintptr_t>(kBankVt + 0x70) != 0x142653200) {
        why = Tr("rWwiseBank 虚表和预期不符");
        return false;
    }
    g_o.resLoad = reinterpret_cast<bool (*)(void*, void*)>(0x1426532A0);
    g_o.resUnload = reinterpret_cast<void (*)(void*)>(0x142653200);
    return SwapPtrs({{kBankVt + 0x50, reinterpret_cast<std::uintptr_t>(HkResLoad)},
                     {kBankVt + 0x70, reinterpret_cast<std::uintptr_t>(HkResUnload)}});
}

// ---------------------------------------------------------------------------
//  主循环这边：写文件、维护「现在的样子」、快照
// ---------------------------------------------------------------------------
std::FILE* g_f = nullptr;
std::uint64_t g_bytes = 0;                               // 写了多少
constexpr std::uint64_t kMaxBytes = 300ull << 20;        // 一局正常几 MB 到几十 MB，防止失控把硬盘写满
std::wstring g_path;
ULONGLONG g_lastFlush = 0, g_lastQuick = 0, g_lastFull = 0, g_lastAuto = 0;
bool g_alarmPending = false;
int g_autoSnaps = 0;
std::vector<std::string> g_mods;   // 已经写过的模块
int g_marks = 0;

struct Pending {
    std::uint32_t evt, obj, t;
};
std::unordered_map<std::uint32_t, Pending> g_pending;      // 要了结束回调、还没结束的播放
std::unordered_map<std::uint32_t, std::uint32_t> g_objs;   // 注册着的游戏对象 → 注册时刻
std::map<std::uint32_t, std::uint32_t> g_states;
std::map<std::uint32_t, float> g_rtpcs;
std::unordered_map<std::uint64_t, std::uint32_t> g_switches;
struct BankState {
    int n = 0;
    std::string path;
};
std::map<std::uint32_t, BankState> g_banks;   // Wwise 里加载着的音效库（n = 加载次数 - 卸载次数）
std::uint64_t g_endNoStart = 0;                // 结束回调对不上开始的
std::uint64_t g_slotPrev[kSlotN] = {}, g_pushPrev[32] = {}, g_execPrev[32] = {};
std::uint32_t g_peakSinceFull = 0;

void Out(const char* fmt, ...) __attribute__((format(gnu_printf, 1, 2)));
void Out(const char* fmt, ...)
{
    if (!g_f) return;
    if (g_bytes > kMaxBytes) return;
    va_list ap;
    va_start(ap, fmt);
    const int n = std::vfprintf(g_f, fmt, ap);
    va_end(ap);
    if (n > 0) g_bytes += (std::uint64_t)n;
    if (g_bytes > kMaxBytes) std::fprintf(g_f, "%u\t#\t记录到上限，后面的不再写\n", NowMs());
}
void OutLine(const std::string& s) { Out("%s\n", s.c_str()); }

const char* ObjStr(std::uint32_t o, char* buf)
{
    if (o == 0xFFFFFFFF) return "-";
    std::snprintf(buf, 16, "%u", o);
    return buf;
}

// 最近 256 次播放结束时的完整空间参数（只有主循环动），按标记键时写出
struct EndDetail {
    std::uint32_t t, pid, obj, evt;
    std::int32_t ms;          // -1 = 开始没记到
    bool has;                 // 对象的格子还在
    Space sp;
    float lis[3];
    bool hasLis;
};
constexpr std::size_t kDetailN = 256;
EndDetail g_detail[kDetailN];
std::size_t g_detailN = 0;   // 一共记过几条

// 播放结束这一行末尾的四列：距离、遮挡、闭塞、对象级 RTPC 个数
std::string SpaceCols(std::uint32_t t, std::uint32_t pid, std::uint32_t obj, std::uint32_t evt, std::int32_t ms)
{
    EndDetail& d = g_detail[g_detailN++ % kDetailN];
    d.t = t;
    d.pid = pid;
    d.obj = obj;
    d.evt = evt;
    d.ms = ms;
    d.has = SpaceGet(obj, d.sp);
    d.hasLis = g_lis[0].set.load(std::memory_order_acquire) != 0;
    if (d.hasLis) std::memcpy(d.lis, g_lis[0].pos, sizeof(d.lis));
    char dist[24] = "-", obs[16] = "-", occ[16] = "-";
    int nr = 0;
    if (d.has) {
        if (d.sp.hasPos && d.hasLis) {
            const float dx = d.sp.pos[0] - d.lis[0], dy = d.sp.pos[1] - d.lis[1], dz = d.sp.pos[2] - d.lis[2];
            std::snprintf(dist, sizeof(dist), "%.0f", std::sqrt(dx * dx + dy * dy + dz * dz));
        }
        if (d.sp.hasOcc) {
            std::snprintf(obs, sizeof(obs), "%.2f", d.sp.obs);
            std::snprintf(occ, sizeof(occ), "%.2f", d.sp.occ);
        }
        nr = d.sp.nr;
    }
    char b[80];
    std::snprintf(b, sizeof(b), "\t%s\t%s\t%s\t%d", dist, obs, occ, nr);
    return b;
}

void DumpDetail()
{
    const std::size_t n = std::min(g_detailN, kDetailN);
    char b[512];
    for (std::size_t i = g_detailN - n; i < g_detailN; ++i) {
        const EndDetail& d = g_detail[i % kDetailN];
        int k = std::snprintf(b, sizeof(b), "%u\tJ\t%u\t%u\t%u\t%d", d.t, d.pid, d.obj, d.evt, d.ms);
        auto add = [&](const char* fmt, auto... a) {
            if (k > 0 && k < (int)sizeof(b)) k += std::snprintf(b + k, sizeof(b) - k, fmt, a...);
        };
        if (d.has && d.sp.hasPos) add("\t%.0f,%.0f,%.0f", d.sp.pos[0], d.sp.pos[1], d.sp.pos[2]);
        else add("\t-");
        if (d.hasLis) add("\t%.0f,%.0f,%.0f", d.lis[0], d.lis[1], d.lis[2]);
        else add("\t-");
        if (d.has && d.sp.hasOcc) add("\t%.2f\t%.2f", d.sp.obs, d.sp.occ);
        else add("\t-\t-");
        if (d.has) {
            for (int j = 0; j < d.sp.nr; ++j) add("\t%u:%.4g", d.sp.rid[j], d.sp.rv[j]);
            if (d.sp.over) add("\t…");
        }
        Out("%s\n", b);
    }
}

void Apply(const RecCopy& r)
{
    char o1[16];
    switch (r.kind) {
    case kPost:
        Out("%u\tE\t%u\t%s\t%u\t%u\n", r.t, r.a, ObjStr(r.b, o1), r.c, r.d);
        if (r.d && (r.c & 1)) {
            if (g_pending.size() < 200000) g_pending[r.d] = {r.a, r.b, r.t};
        }
        break;
    case kEnd: {
        auto it = g_pending.find(r.a);
        if (it != g_pending.end()) {
            const std::int32_t ms = (std::int32_t)(r.t - it->second.t);
            Out("%u\tX\t%u\t%s\t%u\t%d%s\n", r.t, r.a, ObjStr(r.b, o1), it->second.evt, ms,
                SpaceCols(r.t, r.a, r.b, it->second.evt, ms).c_str());
            g_pending.erase(it);
        } else {
            ++g_endNoStart;
            Out("%u\tX\t%u\t%s\t-\t-%s\n", r.t, r.a, ObjStr(r.b, o1), SpaceCols(r.t, r.a, r.b, 0, -1).c_str());
        }
        break;
    }
    case kState:
        g_states[r.a] = r.b;
        Out("%u\tS\t%u\t%u\n", r.t, r.a, r.b);
        break;
    case kSwitch: {
        const std::uint64_t k = (std::uint64_t(r.c) << 32) | r.a;
        auto it = g_switches.find(k);
        if (it == g_switches.end() || it->second != r.b) {
            g_switches[k] = r.b;
            Out("%u\tW\t%u\t%u\t%s\n", r.t, r.a, r.b, ObjStr(r.c, o1));
        }
        break;
    }
    case kRtpcG: {
        auto it = g_rtpcs.find(r.a);
        if (it == g_rtpcs.end() || std::fabs(it->second - r.f) > 1e-4f) {
            g_rtpcs[r.a] = r.f;
            Out("%u\tR\t%u\t%.4g\n", r.t, r.a, r.f);
        }
        break;
    }
    case kTrigger: Out("%u\tT\t%u\t%s\n", r.t, r.a, ObjStr(r.b, o1)); break;
    case kStopPid: Out("%u\tP\t%u\t%d\t%d\n", r.t, r.a, (int)r.b, (int)r.c); break;
    case kStopAll: Out("%u\tA\t%s\n", r.t, ObjStr(r.a, o1)); break;
    case kAction: Out("%u\tO\t%u\t%u\t%s\n", r.t, r.a, r.b, ObjStr(r.c, o1)); break;
    case kReg:
        g_objs[r.a] = r.t;
        Out("%u\tG\t%s\t%u\t%d\n", r.t, ObjStr(r.a, o1), r.b, (int)r.c);
        break;
    case kUnreg:
        g_objs.erase(r.a);
        Out("%u\tg\t%s\t%d\n", r.t, ObjStr(r.a, o1), (int)r.b);
        break;
    case kDrop: Out("%u\tD\t%u\t%u\t%s\t%u\n", r.t, r.a, r.b, ObjStr(r.c, o1), r.d); break;
    case kMisc: Out("%u\tM\t%u\t%s\t%.4g\n", r.t, r.a, ObjStr(r.b, o1), r.f); break;
    case kSkip: Out("%u\tZ\t%u\t%u\t%s\t%u\n", r.t, r.a, r.b, ObjStr(r.c, o1), r.d); break;
    default: break;
    }
}

// ---- 音效库内存校验 ----
// 游戏是原地加载音效库：LoadBank 交给 Wwise 的是游戏自己的那块内存，库没卸之前 Wwise 一直直接从里面读
// 声音数据。这块内存要是被别的东西写坏，声音照样计时播满，却无声、发闷或失真，要到这个库卸掉才好。
// 每个库加载后按 256 字节一格记校验值，之后主循环每拍接着往下查一小段（一轮约两秒），哪格变了记一行 I。
// 读用 ReadProcessMemory：那块内存要是已经释放、不可读，只是读失败，不会崩
constexpr std::uint32_t kUnit = 256;
constexpr std::uint32_t kStepBytes = 1u << 20;   // 每拍查多少
constexpr std::uint32_t kReadChunk = 1u << 16;
constexpr int kMaxReports = 8;                   // 每个库最多写几行 I（之后只计数）

struct BankSect {
    char tag[5];
    std::uint32_t off, size;   // 段内容（不含 8 字节段头）在库里的位置
};
struct BankWem {
    std::uint32_t id, off, size;   // DIDX：off 从 DATA 段内容开头算
};
struct BankMem {
    std::uintptr_t ptr = 0;
    std::uint32_t size = 0;
    int refs = 0;
    std::string path;
    std::vector<std::uint64_t> h;   // 每格的校验值
    std::uint32_t based = 0;        // 前多少格已经记了基准（第一轮边查边记）
    std::vector<BankSect> sects;
    std::vector<BankWem> wems;
    int reports = 0;
    std::uint64_t changed = 0;      // 变过的格数
    bool unreadable = false;
};
std::map<std::uint32_t, BankMem> g_mem;   // 按 Wwise 的库 id
std::uint32_t g_memCurId = 0, g_memCurUnit = 0;
std::uint64_t g_memPasses = 0, g_memChangedUnits = 0, g_memReadFail = 0;
std::uint32_t g_memChangedBanks = 0;
std::uint8_t g_memBuf[kReadChunk];

bool ReadMem(std::uintptr_t a, void* buf, std::size_t n)
{
    SIZE_T got = 0;
    return ::ReadProcessMemory(::GetCurrentProcess(), reinterpret_cast<const void*>(a), buf, n, &got) && got == n;
}

std::uint64_t UnitHash(const std::uint8_t* p, std::uint32_t n)
{
    std::uint64_t h = 0xCBF29CE484222325ull ^ n;
    std::uint32_t i = 0;
    for (; i + 8 <= n; i += 8) {
        std::uint64_t w;
        std::memcpy(&w, p + i, 8);
        h = (h ^ w) * 0x100000001B3ull;
        h ^= h >> 29;
    }
    for (; i < n; ++i) h = (h ^ p[i]) * 0x100000001B3ull;
    return h;
}

// 库的段表和 DIDX（哪段 wem 在 DATA 的哪里），报告时把偏移翻成「哪个段、哪个 wem」
void ReadBankLayout(BankMem& b)
{
    std::uint32_t off = 0;
    for (int k = 0; k < 32 && off + 8 <= b.size; ++k) {
        std::uint8_t hd[8];
        if (!ReadMem(b.ptr + off, hd, 8)) return;
        std::uint32_t len;
        std::memcpy(&len, hd + 4, 4);
        if (len > b.size - off - 8) return;
        BankSect s{};
        for (int i = 0; i < 4; ++i) s.tag[i] = (hd[i] >= 0x20 && hd[i] < 0x7F) ? (char)hd[i] : '?';
        s.off = off + 8;
        s.size = len;
        b.sects.push_back(s);
        if (std::memcmp(s.tag, "DIDX", 4) == 0 && len % 12 == 0 && len <= (1u << 20)) {
            std::vector<std::uint8_t> d(len);
            if (ReadMem(b.ptr + s.off, d.data(), len)) {
                for (std::uint32_t i = 0; i < len; i += 12) {
                    BankWem w;
                    std::memcpy(&w, d.data() + i, 12);
                    b.wems.push_back(w);
                }
            }
        }
        off += 8 + len;
    }
}

void MemLoad(const StrRec& s)
{
    if (s.res != 1 || !s.ptr || !s.extra) return;
    auto it = g_mem.find(s.id);
    if (it != g_mem.end()) {   // 已经加载着又加载一次：Wwise 只加引用，继续读第一次那块
        ++it->second.refs;
        if (it->second.ptr != s.ptr)
            Out("%u\ti\t%u\t%llx\t%llx\t%s\n", s.t, s.id, (unsigned long long)it->second.ptr, (unsigned long long)s.ptr,
                s.text.c_str());
        return;
    }
    BankMem& b = g_mem[s.id];
    b.ptr = s.ptr;
    b.size = s.extra;
    b.refs = 1;
    b.path = s.text;
    b.h.assign((s.extra + kUnit - 1) / kUnit, 0);
    ReadBankLayout(b);
}

void MemUnload(const StrRec& s)
{
    if (s.res != 1) return;
    auto it = g_mem.find(s.id);
    if (it != g_mem.end() && --it->second.refs <= 0) g_mem.erase(it);
}

// [off, off+len) 落在哪个段；在 DATA 里时列出碰到的 wem（一格跨两段声音时两个都列）
std::string Where(const BankMem& b, std::uint32_t off, std::uint32_t len)
{
    for (const BankSect& s : b.sects) {
        if (off < s.off - 8 || off >= s.off + s.size) continue;
        std::string r(s.tag, 4), w;
        if (r == "DATA") {
            const std::uint32_t lo = off > s.off ? off - s.off : 0, hi = off + len - s.off;
            for (const BankWem& e : b.wems) {
                if (e.off < hi && lo < e.off + e.size) {
                    if (!w.empty()) w += ",";
                    w += std::to_string(e.id);
                }
            }
        }
        return r + "\t" + (w.empty() ? "-" : w);
    }
    return "?\t-";
}

struct Suspect {
    std::uint32_t id;
    std::uintptr_t ptr;
    std::uint32_t unit;   // 0xFFFFFFFF = 整块读不了
};
std::vector<Suspect> g_suspects;

// 查一段：从游标处往下最多 budget 字节，变了的格先放进 g_suspects
void ScanBanks(std::uint64_t budget)
{
    while (budget && !g_mem.empty()) {
        auto it = g_mem.lower_bound(g_memCurId);
        if (it == g_mem.end()) {
            ++g_memPasses;
            it = g_mem.begin();
        }
        if (it->first != g_memCurId) {
            g_memCurId = it->first;
            g_memCurUnit = 0;
        }
        BankMem& b = it->second;
        const std::uint32_t n = (std::uint32_t)b.h.size();
        if (g_memCurUnit >= n || b.unreadable) {
            auto nx = std::next(it);
            if (nx == g_mem.end()) {
                ++g_memPasses;
                nx = g_mem.begin();
            }
            g_memCurId = nx->first;
            g_memCurUnit = 0;
            budget -= std::min<std::uint64_t>(budget, 4096);   // 跳过也算一点：库全读不了时不至于原地空转
            continue;
        }
        const std::uint32_t off = g_memCurUnit * kUnit;
        const std::uint32_t len = std::min<std::uint32_t>(kReadChunk, b.size - off);
        if (!ReadMem(b.ptr + off, g_memBuf, len)) {
            ++g_memReadFail;
            g_suspects.push_back({it->first, b.ptr, 0xFFFFFFFF});
            g_memCurUnit = n;
            budget -= std::min<std::uint64_t>(budget, len);
            continue;
        }
        for (std::uint32_t p = 0; p < len; p += kUnit) {
            const std::uint32_t u = g_memCurUnit + p / kUnit;
            const std::uint64_t v = UnitHash(g_memBuf + p, std::min(kUnit, len - p));
            if (u >= b.based) {
                b.h[u] = v;
                b.based = u + 1;
            } else if (b.h[u] != v) {
                g_suspects.push_back({it->first, b.ptr, u});
            }
        }
        g_memCurUnit += (len + kUnit - 1) / kUnit;
        budget -= std::min<std::uint64_t>(budget, len);
    }
}

void Drain();

// 确认：先把这期间的记录收进来（库要是刚卸掉，游戏可能已经把那块内存释放了），还加载着的才算，
// 再读一次那一格，确实还和基准不同才记 I，然后把基准换成现在的（同一处再变才会再记）
void ConfirmSuspects()
{
    if (g_suspects.empty()) return;
    std::vector<Suspect> sus;
    sus.swap(g_suspects);
    Drain();
    std::size_t i = 0;
    while (i < sus.size()) {
        const std::uint32_t id = sus[i].id;
        std::size_t j = i;
        while (j < sus.size() && sus[j].id == id && sus[j].ptr == sus[i].ptr) ++j;
        auto it = g_mem.find(id);
        if (it == g_mem.end() || it->second.ptr != sus[i].ptr) {
            i = j;
            continue;
        }
        BankMem& b = it->second;
        const std::uint32_t t = NowMs();
        if (sus[i].unit == 0xFFFFFFFF) {
            if (!b.unreadable && !ReadMem(b.ptr, g_memBuf, std::min<std::uint32_t>(b.size, kReadChunk))) {
                b.unreadable = true;
                if (b.reports++ < kMaxReports)
                    Out("%u\tI\t%u\t-\t-\t0\t读不了\t-\t%s\t%llx\n", t, id, b.path.c_str(), (unsigned long long)b.ptr);
            }
            i = j;
            continue;
        }
        std::uint32_t first = 0xFFFFFFFF, last = 0, cnt = 0;
        std::uint8_t firstBytes[kUnit] = {};
        std::uint32_t firstLen = 0;
        for (std::size_t k = i; k < j; ++k) {
            const std::uint32_t u = sus[k].unit, off = u * kUnit, len = std::min(kUnit, b.size - off);
            std::uint8_t buf[kUnit];
            if (u >= b.h.size() || !ReadMem(b.ptr + off, buf, len)) continue;
            const std::uint64_t v = UnitHash(buf, len);
            if (v == b.h[u]) continue;
            b.h[u] = v;
            ++cnt;
            if (off < first) {
                first = off;
                firstLen = len;
                std::memcpy(firstBytes, buf, firstLen);
            }
            last = std::max(last, off + len);
        }
        if (cnt) {
            if (!b.changed) ++g_memChangedBanks;
            b.changed += cnt;
            g_memChangedUnits += cnt;
            if (b.reports++ < kMaxReports) {
                std::string hex;
                char hb[4];
                for (std::uint32_t k = 0; k < firstLen; ++k) {
                    std::snprintf(hb, sizeof(hb), "%02x", firstBytes[k]);
                    hex += hb;
                }
                Out("%u\tI\t%u\t%u\t%u\t%u\t%s\t%s\t%s\n", t, id, first, last, cnt, Where(b, first, firstLen).c_str(),
                    b.path.c_str(), hex.c_str());
            }
        }
        i = j;
    }
}

void ApplyStr(const StrRec& s)
{
    switch (s.kind) {
    case 'L':
        Out("%u\tL\t%u\t%d\t%u\t%s\n", s.t, s.id, s.res, s.extra, s.text.c_str());
        if (s.res == 1) {
            BankState& b = g_banks[s.id];
            ++b.n;
            if (s.text != "-") b.path = s.text;
        }
        MemLoad(s);
        break;
    case 'U':
        Out("%u\tU\t%u\t%d\t%s\n", s.t, s.id, s.res, s.text.c_str());
        if (s.res == 1) {
            auto it = g_banks.find(s.id);
            if (it != g_banks.end() && --it->second.n <= 0) g_banks.erase(it);
        }
        MemUnload(s);
        break;
    case 'B': Out("%u\tB\t%d\t%u\t%u\t%s\n", s.t, s.res, s.id, s.extra, s.text.c_str()); break;
    case 'b': Out("%u\tb\t%u\t%u\t%s\n", s.t, s.id, s.extra, s.text.c_str()); break;
    case '#': Out("%u\t#\t%s\n", s.t, s.text.c_str()); break;
    case '?': Out("%u\t?\t%s\n", s.t, s.text.c_str()); break;
    case '!': Out("%u\t!\t%u\n", s.t, s.extra); break;
    default: break;
    }
}

// 把攒下的记录按时刻排好写出去
void Drain()
{
    std::vector<RecCopy> recs;
    const std::uint64_t head = g_head.load(std::memory_order_acquire);
    if (head - g_tail > kRing) {
        g_lost += head - g_tail - kRing;
        g_tail = head - kRing;
    }
    while (g_tail < head) {
        Rec& r = g_ring[g_tail & (kRing - 1)];
        const std::uint64_t s1 = r.seq.load(std::memory_order_acquire);
        if (s1 != g_tail + 1) {
            if (s1 > g_tail + 1) {   // 已经被后来的覆盖
                ++g_lost;
                ++g_tail;
                continue;
            }
            // 还没写完：一般下一拍就好；写的线程停住超过一秒就不等了
            const ULONGLONG now = ::GetTickCount64();
            if (g_stuckIdx != g_tail) {
                g_stuckIdx = g_tail;
                g_stuckSince = now;
            } else if (now - g_stuckSince > 1000) {
                ++g_lost;
                ++g_tail;
                continue;
            }
            break;
        }
        RecCopy c{r.t, r.kind, r.a, r.b, r.c, r.d, r.f};
        std::atomic_thread_fence(std::memory_order_acquire);
        if (r.seq.load(std::memory_order_relaxed) != s1) {
            ++g_lost;
            ++g_tail;
            continue;
        }
        recs.push_back(c);
        ++g_tail;
    }
    std::vector<StrRec> strs;
    {
        std::lock_guard<std::mutex> lk(g_strMx);
        strs.swap(g_str);
    }
    if (recs.empty() && strs.empty()) return;
    // 两边各自基本有序，按时刻合并（同一时刻先写文字记录：音效库先加载、事件后放）
    std::stable_sort(recs.begin(), recs.end(), [](const RecCopy& a, const RecCopy& b) { return a.t < b.t; });
    std::stable_sort(strs.begin(), strs.end(), [](const StrRec& a, const StrRec& b) { return a.t < b.t; });
    std::size_t i = 0, j = 0;
    while (i < recs.size() || j < strs.size()) {
        if (j < strs.size() && (i >= recs.size() || strs[j].t <= recs[i].t)) ApplyStr(strs[j++]);
        else Apply(recs[i++]);
    }
}

// 所有库立刻查一遍（标记时；一百多 MB 要几十毫秒）
void ScanAllBanks()
{
    std::uint64_t total = 0;
    for (const auto& kv : g_mem) total += kv.second.size + 4096;
    ScanBanks(total);
    ConfirmSuspects();
}

// ---- 快照 ----
struct Pools {
    int n = -1;                 // 在用的池个数（读不到是 -1）
    std::uint64_t used = 0, size = 0;
    std::string detail;         // 1MB 以上的池：编号:已用:大小
};
Pools ReadPools()
{
    Pools p;
    const std::uint32_t cap = Rd<std::uint32_t>(kAkPoolCount);
    const std::uintptr_t arr = P(kAkPoolArray);
    if (!arr || cap == 0 || cap > 4096 || !game::Readable(arr, cap * 0x70)) return p;
    p.n = 0;
    for (std::uint32_t i = 0; i < cap; ++i) {
        const std::uintptr_t e = arr + i * 0x70;
        if (!Rd<std::uint32_t>(e)) continue;
        ++p.n;
        const std::uint32_t used = Rd<std::uint32_t>(e + 0x64), size = Rd<std::uint32_t>(e + 0x68);
        p.used += used;
        p.size += size;
        if (size >= (1u << 20)) {
            char b[48];
            std::snprintf(b, sizeof(b), "\t%u:%u:%u", i, used, size);
            p.detail += b;
        }
    }
    return p;
}

struct QueueState {
    std::uint32_t size = 0, head = 0, tail = 0, fill = 0;
};
QueueState ReadQueue()
{
    QueueState s;
    if (!game::Readable(kQueue, 0x60)) return s;
    s.size = Rd<std::uint32_t>(kQueue + 0x58);
    s.head = Rd<std::uint32_t>(kQueue + 0x28);
    s.tail = Rd<std::uint32_t>(kQueue + 0x2C);
    if (s.size && s.head < s.size && s.tail < s.size) s.fill = s.head >= s.tail ? s.head - s.tail : s.head + s.size - s.tail;
    return s;
}

std::uint64_t PrivateMb()
{
    PROCESS_MEMORY_COUNTERS_EX pm{};
    pm.cb = sizeof(pm);
    if (!::K32GetProcessMemoryInfo(::GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pm), sizeof(pm)))
        return 0;
    return pm.PrivateUsage >> 20;
}

// 每 5 秒一行：队列占用和丢弃、还没结束的播放、游戏对象、Wwise 内存池用量
void QuickSnapshot()
{
    const std::uint32_t t = NowMs();
    const QueueState q = ReadQueue();
    const std::uint32_t peak = g_peakFill.exchange(0, std::memory_order_relaxed);
    g_peakSinceFull = std::max(g_peakSinceFull, peak);
    const Pools pools = ReadPools();
    Out("%u\t=q\t%u\t%u\t%llu\t%zu\t%zu\t%llu\t%llu\n", t, q.fill, peak, (unsigned long long)g_drops.load(), g_pending.size(),
        g_objs.size(), (unsigned long long)(pools.used >> 10), (unsigned long long)g_lost);
}

void FullSnapshot(const char* why, bool detail = false)
{
    const std::uint32_t t = NowMs();
    Out("%u\t=f\t%s\n", t, why);
    const QueueState q = ReadQueue();
    const std::uint32_t peak = std::max(g_peakSinceFull, g_peakFill.load(std::memory_order_relaxed));
    g_peakSinceFull = 0;
    Out("%u\t=Q\t%u\t%u\t%u\t%u\t%u\t%llu\n", t, q.size, q.head, q.tail, q.fill, peak, (unsigned long long)g_drops.load());
    // sWwiseManager 的表
    {
        const std::uintptr_t mgr = P(kMgrPtr);
        std::string s;
        char b[32];
        for (std::uint32_t off : kMgrArrays) {
            long len = -1;
            if (mgr && Rd<std::uintptr_t>(mgr + off) == kMtArrayVt) len = (long)Rd<std::uint32_t>(mgr + off + 8);
            std::snprintf(b, sizeof(b), "\t%x:%ld", off, len);
            s += b;
        }
        // +F0 那张：每个元素里还有一张表
        long inner = -1;
        if (mgr && Rd<std::uintptr_t>(mgr + 0xF0) == kMtArrayVt) {
            const std::uint32_t n = std::min<std::uint32_t>(Rd<std::uint32_t>(mgr + 0xF8), 4096);
            const std::uintptr_t data = P(mgr + 0x108);
            inner = 0;
            for (std::uint32_t i = 0; data && i < n; ++i) {
                const std::uintptr_t e = P(data + 8 * i);
                if (e) inner += (long)Rd<std::uint32_t>(e + 0x30);
            }
        }
        std::snprintf(b, sizeof(b), "\tF0内:%ld", inner);
        Out("%u\t=M%s%s\n", t, s.c_str(), b);
    }
    // Wwise 内存池：在用的池个数、已用 KB、总大小 KB，后面是 1MB 以上的池（编号:已用字节:大小）
    const Pools pools = ReadPools();
    Out("%u\t=K\t%d\t%llu\t%llu%s\n", t, pools.n, (unsigned long long)(pools.used >> 10), (unsigned long long)(pools.size >> 10),
        pools.detail.c_str());
    Out("%u\t=L\t对象 %zu\t未结束 %zu\t音效库 %zu\tState %zu\tRTPC %zu\tSwitch %zu\t丢记录 %llu\t结束对不上 %llu\n", t, g_objs.size(),
        g_pending.size(), g_banks.size(), g_states.size(), g_rtpcs.size(), g_switches.size(), (unsigned long long)g_lost,
        (unsigned long long)g_endNoStart);
    // 各接口、各类指令的次数（距上次完整快照）
    {
        std::string s;
        char b[32];
        for (int i = 0; i < kSlotN; ++i) {
            const std::uint64_t v = g_slotCnt[i].load(std::memory_order_relaxed);
            if (v != g_slotPrev[i]) {
                std::snprintf(b, sizeof(b), "\t%d:%llu", i, (unsigned long long)(v - g_slotPrev[i]));
                s += b;
                g_slotPrev[i] = v;
            }
        }
        Out("%u\t=N%s\n", t, s.c_str());
        std::string y, x;
        for (int i = 0; i < 32; ++i) {
            const std::uint64_t pv = g_pushCnt[i].load(std::memory_order_relaxed), ev = g_execCnt[i].load(std::memory_order_relaxed);
            if (pv != g_pushPrev[i]) {
                std::snprintf(b, sizeof(b), "\t%d:%llu", i, (unsigned long long)(pv - g_pushPrev[i]));
                y += b;
                g_pushPrev[i] = pv;
            }
            if (ev != g_execPrev[i]) {
                std::snprintf(b, sizeof(b), "\t%d:%llu", i, (unsigned long long)(ev - g_execPrev[i]));
                x += b;
                g_execPrev[i] = ev;
            }
        }
        Out("%u\t=Y%s\n", t, y.c_str());
        Out("%u\t=X%s\n", t, x.c_str());
    }
    {
        std::string s;
        char b[48];
        for (const auto& kv : g_states) {
            std::snprintf(b, sizeof(b), "\t%u:%u", kv.first, kv.second);
            s += b;
        }
        Out("%u\t=S%s\n", t, s.c_str());
        s.clear();
        for (const auto& kv : g_rtpcs) {
            std::snprintf(b, sizeof(b), "\t%u:%.4g", kv.first, kv.second);
            s += b;
        }
        Out("%u\t=R%s\n", t, s.c_str());
    }
    // 最老的 30 个没结束的播放（卡住不走的声音）
    {
        std::vector<std::pair<std::uint32_t, Pending>> v;
        v.reserve(g_pending.size());
        for (const auto& kv : g_pending) v.push_back({kv.first, kv.second});
        const std::size_t k = std::min<std::size_t>(30, v.size());
        std::partial_sort(v.begin(), v.begin() + k, v.end(),
                          [](const std::pair<std::uint32_t, Pending>& a, const std::pair<std::uint32_t, Pending>& b) {
                              return a.second.t < b.second.t;
                          });
        std::string s;
        char b[80], o1[16];
        for (std::size_t i = 0; i < k; ++i) {
            std::snprintf(b, sizeof(b), "\t%u:%u:%s:%u", v[i].first, v[i].second.evt, ObjStr(v[i].second.obj, o1),
                          t - v[i].second.t);
            s += b;
        }
        Out("%u\t=P%s\n", t, s.c_str());
    }
    {
        std::string s;
        for (const auto& kv : g_banks) s += "\t" + std::to_string(kv.first) + ":" + std::to_string(kv.second.n) + ":" + kv.second.path;
        Out("%u\t=B%s\n", t, s.c_str());
    }
    // 库内存校验：在查的库、总 KB、已记基准 KB、查完几轮、变过的库、变过的格、读失败次数
    {
        std::uint64_t total = 0, based = 0;
        for (const auto& kv : g_mem) {
            total += kv.second.size;
            based += std::min<std::uint64_t>((std::uint64_t)kv.second.based * kUnit, kv.second.size);
        }
        Out("%u\t=I\t%zu\t%llu\t%llu\t%llu\t%u\t%llu\t%llu\n", t, g_mem.size(), (unsigned long long)(total >> 10),
            (unsigned long long)(based >> 10), (unsigned long long)g_memPasses, g_memChangedBanks,
            (unsigned long long)g_memChangedUnits, (unsigned long long)g_memReadFail);
    }
    // 听者位置（设过的才列）：听者号:x,y,z
    {
        std::string s;
        char b[64];
        for (int i = 0; i < 8; ++i) {
            if (!g_lis[i].set.load(std::memory_order_acquire)) continue;
            std::snprintf(b, sizeof(b), "\t%d:%.0f,%.0f,%.0f", i, g_lis[i].pos[0], g_lis[i].pos[1], g_lis[i].pos[2]);
            s += b;
        }
        Out("%u\t=H%s\n", t, s.c_str());
    }
    DWORD handles = 0;
    ::GetProcessHandleCount(::GetCurrentProcess(), &handles);
    Out("%u\t=V\t%llu\t%lu\n", t, (unsigned long long)PrivateMb(), (unsigned long)handles);
    akmeter::Snapshot(detail);
    std::fflush(g_f);
}

// 游戏状态：读盘、任务状态、插件重开步骤、玩家动作、快速重置开关。变了就记一行
struct GameCtx {
    int load = -1, scene = -1, restart = -1, quick = -1, ear = -2;
    std::uint32_t act = 0xFFFFFFFE;
};
GameCtx g_ctx;

void WatchGame()
{
    const std::uint32_t t = NowMs();
    int load = -1;
    if (const std::uintptr_t uib = P(game::pUiBase)) {
        if (const std::uintptr_t pui = P(uib + 0x278)) {
            if (const std::uintptr_t pl = P(pui + 0x20)) load = Rd<std::uint32_t>(pl + 0x1D04) != 0;
        }
    }
    const std::uintptr_t q = P(game::pQuest);
    const int scene = q ? (int)Rd<std::uint32_t>(q + 0x38) : -1;
    const int restart = inq::g.restart;
    const std::uint32_t qr = Rd<std::uint32_t>(game::kQuickReset);
    const int quick = qr == 5 ? 1 : (qr == 4 ? 0 : -1);
    std::uint32_t act = 0xFFFFFFFF;
    if (const std::uintptr_t a = P(game::pPlayerA)) {
        if (const std::uintptr_t pl = P(a + 0x108)) act = Rd<std::uint32_t>(pl + 0x62B8);
    }
    const int ear = earfix::State();   // 近身听声开关（见 earfix.h）
    if (ear != g_ctx.ear) Out("%u\tC\tear\t%d\n", t, ear);
    if (quick != g_ctx.quick) Out("%u\tC\tquick\t%d\n", t, quick);
    if (scene != g_ctx.scene) Out("%u\tC\tscene\t%d\n", t, scene);
    if (restart != g_ctx.restart) Out("%u\tC\trestart\t%d\n", t, restart);
    if (act != g_ctx.act) Out("%u\tC\tact\t%d\n", t, (int)act);
    if (load != g_ctx.load) Out("%u\tC\tload\t%d\n", t, load);
    const GameCtx prev = g_ctx;
    g_ctx = {load, scene, restart, quick, ear, act};
    if (prev.load == 1 && load == 0) {
        static int loads = 0;
        FullSnapshot("读盘完", ++loads <= 3);   // 开头几次带上效果器内存，出事后拿来对比
        g_lastFull = ::GetTickCount64();
    } else if (prev.restart == 0 && restart == 1) {
        FullSnapshot("重开");
        g_lastFull = ::GetTickCount64();
    }
}

void PruneOld(const std::wstring& dir)
{
    std::vector<std::wstring> names;
    WIN32_FIND_DATAW fd;
    HANDLE h = ::FindFirstFileW((dir + L"*.log").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) names.push_back(fd.cFileName);
    } while (::FindNextFileW(h, &fd));
    ::FindClose(h);
    std::sort(names.begin(), names.end());   // 文件名就是时刻，排序即先后
    for (std::size_t i = 0; i + 29 < names.size(); ++i) ::DeleteFileW((dir + names[i]).c_str());
}

bool OpenFile(const std::wstring& file, const char* version)
{
    ::QueryPerformanceFrequency(&g_qpf);
    ::QueryPerformanceCounter(&g_qp0);
    g_f = ::_wfopen(file.c_str(), L"wb");
    if (!g_f) return false;
    std::setvbuf(g_f, nullptr, _IOFBF, 1 << 18);
    g_path = file;
    SYSTEMTIME st;
    ::GetLocalTime(&st);
    Out("# Better-IN-Q %s 音效诊断 %04u-%02u-%02u %02u:%02u:%02u\n", version ? version : "", st.wYear, st.wMonth, st.wDay, st.wHour,
        st.wMinute, st.wSecond);
    g_on.store(true, std::memory_order_release);
    return true;
}

} // namespace

bool Install(const std::wstring& dir, const char* version, std::string& info)
{
    if (!g_f) {
        const std::wstring sub = dir + L"BetterINQ\\audiodiag\\";
        ::CreateDirectoryW((dir + L"BetterINQ").c_str(), nullptr);
        ::CreateDirectoryW(sub.c_str(), nullptr);
        PruneOld(sub);
        SYSTEMTIME st;
        ::GetLocalTime(&st);
        wchar_t name[64];
        std::swprintf(name, 64, L"%04u%02u%02u_%02u%02u%02u.log", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        if (!OpenFile(sub + name, version)) { info = Tr("记录文件打不开"); return false; }
        Log("音效诊断：记录写到 audiodiag\\%s", ToUtf8(name).c_str());
        akmeter::Init(NowMs, OutLine);
        // 这台机器的情况：读目录、问音频接口要一会儿，另开线程。后来才加载的模块，按标记键时补写
        std::thread([dir] {
            for (const std::string& l : envinfo::Collect(dir)) PushStr('?', 0, 0, 0, l);
        }).detach();
        std::uintptr_t tb = 0;
        std::size_t tl = 0;
        if (hook::TextRange(game::EXE, tb, tl)) {
            g_textLo = tb;
            g_textHi = tb + tl;
        }
    }
    std::string why;
    info.clear();
    if (!g_vtDone) {
        g_vtDone = InstallLib(why);
        if (!g_vtDone) info += Tr("Wwise 接口：") + why + Tr("；");
    }
    if (!g_bankDone) {
        why.clear();
        g_bankDone = InstallBank(why);
        if (!g_bankDone) info += Tr("音效库资源：") + (why.empty() ? std::string(Tr("改虚表失败")) : why) + Tr("；");
    }
    // 别的插件可能已经挂过这几处（遇到过入队那里被改掉）：串在它前面；实在挂不上，试几次就不等了，少一样照样记
    static int tries = 0;
    ++tries;
    struct { bool* done; std::uintptr_t at; std::size_t len; hook::Handler h; const std::uint8_t* want; std::size_t n; const char* name; } sites[] = {
        {&g_pushDone, kQueuePush, 5, OnPush, kPushHead, sizeof(kPushHead), "指令入队"},
        {&g_execDone, kQueueExec, 7, OnExec, kExecHead, sizeof(kExecHead), "指令执行"},
        {&g_endDone, kEndHandler, 5, OnEnd, kEndHead, sizeof(kEndHead), "播放结束"},
    };
    std::string note;
    for (auto& s : sites) {
        if (*s.done) continue;
        const int r = hook::InstallCtxHookChain(s.at, s.len, s.h, s.want, s.n, why);
        *s.done = r != 0;
        if (r == 0) info += std::string(Tr(s.name)) + Tr("：") + why + Tr("；");
        if (r == 2) note += std::string(Tr(s.name)) + Tr("：") + why + Tr("；");
    }
    static bool meter = false, meterSettled = false;
    static std::string meterInfo;
    if (!meterSettled) {
        bool retry = false;
        meter = akmeter::Install(meterInfo, retry);
        meterSettled = !retry;
    }
    if (!meter) info += Tr("电平计：") + meterInfo + Tr("；");
    const bool all = g_vtDone && g_bankDone && g_pushDone && g_execDone && g_endDone && meter;
    static std::string last;
    const std::string line = std::string("Wwise接口 ") + std::to_string(g_vtDone) + "\t音效库 " + std::to_string(g_bankDone) + "\t入队 " +
                             std::to_string(g_pushDone) + "\t执行 " + std::to_string(g_execDone) + "\tLoadBank错误码 " +
                             std::to_string(g_o.akLoadBank != nullptr) + "\t播放结束 " + std::to_string(g_endDone) + "\t空间参数 " +
                             std::to_string(g_o.setPos && g_o.setListener && g_o.rtpcObj && g_o.obsOcc) + "\t电平计 " + std::to_string(meter) +
                             "\t" + (note + info).c_str() + (meter && meterInfo != Tr("已开启") ? "电平计：" + meterInfo : std::string());
    if (line != last) {   // 重试时没变化就不重复写
        last = line;
        Out("%u\t#\t挂钩\t%s\n", NowMs(), line.c_str());
        std::fflush(g_f);
    }
    // 试过五次（十秒）还装不全就这样开始记；Wwise 一直没初始化时最多等一分半
    g_installed = all || (tries >= 5 && g_vtDone && meterSettled) || tries >= 45;
    if (g_installed) info = all ? Tr("已开启") : Tr("已开启，少了：") + info;
    return g_installed;
}

bool Installed() { return g_installed; }

void Tick()
{
    if (!g_f) return;
    Drain();
    akmeter::Tick();
    ScanBanks(kStepBytes);
    ConfirmSuspects();
    WatchGame();
    const ULONGLONG now = ::GetTickCount64();
    // 有声音明显变轻、出现坏样本：不等人按标记键，自己先做一次完整快照。
    // 头 5 次至少隔 1 分钟，之后至少隔 5 分钟：误报再多，后面真出问题时也轮得到
    if (akmeter::TakeAlarm()) g_alarmPending = true;
    if (g_alarmPending && now - g_lastAuto >= (g_autoSnaps < 5 ? 60000u : 300000u)) {
        g_alarmPending = false;
        g_lastAuto = g_lastFull = now;
        char why[32];
        std::snprintf(why, sizeof(why), "自动 %d", ++g_autoSnaps);
        ScanAllBanks();
        DumpDetail();
        FullSnapshot(why, true);
    }
    if (now - g_lastQuick >= 5000) {
        g_lastQuick = now;
        QuickSnapshot();
    }
    if (now - g_lastFull >= 60000) {
        g_lastFull = now;
        FullSnapshot("定时");
    }
    if (now - g_lastFlush >= 1000) {
        g_lastFlush = now;
        std::fflush(g_f);
    }
}

void Note(const std::string& utf8) { PushStr('#', 0, 0, 0, utf8); }

int Mark()
{
    if (!g_f) return 0;
    ++g_marks;
    PushStr('!', 0, 0, (std::uint32_t)g_marks, std::string());
    Drain();
    ScanAllBanks();   // 标记时把所有库立刻查一遍，结果在这次快照的 =I 和之前的 I 行里
    akmeter::Tick();
    DumpDetail();
    for (const std::string& m : envinfo::NewModules(g_mods)) Out("%u\t?\t%s\n", NowMs(), m.c_str());
    char why[32];
    std::snprintf(why, sizeof(why), "标记 %d", g_marks);
    FullSnapshot(why, true);
    g_lastFull = ::GetTickCount64();
    return g_marks;
}

// ---------------------------------------------------------------------------
namespace test {
bool Open(const std::wstring& file)
{
    const bool ok = OpenFile(file, "test");
    akmeter::Init(NowMs, OutLine);
    return ok;
}
void Post(std::uint32_t evt, std::uint32_t obj, std::uint32_t flags, std::uint32_t pid) { Push(kPost, evt, obj, flags, pid); }
void End(std::uint32_t pid, std::uint32_t obj) { Push(kEnd, pid, obj); }
void Register(std::uint32_t obj)
{
    SpaceReset(g_space[obj & (kSpaceN - 1)], obj);
    Push(kReg, obj, 1, 1);
}
void Unregister(std::uint32_t obj) { Push(kUnreg, obj, 1); }
void State(std::uint32_t group, std::uint32_t state) { Push(kState, group, state); }
void RtpcGlobal(std::uint32_t id, float v) { Push(kRtpcG, id, 0, 0, 0, v); }
void Switch(std::uint32_t group, std::uint32_t state, std::uint32_t obj) { Push(kSwitch, group, state, obj); }
void Bank(bool load, std::uint32_t id, int akResult, const char* path)
{
    PushStr(load ? 'L' : 'U', id, akResult, 0, path ? path : "-");
}
void BankAt(bool load, std::uint32_t id, const void* data, std::uint32_t size, const char* path)
{
    PushStr(load ? 'L' : 'U', id, 1, load ? size : 0, path ? path : "-", reinterpret_cast<std::uintptr_t>(data));
}
void CheckBanks(bool drainFirst)
{
    if (drainFirst) Drain();
    ScanAllBanks();
}
void Position(std::uint32_t obj, float x, float y, float z)
{
    const float p[3] = {x, y, z};
    NoteObjPos(obj, p);
}
void Listener(std::uint32_t idx, float x, float y, float z)
{
    const float p[3] = {x, y, z};
    NoteListener(p, idx);
}
void ObsOcc(std::uint32_t obj, std::uint32_t listener, float obs, float occ) { NoteObsOcc(obj, listener, obs, occ); }
void RtpcObj(std::uint32_t id, float v, std::uint32_t obj) { NoteRtpcObj(id, v, obj); }
void QueuePush(void* queue, void* cmd)
{
    hook::Ctx c{};
    c.rcx = reinterpret_cast<std::uint64_t>(queue);
    c.rdx = reinterpret_cast<std::uint64_t>(cmd);
    OnPush(&c);
}
void QueueExec(void* cmd)
{
    hook::Ctx c{};
    c.rdx = reinterpret_cast<std::uint64_t>(cmd);
    OnExec(&c);
}
void Close()
{
    Drain();
    akmeter::Tick();
    FullSnapshot("结束");
    g_on.store(false);
    if (g_f) std::fclose(g_f);
    g_f = nullptr;
}
} // namespace test

} // namespace audiodiag
