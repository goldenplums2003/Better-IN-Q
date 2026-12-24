// 一键更新的测试：解析 GitHub 的回复、版本比较、解压、换文件。默认不联网。
//   updater_test.exe --net [更新包.zip]   另外真的连一次 GitHub，把一个正在用的 DLL 换成最新版（只在 out\ 里动）
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <string>

#include "../src/updater.h"
#include "updater_test_data.inc"

static int g_fail = 0;
#define CHECK(cond, ...) do { const bool ok_ = (cond); std::printf(ok_ ? "  ok   " : "  FAIL "); std::printf(__VA_ARGS__); std::printf("\n"); if (!ok_) ++g_fail; } while (0)

static std::string ReadAll(const std::wstring& p)
{
    std::string s;
    HANDLE h = ::CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return s;
    char b[65536];
    for (DWORD n = 0; ::ReadFile(h, b, sizeof(b), &n, nullptr) && n;) s.append(b, n);
    ::CloseHandle(h);
    return s;
}
static void Put(const std::wstring& p, const std::string& s)
{
    HANDLE h = ::CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD n = 0;
    ::WriteFile(h, s.data(), (DWORD)s.size(), &n, nullptr);
    ::CloseHandle(h);
}
static bool Exists(const std::wstring& p) { return ::GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

int main(int argc, char** argv)
{
    using namespace updater;
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    // ---- GitHub 的回复 ----
    const std::string hash(64, 'a');
    const std::string base = "https://github.com/goldenplums2003/Better-IN-Q/releases/download/";
    auto reply = [&](const std::string& tag, const std::string& assets) {
        return "{\"url\":\"x\",\"author\":{\"login\":\"g\",\"tag_name\":\"9.9.9\"},\"tag_name\":\"" + tag +
               "\",\"draft\":false,\"id\":12,\"body\":\"\\u66f4\\u65b0 \\\"tag_name\\\":\\\"8.8.8\\\" }]\\n\",\"assets\":[" + assets + "]}";
    };
    auto asset = [&](const std::string& name, const std::string& url, const std::string& digest) {
        return "{\"name\":\"" + name + "\",\"uploader\":{\"name\":\"n\"},\"digest\":" + digest + ",\"size\":5,\"browser_download_url\":\"" + url + "\"}";
    };
    const std::string good = "\"sha256:" + hash + "\"";
    Release r;
    CHECK(ParseRelease(reply("v1.2.0", asset("other.zip", base + "o.zip", good) + "," + asset("Better-IN-Q.v1.2.0.zip", base + "1.2.0/b.zip", good)), r) &&
              r.version == "1.2.0" && r.url == base + "1.2.0/b.zip" && r.sha256 == hash,
          "取到最外层的版本号和正式发布包（%s，%s）", r.version.c_str(), r.url.c_str());
    CHECK(ParseRelease(reply("1.2.0", asset("a.txt", base + "a.txt", good) + "," + asset("renamed.zip", base + "r.zip", good)), r) && r.url == base + "r.zip",
          "包名不一样：用第一个 zip");
    CHECK(!ParseRelease(reply("1.2.0", asset("Better-IN-Q.v1.2.0.zip", "https://github.com/someone/else/releases/download/x.zip", good)), r), "下载地址不是本仓库：不要");
    CHECK(!ParseRelease(reply("1.2.0", asset("Better-IN-Q.v1.2.0.zip", "http" + base.substr(5) + "x.zip", good)), r), "不是 HTTPS：不要");
    CHECK(!ParseRelease(reply("1.2.0", asset("Better-IN-Q.v1.2.0.zip", base + "x.zip", "null")), r), "没有 SHA-256：不要");
    CHECK(!ParseRelease(reply("1.2.0", ""), r), "没有附件：不要");
    {
        const std::string full = reply("1.2.0", asset("Better-IN-Q.v1.2.0.zip", base + "x.zip", good));
        int accepted = 0;
        for (std::size_t n = 0; n < full.size(); ++n) accepted += ParseRelease(full.substr(0, n), r);
        CHECK(accepted == 0 && !ParseRelease("<html>", r) && !ParseRelease(std::string(5000, '['), r), "截断的、不是 JSON 的、嵌套过深的：都不要");
    }

    // ---- 版本 ----
    CHECK(ShouldInstall("1.0.2", "1.0.1") && ShouldInstall("1.1.0", "1.0.9") && ShouldInstall("1.0.10", "1.0.9") && ShouldInstall("2.0", "1.9.9"), "新版本：装");
    CHECK(!ShouldInstall("1.0.1", "1.0.1") && !ShouldInstall("1.0.0", "1.0.1") && !ShouldInstall("0.8.2", "1.0.0") && !ShouldInstall("1.1", "1.1.0"), "一样或更旧：不装");
    CHECK(ShouldInstall("1.0.1", "1.0.1 测试版") && !ShouldInstall("1.0.0", "1.0.1 测试版"), "测试版：同号的正式版可以装，更旧的不装");

    // ---- 解压 ----
    CHECK(Sha256("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256");
    const std::string zip((const char*)kZip, sizeof(kZip));
    for (const auto& f : kZipFiles) {
        std::string out;
        const bool ok = Unzip(zip, f.name, out);
        CHECK(ok && out.size() == f.size && Sha256(out) == f.sha, "解压 %s（%zu 字节）", f.name, out.size());
    }
    {
        std::string out;
        CHECK(!Unzip(zip, "nativePC/plugins/none.dll", out) && !Unzip("", "a", out) && !Unzip(std::string(100, 'x'), "a", out), "没有的文件、空的、不是 zip 的：失败");
        // 每个字节都弄坏一遍、每个长度都截断一遍：要么失败，要么内容完全正确（坏在用不到的地方），不能崩
        int wrong = 0, fails = 0;
        for (std::size_t i = 0; i < zip.size(); ++i)
            for (int bit : {0x01, 0x80, 0xFF}) {
                std::string bad = zip;
                bad[i] = (char)(bad[i] ^ bit);
                for (const auto& f : kZipFiles) {
                    if (!Unzip(bad, f.name, out)) ++fails;
                    else if (Sha256(out) != f.sha) ++wrong;
                }
            }
        for (std::size_t n = 0; n < zip.size(); ++n)
            for (const auto& f : kZipFiles)
                if (Unzip(zip.substr(0, n), f.name, out) && Sha256(out) != f.sha) ++wrong;
        CHECK(!wrong && fails > 1000, "弄坏或截断的 zip：没有一次给出错的内容（%d 次报失败）", fails);
    }
    CHECK(IsPluginDll(ReadAll(L"out\\chain_peer.dll")) && !IsPluginDll(zip) && !IsPluginDll("MZ") && !IsPluginDll(ReadAll(L"out\\updater_test.exe")),
          "认得出 64 位 DLL；zip、残缺的、EXE 都不算");

    // ---- 换文件：DLL 正在用 ----
    const std::wstring dir = L"out\\updater\\", data = dir + L"BetterINQ\\", dll = dir + L"BetterINQ.dll";
    ::CreateDirectoryW(dir.c_str(), nullptr);
    ::CreateDirectoryW(data.c_str(), nullptr);
    CleanUp(data);
    const std::string original = ReadAll(L"out\\chain_peer.dll");
    Put(dll, original);
    HMODULE mod = ::LoadLibraryW(dll.c_str());
    CHECK(mod && ::GetFileAttributesW(dll.c_str()) != INVALID_FILE_ATTRIBUTES, "装载旧的 DLL");
    CHECK(Install(dll, data, "new version") && ReadAll(dll) == "new version" && ReadAll(data + L"update.old") == original && !Exists(data + L"update.new"),
          "正在用的 DLL 换成了新的，旧的挪到 update.old");
    CleanUp(data);
    CHECK(Exists(data + L"update.old"), "旧的还在用：清理不动它，也不报错");
    if (mod) ::FreeLibrary(mod);
    CleanUp(data);
    CHECK(!Exists(data + L"update.old") && ReadAll(dll) == "new version", "下次启动：旧的删掉，新的还在");
    {
        // 别的程序占着插件文件、不许改名：换不成，原来的文件要原样留着
        HANDLE h = ::CreateFileW(dll.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        const bool ok = Install(dll, data, "third");
        ::CloseHandle(h);
        CHECK(!ok && ReadAll(dll) == "new version" && !Exists(data + L"update.new"), "文件被占着：报失败，原来的文件不变，不留临时文件");
        CHECK(!Install(dll, dir + L"none\\", "third") && ReadAll(dll) == "new version", "数据文件夹写不了：报失败，原来的文件不变");
    }

    // ---- 真的发布包和真的 GitHub（手动跑）----
    if (argc > 1 && !std::strcmp(argv[1], "--net")) {
        Put(dll, original);
        mod = ::LoadLibraryW(dll.c_str());
        auto wait = [&](const char* cur) {
            Start(dll, data, cur);
            Status s;
            int seen = -1;
            for (int i = 0; i < 1200; ++i) {
                s = Get();
                if (s.state == State::Downloading && s.percent / 25 != seen) { seen = s.percent / 25; std::printf("       下载 %d%%\n", s.percent); }
                if (!s.Busy()) break;
                ::Sleep(50);
            }
            return s;
        };
        Status s = wait("999.0.0");
        CHECK(s.state == State::Latest && ReadAll(dll) == original, "GitHub：版本够新，什么都没动（%s）", FailText(s).c_str());
        s = wait("0.0.1");
        const std::string got = ReadAll(dll);
        CHECK(s.state == State::Done && IsPluginDll(got) && got.find(s.version) != std::string::npos, "GitHub：更新到 %s，%zu 字节，sha256 %.16s（%s）",
              s.version.c_str(), got.size(), Sha256(got).c_str(), FailText(s).c_str());
        CHECK(ReadAll(data + L"说明.txt").size() > 1000, "说明文件跟着换了");
        if (mod) ::FreeLibrary(mod);
        CleanUp(data);
    }

    std::printf("\n%s（%d 项失败）\n", g_fail ? "有失败" : "全部通过", g_fail);
    return g_fail ? 1 : 0;
}
