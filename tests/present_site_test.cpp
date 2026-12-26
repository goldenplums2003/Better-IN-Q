// 面板挂在游戏调用 Present 的地方：和 Steam 覆盖层、DLSS4 模组的 Reflex、咒灵操术一起装时会不会成环、画不画得出来。
//
// 在游戏的固定地址上摆好 15.23 里调 Present 的那两小段代码（D3D11 1423AA320、D3D12 1423AA1D0），
// 每帧从那里调真的交换链；面板用插件的真代码（overlay.cpp）。
//   · 假 Steam：谁建了交换链，就把虚表 Present 格子里当前的函数在开头再挂一遍，「原函数」只存一份
//   · 假 DLSS4：第一次见到游戏的交换链就把 Present 格子换成自己的，之后不还
//   · 假咒灵操术：在紧跟着的 mov rax,[rcx] ; call [rax+40] 上挂钩子
// 不带参数 = 把所有组合各开一个子进程跑一遍；带参数 = 只跑那一种
// 测试程序自己不能占 0x140000000，编译时要加 -Wl,--image-base,0x200000000
#include <windows.h>
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_4.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "../src/hook.h"
#include "../src/overlay.h"
#include "imgui.h"

namespace {
using PresentFn = HRESULT(WINAPI*)(IDXGISwapChain*, UINT, UINT);

void WriteCode(void* at, const void* p, std::size_t n)
{
    DWORD o;
    ::VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &o);
    std::memcpy(at, p, n);
    ::VirtualProtect(at, n, o, &o);
    ::FlushInstructionCache(::GetCurrentProcess(), at, n);
}
void SetSlot(void** at, void* v)
{
    DWORD o;
    ::VirtualProtect(at, 8, PAGE_READWRITE, &o);
    *at = v;
    ::VirtualProtect(at, 8, o, &o);
}

// ---------------------------------------------------------------- 假 Steam
// 用 int3 + 单步代替改字节的跳转，免得自己搬指令
struct Patched { std::uint8_t* f; std::uint8_t old; } g_p[8];
int g_pn = 0;
std::uint8_t *g_last = nullptr, *g_bypass = nullptr, *g_step = nullptr;   // g_last：「原函数」只存最后一次挂的
int g_depth = 0, g_loops = 0, g_steamFrames = 0, g_created = 0;

HRESULT WINAPI SteamPresent(IDXGISwapChain* sc, UINT s, UINT f)
{
    if (++g_depth == 1) ++g_steamFrames;
    if (g_depth > 40) { ++g_loops; --g_depth; return S_OK; }   // 真游戏里会栈溢出，这里拦下来记数
    g_bypass = g_last;
    const HRESULT hr = reinterpret_cast<PresentFn>(g_last)(sc, s, f);
    --g_depth;
    return hr;
}
LONG CALLBACK Veh(EXCEPTION_POINTERS* e)
{
    CONTEXT* c = e->ContextRecord;
    std::uint8_t* at = static_cast<std::uint8_t*>(e->ExceptionRecord->ExceptionAddress);
    const std::uint8_t cc = 0xCC;
    if (e->ExceptionRecord->ExceptionCode == EXCEPTION_SINGLE_STEP && g_step) {
        WriteCode(g_step, &cc, 1);
        g_step = nullptr;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_BREAKPOINT) return EXCEPTION_CONTINUE_SEARCH;
    for (int i = 0; i < g_pn; ++i) {
        if (g_p[i].f != at) continue;
        if (g_bypass == at) {   // 从 Steam 里调「原函数」：放过这一次
            g_bypass = nullptr;
            WriteCode(at, &g_p[i].old, 1);
            g_step = at;
            c->EFlags |= 0x100;
            c->Rip = reinterpret_cast<DWORD64>(at);
        } else {
            c->Rip = reinterpret_cast<DWORD64>(SteamPresent);
        }
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
bool g_steam = false;
void Created(IUnknown* sc)
{
    ++g_created;
    if (!g_steam) return;
    std::uint8_t* f = reinterpret_cast<std::uint8_t*>((*reinterpret_cast<void***>(sc))[8]);
    for (int i = 0; i < g_pn; ++i) if (g_p[i].f == f) return;
    if (f == reinterpret_cast<std::uint8_t*>(SteamPresent) || g_pn == 8) return;
    g_p[g_pn++] = {f, *f};
    g_last = f;
    const std::uint8_t cc = 0xCC;
    WriteCode(f, &cc, 1);
}
using Create10 = HRESULT(WINAPI*)(IDXGIFactory*, IUnknown*, DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**);
using Create24 = HRESULT(WINAPI*)(IDXGIFactory2*, IUnknown*, const DXGI_SWAP_CHAIN_DESC1*, IDXGIOutput*, IDXGISwapChain1**);
Create10 g_o10;
Create24 g_o24;
HRESULT WINAPI Hk10(IDXGIFactory* a, IUnknown* b, DXGI_SWAP_CHAIN_DESC* c, IDXGISwapChain** d)
{
    const HRESULT h = g_o10(a, b, c, d);
    if (SUCCEEDED(h)) Created(*d);
    return h;
}
HRESULT WINAPI Hk24(IDXGIFactory2* a, IUnknown* b, const DXGI_SWAP_CHAIN_DESC1* c, IDXGIOutput* o, IDXGISwapChain1** d)
{
    const HRESULT h = g_o24(a, b, c, o, d);
    if (SUCCEEDED(h)) Created(*d);
    return h;
}

// ---------------------------------------------------------------- 假 DLSS4
PresentFn g_dOrig = nullptr;
int g_dlssFrames = 0;
HRESULT WINAPI DlssPresent(IDXGISwapChain* sc, UINT s, UINT f) { ++g_dlssFrames; return g_dOrig(sc, s, f); }
void DlssHook(IDXGISwapChain* sc)
{
    void** slot = &(*reinterpret_cast<void***>(sc))[8];
    g_dOrig = reinterpret_cast<PresentFn>(*slot);
    SetSlot(slot, reinterpret_cast<void*>(DlssPresent));
}

// ---------------------------------------------------------------- 假游戏
constexpr std::uintptr_t kPage = 0x1423A0000;
// 前后是测试自己配的开头和结尾，中间（1423AA320 起 26 字节、1423AA1D0 起 29 字节）和游戏一样
const std::uint8_t kCode11[] = {   // 1423AA300：f(渲染器, sync)
    0x53, 0x57, 0x56, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0xF9, 0x33, 0xDB, 0x44, 0x8B, 0xF2, 0xEB, 0x0D,
    0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC,
    0x8B, 0xC3, 0x45, 0x33, 0xC0, 0x48, 0x83, 0xC0, 0x49, 0x41, 0x8B, 0xD6, 0x48, 0x8D, 0x04, 0xC0,
    0x48, 0x8B, 0x0C, 0xC7, 0x48, 0x8B, 0x01, 0xFF, 0x50, 0x40,
    0x48, 0x83, 0xC4, 0x28, 0x41, 0x5E, 0x5E, 0x5F, 0x5B, 0xC3};
const std::uint8_t kCode12[] = {   // 1423AA1B7：f(渲染器, sync, 允许撕裂)
    0x53, 0x41, 0x54, 0x41, 0x55, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0xD9, 0x45, 0x33, 0xE4,
    0x44, 0x8B, 0xEA, 0x45, 0x8B, 0xF8, 0x66, 0x90,
    0x4B, 0x8D, 0x0C, 0xE4, 0x48, 0x8B, 0x8C, 0xCB, 0x70, 0x14, 0x00, 0x00, 0x41, 0x8B, 0xD5, 0x45, 0x0F, 0xB6, 0xC7,
    0x41, 0xC1, 0xE0, 0x09, 0x48, 0x8B, 0x01, 0xFF, 0x50, 0x40,
    0x48, 0x83, 0xC4, 0x28, 0x41, 0x5F, 0x41, 0x5D, 0x41, 0x5C, 0x5B, 0xC3};
constexpr std::uintptr_t kFn11 = 0x1423AA300, kFn12 = 0x1423AA1B7;
using GamePresent = HRESULT (*)(void*, UINT, UINT);

// ---------------------------------------------------------------- 假咒灵操术 / 抢了同一处的别的插件
int g_jurei = 0, g_jureiBad = 0, g_other = 0;
IDXGISwapChain* g_sc = nullptr;
UINT g_wantFlags = 0;
void OnJurei(hook::Ctx* c)
{
    ++g_jurei;
    if (c->rcx != reinterpret_cast<std::uint64_t>(g_sc) || static_cast<UINT>(c->r8) != g_wantFlags || c->rdx != 0) ++g_jureiBad;
}
void OnOther(hook::Ctx*) { ++g_other; }
bool HookJurei()
{
    const std::uint8_t b[] = {0x48, 0x8B, 0x01, 0xFF, 0x50, 0x40};
    for (const std::uintptr_t a : {std::uintptr_t(0x1423AA334), std::uintptr_t(0x1423AA1E7)})
        if (std::memcmp(reinterpret_cast<void*>(a), b, 6) != 0 || !hook::InstallCtxHook(a, 6, OnJurei, b, 6)) return false;
    return true;
}
bool HookOther()
{
    const std::uint8_t a[] = {0x48, 0x8D, 0x04, 0xC0, 0x48, 0x8B, 0x0C, 0xC7}, b[] = {0x41, 0x8B, 0xD5, 0x45, 0x0F, 0xB6, 0xC7};
    return hook::InstallCtxHook(0x1423AA32C, 8, OnOther, a, 8) && hook::InstallCtxHook(0x1423AA1DC, 7, OnOther, b, 7);
}

int g_draws = 0, g_done = 0, g_fail = 0;
void OnInit(float) { ImGui::GetIO().Fonts->AddFontDefault(); }
void OnDraw(float, float)
{
    ImGui::Begin("x");
    ImGui::Text("hi");
    ImGui::End();
    ++g_draws;
}
void Check(bool ok, const char* what)
{
    if (!ok) { ++g_fail; std::printf("     FAIL %s\n", what); }
}

struct Case { const char* name; int api; bool steam, dlss; int other; };
// other：0 没有别的插件，1 咒灵操术先挂，2 咒灵操术后挂，3 有插件抢了我们要挂的那一处，4 那里的字节对不上（游戏版本不同）
const Case kCases[] = {
    {"D3D11，什么都没装", 11, false, false, 0},
    {"D3D11，Steam 覆盖层", 11, true, false, 0},
    {"D3D11，Steam 覆盖层 + DLSS4", 11, true, true, 0},
    {"D3D11，Steam 覆盖层 + DLSS4，咒灵操术先挂", 11, true, true, 1},
    {"D3D11，Steam 覆盖层 + DLSS4，咒灵操术后挂", 11, true, true, 2},
    {"D3D11，Steam 覆盖层 + DLSS4，别的插件占了同一处", 11, true, true, 3},
    {"D3D11，字节对不上，退回挂虚表", 11, false, false, 4},
    {"D3D12，什么都没装", 12, false, false, 0},
    {"D3D12，Steam 覆盖层 + DLSS4", 12, true, true, 0},
    {"D3D12，Steam 覆盖层 + DLSS4，咒灵操术先挂", 12, true, true, 1},
    {"D3D12，Steam 覆盖层 + DLSS4，咒灵操术后挂", 12, true, true, 2},
    {"D3D12，字节对不上，退回挂虚表", 12, false, false, 4},
};

int RunCase(const Case& k)
{
    g_steam = k.steam;
    void* page = ::VirtualAlloc(reinterpret_cast<void*>(kPage), 0x10000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!page) { std::printf("占不到游戏的地址，编译时要加 -Wl,--image-base,0x200000000\n"); return 2; }
    std::memset(page, 0xCC, 0xF000);
    std::memcpy(reinterpret_cast<void*>(kFn11), kCode11, sizeof(kCode11));
    std::memcpy(reinterpret_cast<void*>(kFn12), kCode12, sizeof(kCode12));
    if (k.other == 4) {   // mov edx,r13d 换一种编码：意思一样，字节不同
        const std::uint8_t b[] = {0x44, 0x89, 0xEA};
        std::memcpy(reinterpret_cast<void*>(0x1423AA1DC), b, sizeof(b));
    }
    hook::InitArena(kPage, kPage + 0xF000);

    ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = ::DefWindowProcW;
    wc.hInstance = ::GetModuleHandleW(nullptr);
    wc.lpszClassName = L"binq_present_site";
    ::RegisterClassExW(&wc);
    HWND hw = ::CreateWindowExW(0, wc.lpszClassName, L"MHW", WS_OVERLAPPEDWINDOW, 0, 0, 1296, 759, nullptr, nullptr, wc.hInstance, nullptr);
    overlay::SetDebugGameWindowClass(L"binq_present_site");
    overlay::SetDebugForeground(hw);

    IDXGIFactory4* fac = nullptr;
    IDXGIAdapter* warp = nullptr;
    ::CreateDXGIFactory2(0, __uuidof(IDXGIFactory4), reinterpret_cast<void**>(&fac));
    fac->EnumWarpAdapter(__uuidof(IDXGIAdapter), reinterpret_cast<void**>(&warp));
    {
        ::AddVectoredExceptionHandler(1, Veh);
        void** v = *reinterpret_cast<void***>(fac);
        g_o10 = reinterpret_cast<Create10>(v[10]);
        g_o24 = reinterpret_cast<Create24>(v[24]);
        SetSlot(&v[10], reinterpret_cast<void*>(Hk10));
        SetSlot(&v[24], reinterpret_cast<void*>(Hk24));
    }

    ID3D11Device* d11 = nullptr;
    ID3D12Device* d12 = nullptr;
    ID3D12CommandQueue* q = nullptr;
    ID3D12CommandAllocator* al = nullptr;
    ID3D12GraphicsCommandList* cl = nullptr;
    ID3D12Fence* fence = nullptr;
    UINT64 fv = 0;
    IUnknown* owner = nullptr;
    if (k.api == 11) {
        ::D3D11CreateDevice(warp, D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &d11, nullptr, nullptr);
        owner = d11;
    } else {
        ::D3D12CreateDevice(warp, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), reinterpret_cast<void**>(&d12));
        D3D12_COMMAND_QUEUE_DESC qd{};
        d12->CreateCommandQueue(&qd, __uuidof(ID3D12CommandQueue), reinterpret_cast<void**>(&q));
        d12->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), reinterpret_cast<void**>(&al));
        d12->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, al, nullptr, __uuidof(ID3D12GraphicsCommandList), reinterpret_cast<void**>(&cl));
        cl->Close();
        d12->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), reinterpret_cast<void**>(&fence));
        owner = q;
    }
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 3;
    sd.BufferDesc.Width = 1280;
    sd.BufferDesc.Height = 720;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hw;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = k.api == 12 ? DXGI_SWAP_EFFECT_FLIP_DISCARD : DXGI_SWAP_EFFECT_DISCARD;
    sd.Flags = k.api == 12 ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
    if (!owner || FAILED(fac->CreateSwapChain(owner, &sd, &g_sc))) { std::printf("     FAIL 建不出交换链\n"); return 3; }
    void** vt = *reinterpret_cast<void***>(g_sc);

    static std::uint8_t renderer[0x2000] = {};
    std::memcpy(renderer + (k.api == 11 ? 0x1488 : 0x1470), &g_sc, 8);
    const bool tearing = k.api == 12;
    g_wantFlags = tearing ? DXGI_PRESENT_ALLOW_TEARING : 0;
    int badHr = 0;
    auto wait = [&] {
        if (!q) return;
        q->Signal(fence, ++fv);
        while (fence->GetCompletedValue() < fv) ::Sleep(0);
    };
    auto frames = [&](int n) {
        for (int i = 0; i < n; ++i) {
            MSG m;
            while (::PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) ::DispatchMessageW(&m);
            if (q) {
                wait();
                al->Reset();
                cl->Reset(al, nullptr);
                cl->Close();
                ID3D12CommandList* l[] = {cl};
                q->ExecuteCommandLists(1, l);
            }
            const HRESULT hr = k.api == 11 ? reinterpret_cast<GamePresent>(kFn11)(renderer, 0, 0)
                                           : reinterpret_cast<GamePresent>(kFn12)(renderer, 0, tearing);
            if (FAILED(hr)) ++badHr;
        }
    };

    if (k.other == 1) Check(HookJurei(), "咒灵操术先挂");
    if (k.other == 3) Check(HookOther(), "别的插件先占了那一处");
    overlay::Callbacks cb;
    cb.init = OnInit;
    cb.draw = OnDraw;
    std::string err;
    overlay::SetDebugAfterDraw([](void*) { ++g_done; });
    overlay::SetDebugAfterDraw12([](void*, void*) { ++g_done; });
    overlay::Install(cb, err);
    if (k.other == 2) Check(HookJurei(), "咒灵操术后挂");

    int total = 0;
    frames(20);
    total += 20;
    if (k.dlss) DlssHook(g_sc);
    const int dlssFrom = total;
    void* const slot = vt[8];
    frames(20);
    total += 20;
    Check(g_draws == 0, "没开面板时一次都没画");
    const int made = g_created;
    const bool viaVt = k.other == 4;

    for (int round = 0; round < 3; ++round) {   // 开、画、中途改窗口大小、关
        const int d0 = g_draws;
        overlay::SetOpen(true);
        frames(30);
        total += 30;
        Check(overlay::IsOpen(), "面板开着");
        Check(g_draws - d0 >= 28, "开着时每帧都画");
        Check(viaVt ? vt[8] != slot : vt[8] == slot, viaVt ? "退回挂虚表" : "没动交换链的虚表");
        const int d1 = g_draws;
        wait();
        if (k.api == 12) { frames(1); ++total; wait(); }
        const HRESULT hr = g_sc->ResizeBuffers(0, 1024 + 64 * round, 576, DXGI_FORMAT_UNKNOWN, sd.Flags);
        Check(SUCCEEDED(hr), "开着面板时游戏改窗口大小成功");
        frames(10);
        total += 10;
        Check(g_draws - d1 >= 10, "改大小之后接着画");
        overlay::SetOpen(false);
        const int d2 = g_draws;
        frames(10);
        total += 10;
        Check(g_draws == d2, "关掉后不再画");
        Check(vt[8] == slot, "关掉后虚表是原样");
    }
    if (!viaVt) Check(g_created == made, "面板没有另建交换链");
    Check(g_done == g_draws, "每一帧都画到了后台缓冲上");
    Check(g_loops == 0, "没有成环");
    Check(badHr == 0, "每一次 Present 都成功");
    if (k.steam) Check(g_steamFrames == total, "Steam 覆盖层每帧都收到一次");
    if (k.dlss) Check(g_dlssFrames == total - dlssFrom, "DLSS4 每帧都收到一次");
    if (k.other == 1 || k.other == 2) Check(g_jurei == total && !g_jureiBad, "咒灵操术每帧都收到一次，参数没被弄坏");
    if (k.other == 3) Check(g_other == total, "占了同一处的插件每帧都收到一次");
    Check(!overlay::Failed(), "没有判失败");
    std::printf("     画了 %d 帧，共 %d 帧，建过 %d 个交换链，成环 %d 次\n", g_draws, total, g_created, g_loops);
    return g_fail ? 1 : 0;
}
} // namespace

int main(int argc, char** argv)
{
    ::SetConsoleOutputCP(65001);
    setvbuf(stdout, nullptr, _IONBF, 0);
    const int n = static_cast<int>(sizeof(kCases) / sizeof(kCases[0]));
    if (argc > 1) return std::atoi(argv[1]) < n ? RunCase(kCases[std::atoi(argv[1])]) : 9;
    char self[MAX_PATH];
    ::GetModuleFileNameA(nullptr, self, MAX_PATH);
    int bad = 0;
    for (int i = 0; i < n; ++i) {
        std::string cmd = std::string("\"") + self + "\" " + std::to_string(i);
        STARTUPINFOA si{sizeof(si)};
        PROCESS_INFORMATION pi{};
        std::printf("%s\n", kCases[i].name);
        DWORD code = 99;
        if (::CreateProcessA(nullptr, &cmd[0], nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
            if (::WaitForSingleObject(pi.hProcess, 60000) != WAIT_OBJECT_0) ::TerminateProcess(pi.hProcess, 98);
            ::WaitForSingleObject(pi.hProcess, 5000);
            ::GetExitCodeProcess(pi.hProcess, &code);
            ::CloseHandle(pi.hThread);
            ::CloseHandle(pi.hProcess);
        }
        std::printf(code ? "  FAIL 退出码 %lx\n" : "  ok\n", code);
        bad += code != 0;
    }
    std::printf(bad ? "FAIL：%d 种组合有问题\n" : "全部通过（%d）\n", bad ? bad : n);
    return bad ? 1 : 0;
}
