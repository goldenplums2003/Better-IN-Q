#include "hook.h"
#include "lang.h"

#include <windows.h>
#include <tlhelp32.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <mutex>

namespace hook {
namespace {

std::uintptr_t g_arena = 0;
std::size_t g_arenaSize = 0;
std::size_t g_arenaUsed = 0;
bool g_far = false;
// 跳板区：[g_caveLo, g_caveNext + 16) 还没用，从高往低分（别的工具找空白一般从低往高）
std::uintptr_t g_caveLo = 0, g_caveNext = 0;
std::mutex g_mx;

bool AllZero(std::uintptr_t a, std::size_t n)
{
    const std::uint8_t* p = reinterpret_cast<const std::uint8_t*>(a);
    for (std::size_t i = 0; i < n; ++i)
        if (p[i]) return false;
    return true;
}

// .text 的 VirtualSize 之后到页尾：映射成和代码一样可执行、内容是 0、镜像里没人用
void SetCaveAfter(std::uintptr_t hi)
{
    const std::uintptr_t lo = (hi + 16 + 15) & ~std::uintptr_t(15);   // 和最后一条指令隔开 16 字节
    const std::uintptr_t end = (hi + 0xFFF) & ~std::uintptr_t(0xFFF);
    MEMORY_BASIC_INFORMATION mbi{};
    const bool exec = ::VirtualQuery(reinterpret_cast<void*>(hi), &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT &&
                      (mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
    if (!exec || end < lo + 16) { g_caveLo = g_caveNext = 0; return; }
    g_caveLo = lo;
    g_caveNext = end - 16;
}

// 在跳板区放一条远跳，返回跳板地址（0 = 没地方了）。调用方持锁。
std::uintptr_t RelayLocked(std::uintptr_t to)
{
    for (; g_caveLo && g_caveNext >= g_caveLo; g_caveNext -= 16) {
        const std::uintptr_t a = g_caveNext;
        if (!AllZero(a, 16)) continue;   // 被别人用了：跳过
        std::uint8_t r[16] = {0xFF, 0x25, 0, 0, 0, 0};   // jmp [rip+0]
        std::memcpy(r + 6, &to, 8);
        r[14] = r[15] = 0xCC;
        DWORD old = 0;
        if (!::VirtualProtect(reinterpret_cast<void*>(a), 16, PAGE_EXECUTE_READWRITE, &old)) return 0;
        std::memcpy(reinterpret_cast<void*>(a), r, 16);
        DWORD tmp = 0;
        ::VirtualProtect(reinterpret_cast<void*>(a), 16, old, &tmp);
        ::FlushInstructionCache(::GetCurrentProcess(), reinterpret_cast<void*>(a), 16);
        g_caveNext -= 16;
        return a;
    }
    return 0;
}

bool InRel32(std::uintptr_t from, std::uintptr_t to)
{
    const std::int64_t d = (std::int64_t)to - (std::int64_t)from;
    return d >= INT32_MIN && d <= INT32_MAX;
}

std::uintptr_t TryAllocAt(std::uintptr_t addr, std::size_t size)
{
    void* p = ::VirtualAlloc(reinterpret_cast<void*>(addr), size,
                             MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    return reinterpret_cast<std::uintptr_t>(p);
}

int HexNibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

} // namespace

bool InitArena(std::uintptr_t lo, std::uintptr_t hi, std::size_t size, bool forceFar)
{
    std::lock_guard<std::mutex> lk(g_mx);
    if (g_arena) return true;
    SYSTEM_INFO si{};
    ::GetSystemInfo(&si);
    const std::uintptr_t gran = si.dwAllocationGranularity;   // 64KB

    // 先往模块下面找（CT 用的就是 0x13FF80000），再往上面找。整段都要在 rel32 内。
    const std::uintptr_t span = 0x70000000;   // 留余量，别贴着 2GB 边
    for (std::uintptr_t a = (lo - gran) & ~(gran - 1); !forceFar && a > gran && lo - a < span; a -= gran) {
        if (!InRel32(a, hi) || !InRel32(a + size, lo)) continue;
        if (std::uintptr_t p = TryAllocAt(a, size)) { g_arena = p; break; }
    }
    if (!g_arena && !forceFar) {
        for (std::uintptr_t a = (hi + gran) & ~(gran - 1); a - hi < span; a += gran) {
            if (!InRel32(lo, a + size)) break;
            if (std::uintptr_t p = TryAllocAt(a, size)) { g_arena = p; break; }
        }
    }
    if (!g_arena) {
        // 附近全被占了（游戏起来后会一大片一大片地预留）：内存随便放，挂钩走 .text 尾部的跳板
        g_arena = reinterpret_cast<std::uintptr_t>(
            ::VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT | MEM_TOP_DOWN, PAGE_EXECUTE_READWRITE));
        if (!g_arena) return false;
        g_far = true;
        SetCaveAfter(hi);
    }
    g_arenaSize = size;
    g_arenaUsed = 0;
    std::memset(reinterpret_cast<void*>(g_arena), 0xCC, size);
    return true;
}

std::uintptr_t ArenaBase() { return g_arena; }
bool ArenaFar() { return g_far; }

std::size_t CaveFree()
{
    std::lock_guard<std::mutex> lk(g_mx);
    return (g_caveLo && g_caveNext >= g_caveLo) ? g_caveNext + 16 - g_caveLo : 0;
}

void TestSetCave(std::uintptr_t lo, std::uintptr_t hi)
{
    std::lock_guard<std::mutex> lk(g_mx);
    g_caveLo = (lo + 15) & ~std::uintptr_t(15);
    g_caveNext = (hi & ~std::uintptr_t(15)) - 16;
}

std::uintptr_t Commit(const Emitter& e)
{
    std::lock_guard<std::mutex> lk(g_mx);
    if (!g_arena) return 0;
    const std::size_t at = (g_arenaUsed + 15) & ~std::size_t(15);
    if (at + e.size() > g_arenaSize) return 0;
    std::memcpy(reinterpret_cast<void*>(g_arena + at), e.bytes().data(), e.size());
    g_arenaUsed = at + e.size();
    ::FlushInstructionCache(::GetCurrentProcess(), reinterpret_cast<void*>(g_arena + at), e.size());
    return g_arena + at;
}

bool WriteMem(std::uintptr_t addr, const void* bytes, std::size_t n)
{
    // 别的插件可能同时在改同一页：它改完把页还原成只读，我们这时候直接写就崩（12-24 Better-IN-Q 和咒灵操术
    // 启动时前后几毫秒改同一张 DirectInput 虚表撞上过）。交给系统写，写不进去只返回失败，隔一会儿重来
    constexpr DWORD kExec = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    void* const at = reinterpret_cast<void*>(addr);
    for (int i = 0; i < 100; ++i) {
        DWORD old = 0, tmp = 0;
        if (!::VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old)) return false;
        SIZE_T done = 0;
        const bool ok = ::WriteProcessMemory(::GetCurrentProcess(), at, bytes, n, &done) && done == n;
        // 数据页不还原成只读：别的插件可能正写到一半，还原了崩的就是它
        ::VirtualProtect(at, n, (old & kExec) ? old : PAGE_READWRITE, &tmp);
        if (ok) {
            ::FlushInstructionCache(::GetCurrentProcess(), at, n);
            return true;
        }
        ::Sleep(i < 20 ? 0 : 1);
    }
    return false;
}

bool PatchJump(std::uintptr_t site, std::size_t len, std::uintptr_t stub)
{
    if (len < 5 || len > 16 || !stub) return false;
    if (!InRel32(site + 5, stub)) {   // arena 太远：经 .text 尾部的跳板过去
        std::lock_guard<std::mutex> lk(g_mx);
        stub = RelayLocked(stub);
        if (!stub || !InRel32(site + 5, stub)) return false;
    }
    std::uint8_t p[16];
    p[0] = 0xE9;
    const std::int32_t rel = (std::int32_t)((std::int64_t)stub - (std::int64_t)(site + 5));
    std::memcpy(p + 1, &rel, 4);
    for (std::size_t i = 5; i < len; ++i) p[i] = 0x90;
    return WriteMem(site, p, len);
}

bool InstallCtxHook(std::uintptr_t site, std::size_t len, Handler h,
                    const std::uint8_t* displaced, std::size_t dlen)
{
    Emitter e(256);
    // ---- 保存现场 ----
    e.b({0x9C});                                        // pushfq
    e.b({0x50, 0x51, 0x52, 0x53, 0x55, 0x56, 0x57});    // push rax rcx rdx rbx rbp rsi rdi
    for (std::uint8_t r = 0; r < 8; ++r) e.b({0x41, std::uint8_t(0x50 + r)});   // push r8..r15
    e.b({0x48, 0x89, 0xE5});                            // mov rbp, rsp      (rbp = &Ctx)
    e.b({0x48, 0x83, 0xEC, 0x60});                      // sub rsp, 0x60
    e.b({0x48, 0x83, 0xE4, 0xF0});                      // and rsp, -16
    for (std::uint8_t n = 0; n < 6; ++n)                // movdqa [rsp+n*16], xmmN
        e.b({0x66, 0x0F, 0x7F, std::uint8_t(0x44 | (n << 3)), 0x24, std::uint8_t(n * 16)});
    e.b({0x48, 0x83, 0xEC, 0x20});                      // sub rsp, 0x20     (shadow space)
    e.b({0x48, 0x89, 0xE9});                            // mov rcx, rbp
    e.b({0x48, 0xB8}).u64(reinterpret_cast<std::uint64_t>(h));   // mov rax, handler
    e.b({0xFF, 0xD0});                                  // call rax
    e.b({0x48, 0x83, 0xC4, 0x20});                      // add rsp, 0x20
    for (std::uint8_t n = 0; n < 6; ++n)                // movdqa xmmN, [rsp+n*16]
        e.b({0x66, 0x0F, 0x6F, std::uint8_t(0x44 | (n << 3)), 0x24, std::uint8_t(n * 16)});
    e.b({0x48, 0x89, 0xEC});                            // mov rsp, rbp
    for (int r = 7; r >= 0; --r) e.b({0x41, std::uint8_t(0x58 + r)});   // pop r15..r8
    e.b({0x5F, 0x5E, 0x5D, 0x5B, 0x5A, 0x59, 0x58});    // pop rdi rsi rbp rbx rdx rcx rax
    e.b({0x9D});                                        // popfq
    // ---- 被覆盖的原指令，然后回去 ----
    e.raw(displaced, dlen);
    e.jmpAbs(site + len);

    const std::uintptr_t stub = Commit(e);
    return stub && PatchJump(site, len, stub);
}

namespace {

bool SafeRead(std::uintptr_t a, void* buf, std::size_t n)
{
    SIZE_T got = 0;
    return ::ReadProcessMemory(::GetCurrentProcess(), reinterpret_cast<const void*>(a), buf, n, &got) && got == n;
}

// a 处是一条无条件跳转时返回它要去的地方（E9 rel32、FF 25 [rip+d]、48 B8 imm64 / FF E0），不是返回 0
std::uintptr_t JumpTarget(std::uintptr_t a)
{
    std::uint8_t b[14] = {};
    if (!SafeRead(a, b, sizeof(b))) return 0;
    std::int32_t d = 0;
    std::uint64_t q = 0;
    if (b[0] == 0xE9) {
        std::memcpy(&d, b + 1, 4);
        return a + 5 + (std::intptr_t)d;
    }
    if (b[0] == 0xFF && b[1] == 0x25) {
        std::memcpy(&d, b + 2, 4);
        return SafeRead(a + 6 + (std::intptr_t)d, &q, 8) ? (std::uintptr_t)q : 0;
    }
    if (b[0] == 0x48 && b[1] == 0xB8 && b[10] == 0xFF && b[11] == 0xE0) {
        std::memcpy(&q, b + 2, 8);
        return (std::uintptr_t)q;
    }
    return 0;
}

} // namespace

std::string OwnerOf(std::uintptr_t addr)
{
    for (int k = 0; k < 4 && addr; ++k, addr = JumpTarget(addr)) {
        HMODULE m = nullptr;
        if (!::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                  reinterpret_cast<LPCWSTR>(addr), &m) || !m)
            continue;
        wchar_t path[MAX_PATH] = {};
        if (!::GetModuleFileNameW(m, path, MAX_PATH)) return "";
        const wchar_t* s = std::wcsrchr(path, L'\\');
        char out[MAX_PATH * 3] = {};
        ::WideCharToMultiByte(CP_UTF8, 0, s ? s + 1 : path, -1, out, sizeof(out), nullptr, nullptr);
        return out;
    }
    return "";
}

int InstallCtxHookChain(std::uintptr_t site, std::size_t len, Handler h,
                        const std::uint8_t* want, std::size_t n, std::string& why)
{
    why.clear();
    std::uint8_t now[16] = {};
    if (n > sizeof(now) || !SafeRead(site, now, n < 14 ? 14 : n)) { why = Tr("读不了"); return 0; }
    if (std::memcmp(now, want, n) == 0) {
        if (InstallCtxHook(site, len, h, want, len)) return 1;
        why = Tr("内存或跳板不够");
        return 0;
    }
    char hex[48] = {};
    for (int i = 0; i < 14; ++i) std::snprintf(hex + 3 * i, 4, "%02x ", now[i]);
    const std::uintptr_t to = JumpTarget(site);
    if (!to) { why = std::string(Tr("字节不符 ")) + hex; return 0; }
    const std::string who = OwnerOf(to);
    // 「被覆盖的原指令」换成一条绝对跳转：调完我们的，照旧去它那里
    std::uint8_t go[14] = {0xFF, 0x25, 0, 0, 0, 0};
    const std::uint64_t t = to;
    std::memcpy(go + 6, &t, 8);
    const bool ok = InstallCtxHook(site, 5, h, go, sizeof(go));
    why = std::string(ok ? Tr("串在 ") : Tr("挂不上，已被改 ")) + (who.empty() ? Tr("不明模块") : who) + (ok ? Tr(" 前面 ") : " ") + hex;
    return ok ? 2 : 0;
}

bool InstallCallGate(std::uintptr_t site, volatile std::int32_t* flag,
                     std::int32_t skipWhen, std::int32_t setOnSkip)
{
    const std::uint8_t* s = reinterpret_cast<const std::uint8_t*>(site);
    if (s[0] != 0xE8) return false;
    std::int32_t rel = 0;
    std::memcpy(&rel, s + 1, 4);
    const std::uintptr_t target = site + 5 + (std::intptr_t)rel;
    if (skipWhen < -128 || skipWhen > 127) return false;

    Emitter e(64);
    e.b({0x50});                                                         // push rax
    e.b({0x48, 0xB8}).u64(reinterpret_cast<std::uint64_t>(flag));        // mov rax, flag
    e.b({0x83, 0x38, std::uint8_t(skipWhen)});                           // cmp dword [rax], skipWhen
    if (setOnSkip >= 0) {
        e.b({0x75, 0x06});                                               // jne +6
        e.b({0xC7, 0x00}).u32((std::uint32_t)setOnSkip);                 // mov dword [rax], setOnSkip
    }                                                                    // （mov 不动标志位）
    e.b({0x58});                                                         // pop rax
    e.b({0x74, 0x10});                                                   // je skip（跳过下面 16 字节）
    e.callAbs(target);                                                   // call 原目标
    e.jmpAbs(site + 5);                                                  // skip: 回去
    const std::uintptr_t stub = Commit(e);
    return stub && PatchJump(site, 5, stub);
}

std::vector<std::uintptr_t> FindAll(std::uintptr_t begin, std::size_t len, const char* pattern)
{
    std::vector<int> pat;
    for (const char* p = pattern; *p;) {
        if (*p == ' ') { ++p; continue; }
        if (p[0] == '?') { pat.push_back(-1); p += (p[1] == '?') ? 2 : 1; continue; }
        const int hi = HexNibble(p[0]), lo = HexNibble(p[1]);
        if (hi < 0 || lo < 0) return {};
        pat.push_back(hi * 16 + lo);
        p += 2;
    }
    std::vector<std::uintptr_t> hits;
    if (pat.empty() || pat[0] < 0 || len < pat.size()) return hits;
    const std::uint8_t* base = reinterpret_cast<const std::uint8_t*>(begin);
    const std::uint8_t* end = base + len - pat.size() + 1;
    for (const std::uint8_t* q = base; q < end;) {
        q = static_cast<const std::uint8_t*>(std::memchr(q, pat[0], end - q));
        if (!q) break;
        bool ok = true;
        for (std::size_t i = 1; i < pat.size(); ++i)
            if (pat[i] >= 0 && q[i] != pat[i]) { ok = false; break; }
        if (ok) hits.push_back(reinterpret_cast<std::uintptr_t>(q));
        ++q;
    }
    return hits;
}

int ReplaceModulePointers(std::uintptr_t base, void* oldPtr, void* newPtr, const void* skipLo, const void* skipHi,
                          std::string* where)
{
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    int n = 0;
    for (WORD k = 0; k < nt->FileHeader.NumberOfSections; ++k) {
        if (sec[k].Characteristics & IMAGE_SCN_MEM_EXECUTE) continue;
        const std::uintptr_t a = base + sec[k].VirtualAddress;
        const std::size_t len = sec[k].Misc.VirtualSize & ~std::size_t(7);
        for (std::size_t o = 0; o < len; o += 8) {
            void** slot = reinterpret_cast<void**>(a + o);
            if (*slot != oldPtr) continue;
            if (skipLo && reinterpret_cast<const void*>(slot) >= skipLo && reinterpret_cast<const void*>(slot) < skipHi)
                continue;
            if (!WriteMem(reinterpret_cast<std::uintptr_t>(slot), &newPtr, sizeof(newPtr))) continue;   // 没写进去不算
            if (where) {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%.8s+%zx ", reinterpret_cast<const char*>(sec[k].Name), o);
                *where += buf;
            }
            ++n;
        }
    }
    return n;
}

bool TextRange(std::uintptr_t moduleBase, std::uintptr_t& begin, std::size_t& len)
{
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(moduleBase);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(moduleBase + dos->e_lfanew);
    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (std::memcmp(sec[i].Name, ".text", 5) == 0) {
            begin = moduleBase + sec[i].VirtualAddress;
            len = sec[i].Misc.VirtualSize;
            return true;
        }
    }
    return false;
}

namespace {

std::mutex g_chainMx;
std::vector<std::pair<void*, void*>> g_chain;   // (系统函数, 我们换成的函数)

bool g_noEnum = false;   // 测试用：模拟游戏里枚举模块的系统函数失败
std::string g_diag;      // 最近一次找别的插件的情况（找不到格子时给日志用）

// 进程里加载的模块。游戏里 K32EnumProcessModules 和 Toolhelp 快照都可能失败（实测两个插件谁也找不到谁），
// 所以先按已知的插件名直接找，再合并两种枚举的结果
std::vector<HMODULE> ListModules(int& viaPsapi, int& viaSnap)
{
    std::vector<HMODULE> mods;
    auto add = [&](HMODULE m) {
        if (m && std::find(mods.begin(), mods.end(), m) == mods.end()) mods.push_back(m);
    };
    for (const wchar_t* n : {L"JureiSojutsu.dll", L"BetterINQ.dll"}) add(::GetModuleHandleW(n));
    viaPsapi = viaSnap = -1;
    if (g_noEnum) return mods;
    typedef BOOL(WINAPI * EnumFn)(HANDLE, HMODULE*, DWORD, LPDWORD);
    static const EnumFn enumMods =
        reinterpret_cast<EnumFn>(::GetProcAddress(::GetModuleHandleW(L"kernel32.dll"), "K32EnumProcessModules"));
    if (enumMods) {
        std::vector<HMODULE> buf(1024);
        DWORD need = 0;
        if (enumMods(::GetCurrentProcess(), buf.data(), (DWORD)(buf.size() * sizeof(HMODULE)), &need)) {
            const std::size_t n = std::min<std::size_t>(buf.size(), need / sizeof(HMODULE));
            viaPsapi = (int)n;
            for (std::size_t i = 0; i < n; ++i) add(buf[i]);
        }
    }
    for (int attempt = 0; attempt < 3; ++attempt) {   // 模块表正在变时会报 ERROR_BAD_LENGTH，按文档重试
        HANDLE snap = ::CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, ::GetCurrentProcessId());
        if (snap == INVALID_HANDLE_VALUE) continue;
        MODULEENTRY32W me{};
        me.dwSize = sizeof(me);
        viaSnap = 0;
        for (BOOL ok = ::Module32FirstW(snap, &me); ok; ok = ::Module32NextW(snap, &me)) {
            ++viaSnap;
            add(me.hModule);
        }
        ::CloseHandle(snap);
        break;
    }
    return mods;
}

// 别的模块（插件）报出来的、它们换掉 api 用的函数
std::vector<void*> ForeignHooksFor(void* api, void* ours)
{
    std::vector<void*> out;
    HMODULE self = nullptr;
    ::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         reinterpret_cast<LPCWSTR>(&ForeignHooksFor), &self);
    int viaPsapi = 0, viaSnap = 0, exporters = 0;
    const std::vector<HMODULE> mods = ListModules(viaPsapi, viaSnap);
    typedef void* (*HookForFn)(void*);
    std::string who;
    for (HMODULE m : mods) {
        if (m == self) continue;
        const HookForFn f = reinterpret_cast<HookForFn>(::GetProcAddress(m, "InputHookFor"));
        if (!f) continue;
        ++exporters;
        void* h = f(api);
        char name[MAX_PATH] = {};
        ::GetModuleFileNameA(m, name, MAX_PATH);
        const char* base = std::strrchr(name, '\\');
        who += std::string(base ? base + 1 : name) + (h ? Tr("（有）") : Tr("（无）")) + " ";
        if (h && h != ours && h != api) out.push_back(h);
    }
    char d[160];
    std::snprintf(d, sizeof(d), Tr("模块 %zu 个（K32Enum %d、快照 %d），导出 InputHookFor 的 %d 个："), mods.size(), viaPsapi,
                  viaSnap, exporters);
    g_diag = d + who;
    return out;
}

} // namespace

int ReplaceChained(std::uintptr_t base, void* api, void* newPtr, void** orig, std::string* where)
{
    // 先登记：别的插件这时来问，也能接到我们后面
    {
        std::lock_guard<std::mutex> lk(g_chainMx);
        g_chain.emplace_back(api, newPtr);
    }
    // 别的插件的钩子排前面：换到了它的，我们的「原函数」就是它（它再调系统的）。
    // 系统函数本身的指针也换（有的格子它没换到），这些格子经过我们以后同样走它那一层
    std::vector<void*> cands = ForeignHooksFor(api, newPtr);
    const bool foreign = !cands.empty();
    cands.push_back(api);
    void* chosen = nullptr;
    int total = 0;
    for (void* c : cands) {
        if (!chosen) *orig = c;   // 换之前就设好：换完的下一瞬间游戏就可能调进来
        const int n = ReplaceModulePointers(base, c, newPtr, orig, orig + 1, where);
        if (!n) continue;
        total += n;
        if (!chosen) chosen = c;
    }
    if (!chosen) {
        *orig = api;   // 一处都没找到：「原函数」还是系统的，调到也不出错
        std::lock_guard<std::mutex> lk(g_chainMx);
        for (auto it = g_chain.begin(); it != g_chain.end(); ++it)
            if (it->first == api && it->second == newPtr) { g_chain.erase(it); break; }
        return 0;
    }
    if (where && foreign && chosen != api) *where += Tr("（位于其他插件之后）");
    return total;
}

std::string ChainDiag() { return g_diag; }
void TestNoModuleEnum(bool on) { g_noEnum = on; }

void* ChainHookFor(void* api)
{
    std::lock_guard<std::mutex> lk(g_chainMx);
    for (const auto& p : g_chain)
        if (p.first == api) return p.second;
    return nullptr;
}

} // namespace hook
