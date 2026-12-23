#include "envinfo.h"

#include <windows.h>

#include <audioclient.h>
#include <mmdeviceapi.h>
#include <spatialaudioclient.h>

#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwctype>

#include "log.h"

namespace envinfo {
namespace {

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

// 文件版本号（没有就返回 "-"）。version.dll 不一定加载着，用到才加载
std::string FileVersion(const std::wstring& path)
{
    static HMODULE ver = ::LoadLibraryW(L"version.dll");
    if (!ver) return "-";
    static const auto sizeFn = reinterpret_cast<DWORD(WINAPI*)(LPCWSTR, LPDWORD)>(::GetProcAddress(ver, "GetFileVersionInfoSizeW"));
    static const auto infoFn =
        reinterpret_cast<BOOL(WINAPI*)(LPCWSTR, DWORD, DWORD, LPVOID)>(::GetProcAddress(ver, "GetFileVersionInfoW"));
    static const auto queryFn = reinterpret_cast<BOOL(WINAPI*)(LPCVOID, LPCWSTR, LPVOID*, PUINT)>(::GetProcAddress(ver, "VerQueryValueW"));
    if (!sizeFn || !infoFn || !queryFn) return "-";
    DWORD h = 0;
    const DWORD n = sizeFn(path.c_str(), &h);
    if (!n || n > (1u << 20)) return "-";
    std::vector<std::uint8_t> buf(n);
    VS_FIXEDFILEINFO* fi = nullptr;
    UINT len = 0;
    if (!infoFn(path.c_str(), 0, n, buf.data()) || !queryFn(buf.data(), L"\\", reinterpret_cast<LPVOID*>(&fi), &len) || !fi) return "-";
    return F("%u.%u.%u.%u", HIWORD(fi->dwFileVersionMS), LOWORD(fi->dwFileVersionMS), HIWORD(fi->dwFileVersionLS),
             LOWORD(fi->dwFileVersionLS));
}

std::wstring Lower(std::wstring s)
{
    for (wchar_t& c : s) c = (wchar_t)std::towlower(c);
    return s;
}

// 进程里所有模块。游戏里 EnumProcessModules 和快照都会失败，所以直接扫地址空间：映像内存的起点就是模块基址
std::vector<HMODULE> AllModules()
{
    std::vector<HMODULE> r;
    MEMORY_BASIC_INFORMATION mi;
    std::uintptr_t a = 0x10000;
    while (a < 0x7FFFFFFF0000ull && ::VirtualQuery(reinterpret_cast<LPCVOID>(a), &mi, sizeof(mi)) == sizeof(mi)) {
        if (mi.State == MEM_COMMIT && mi.Type == MEM_IMAGE && mi.AllocationBase == mi.BaseAddress)
            r.push_back(static_cast<HMODULE>(mi.AllocationBase));
        const std::uintptr_t next = reinterpret_cast<std::uintptr_t>(mi.BaseAddress) + mi.RegionSize;
        if (next <= a) break;
        a = next;
    }
    return r;
}

// 不在 Windows 目录下的模块（插件、覆盖层、注入的工具）每个一行；sys 非空时把 Windows 目录下的文件名收进去
void Modules(std::vector<std::string>& out, std::string* sys)
{
    const std::vector<HMODULE> mods = AllModules();
    wchar_t win[MAX_PATH] = {};
    ::GetWindowsDirectoryW(win, MAX_PATH);
    const std::wstring wl = Lower(win);
    for (HMODULE m : mods) {
        wchar_t path[MAX_PATH] = {};
        if (!::GetModuleFileNameW(m, path, MAX_PATH)) continue;
        const std::wstring p = path;
        const std::size_t s = p.rfind(L'\\');
        if (Lower(p).compare(0, wl.size(), wl) == 0) {
            if (sys && sys->size() < 12000) *sys += " " + ToUtf8(s == std::wstring::npos ? p : p.substr(s + 1));
            continue;
        }
        WIN32_FILE_ATTRIBUTE_DATA fa{};
        ::GetFileAttributesExW(path, GetFileExInfoStandard, &fa);
        out.push_back("模块\t" + ToUtf8(s == std::wstring::npos ? p : p.substr(s + 1)) + "\t" + FileVersion(p) + F("\t%lu", fa.nFileSizeLow));
    }
    if (mods.empty()) out.push_back("模块\t枚举失败");
}

// 列目录（带子目录），每个文件一行：相对路径、大小、修改日期。cap 是最多几行
void List(const std::wstring& root, const std::wstring& rel, const char* tag, int depth, int& cap, std::vector<std::string>& out)
{
    WIN32_FIND_DATAW fd;
    HANDLE h = ::FindFirstFileW((root + rel + L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    std::vector<std::wstring> subs;
    do {
        const std::wstring name = fd.cFileName;
        if (name == L"." || name == L"..") continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth > 0) subs.push_back(rel + name + L"\\");
            else out.push_back(std::string(tag) + "\t" + ToUtf8(rel + name) + "\\");
            continue;
        }
        if (--cap < 0) continue;
        SYSTEMTIME st{};
        ::FileTimeToSystemTime(&fd.ftLastWriteTime, &st);
        out.push_back(std::string(tag) + "\t" + ToUtf8(rel + name) +
                      F("\t%llu\t%04u-%02u-%02u", ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow, st.wYear, st.wMonth, st.wDay));
    } while (::FindNextFileW(h, &fd));
    ::FindClose(h);
    for (const std::wstring& s : subs) List(root, s, tag, depth - 1, cap, out);
}

void Audio(std::vector<std::string>& out)
{
    static const GUID kClsidEnum = {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
    static const GUID kIidEnum = {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};
    static const GUID kIidClient = {0x1CB9AD4C, 0xDBFA, 0x4C32, {0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2}};
    static const GUID kIidSpatial = {0xBBF8E066, 0xAAAA, 0x49BE, {0x9A, 0x4D, 0xFD, 0x2A, 0x85, 0x8E, 0xA2, 0x7F}};
    const HRESULT co = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IMMDeviceEnumerator* en = nullptr;
    IMMDevice* dev = nullptr;
    HRESULT hr = ::CoCreateInstance(kClsidEnum, nullptr, CLSCTX_ALL, kIidEnum, reinterpret_cast<void**>(&en));
    if (SUCCEEDED(hr)) hr = en->GetDefaultAudioEndpoint(eRender, eConsole, &dev);
    if (FAILED(hr)) out.push_back(F("音频\t默认输出设备读不到 %08lx", (unsigned long)hr));
    if (dev) {
        IAudioClient* ac = nullptr;
        hr = dev->Activate(kIidClient, CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&ac));
        WAVEFORMATEX* wf = nullptr;
        if (SUCCEEDED(hr)) hr = ac->GetMixFormat(&wf);
        if (SUCCEEDED(hr) && wf) {
            const DWORD mask = wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE ? reinterpret_cast<WAVEFORMATEXTENSIBLE*>(wf)->dwChannelMask : 0;
            out.push_back(F("音频\t默认输出 %u 声道 掩码 %lx %lu Hz %u 位", wf->nChannels, (unsigned long)mask, (unsigned long)wf->nSamplesPerSec,
                            wf->wBitsPerSample));
            ::CoTaskMemFree(wf);
        } else {
            out.push_back(F("音频\t输出格式读不到 %08lx", (unsigned long)hr));
        }
        if (ac) ac->Release();
        ISpatialAudioClient* sc = nullptr;
        if (SUCCEEDED(dev->Activate(kIidSpatial, CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&sc))) && sc) {
            UINT32 n = 0;
            sc->GetMaxDynamicObjectCount(&n);
            out.push_back(F("音频\t空间音效%s（动态对象 %u）", n ? "开着" : "没开", n));
            sc->Release();
        }
        dev->Release();
    }
    if (en) en->Release();
    if (SUCCEEDED(co)) ::CoUninitialize();
}

} // namespace

std::vector<std::string> Collect(const std::wstring& pluginDir)
{
    std::vector<std::string> out;
    {
        OSVERSIONINFOW os{};
        os.dwOSVersionInfoSize = sizeof(os);
        const auto fn = reinterpret_cast<LONG(WINAPI*)(OSVERSIONINFOW*)>(::GetProcAddress(::GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
        if (fn) fn(&os);
        MEMORYSTATUSEX ms{};
        ms.dwLength = sizeof(ms);
        ::GlobalMemoryStatusEx(&ms);
        SYSTEM_INFO si{};
        ::GetSystemInfo(&si);
        const bool wine = ::GetProcAddress(::GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr;
        out.push_back(F("系统\tWindows %lu.%lu.%lu%s\t逻辑核 %lu\t内存 %llu MB", os.dwMajorVersion, os.dwMinorVersion, os.dwBuildNumber,
                        wine ? "（Wine/Proton）" : "", si.dwNumberOfProcessors, (unsigned long long)(ms.ullTotalPhys >> 20)));
        wchar_t exe[MAX_PATH] = {};
        ::GetModuleFileNameW(nullptr, exe, MAX_PATH);
        out.push_back("系统\t游戏 exe " + FileVersion(exe));
    }
    Audio(out);
    std::string sys;
    Modules(out, &sys);
    if (!sys.empty()) out.push_back("系统模块\t" + sys.substr(1));
    // 插件目录往上一级是 nativePC
    std::wstring np = pluginDir;
    if (!np.empty() && np.back() == L'\\') np.pop_back();
    const std::size_t s = np.rfind(L'\\');
    np = s == std::wstring::npos ? L"" : np.substr(0, s + 1);
    if (!np.empty()) {
        int cap = 300;
        List(pluginDir, L"", "插件", 0, cap, out);
        cap = 100;
        List(np, L"", "nativePC", 0, cap, out);
        cap = 1500;
        List(np, L"sound\\", "音效模组", 12, cap, out);
        if (cap < 0) out.push_back(F("音效模组\t……还有 %d 个没列", -cap));
    }
    return out;
}

std::vector<std::string> NewModules(std::vector<std::string>& known)
{
    std::vector<std::string> all, fresh;
    Modules(all, nullptr);
    for (const std::string& m : all) {
        if (std::find(known.begin(), known.end(), m) != known.end()) continue;
        known.push_back(m);
        fresh.push_back(m);
    }
    return fresh;
}

} // namespace envinfo
