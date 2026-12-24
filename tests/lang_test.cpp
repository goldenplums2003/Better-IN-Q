// 三种语言有没有漏的：扫一遍 src/ 里所有中文字符串，日志和配置注释要在 logtext.inc 里有英文、日文。
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "../src/config.h"
#include "../src/lang.h"
#include "../src/log.h"

static int g_fail = 0;
#define CHECK(cond, ...) do { const bool ok_ = (cond); std::printf(ok_ ? "  ok   " : "  FAIL "); std::printf(__VA_ARGS__); std::printf("\n"); if (!ok_) ++g_fail; } while (0)

static std::string ReadAll(const std::wstring& p)
{
    std::string s;
    HANDLE h = ::CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return s;
    char b[65536];
    for (DWORD n = 0; ::ReadFile(h, b, sizeof(b), &n, nullptr) && n;) s.append(b, n);
    ::CloseHandle(h);
    s.erase(std::remove(s.begin(), s.end(), '\r'), s.end());
    return s;
}

// 有没有汉字、假名、全角标点（U+3000~U+9FFF、U+FF00~U+FFEF）
static bool HasCjk(const std::string& s)
{
    for (std::size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = (unsigned char)s[i];
        if ((c >= 0xE3 && c <= 0xE9) || (c == 0xEF && i + 1 < s.size() && (unsigned char)s[i + 1] >= 0xBC && (unsigned char)s[i + 1] <= 0xBF)) return true;
    }
    return false;
}

struct Lit { std::string text, line; int no; bool log, tr; };

// 取出所有字符串（挨着的几段合成一段，转义还原），跳过注释
static std::vector<Lit> Scan(const std::string& s)
{
    std::vector<Lit> out;
    auto before = [&](std::size_t at, const char* word) {
        while (at && std::strchr(" \t\n", s[at - 1])) --at;
        const std::size_t n = std::strlen(word);
        return at >= n && s.compare(at - n, n, word) == 0 && (at == n || !std::isalnum((unsigned char)s[at - n - 1]));
    };
    for (std::size_t i = 0; i < s.size();) {
        if (s.compare(i, 2, "//") == 0) { i = std::min(s.find('\n', i), s.size()); continue; }
        if (s.compare(i, 2, "/*") == 0) { i = std::min(s.find("*/", i), s.size() - 2) + 2; continue; }
        // 单引号：0x1'0000 里的是分隔符，不算；L'\\' 前面的 L 是前缀，算
        const bool prefix = i && std::strchr("LuU", s[i - 1]) && (i < 2 || !std::isalnum((unsigned char)s[i - 2]));
        if (s[i] == '\'' && (prefix || !(i && std::isalnum((unsigned char)s[i - 1])))) {
            for (++i; i < s.size() && s[i] != '\''; ++i) if (s[i] == '\\') ++i;
            ++i;
            continue;
        }
        if (s[i] != '"') { ++i; continue; }
        Lit l;
        const std::size_t at = i, from = s.rfind('\n', at) + 1;
        l.line = s.substr(from, s.find('\n', at) - from);
        l.no = 1 + (int)std::count(s.begin(), s.begin() + at, '\n');
        l.log = before(at, "Log(");
        l.tr = before(at, "Tr(");
        for (;;) {
            for (++i; i < s.size() && s[i] != '"'; ++i) {
                if (s[i] != '\\') { l.text += s[i]; continue; }
                ++i;
                l.text += s[i] == 'n' ? '\n' : s[i] == 'r' ? '\r' : s[i] == 't' ? '\t' : s[i];
            }
            std::size_t k = ++i;
            while (k < s.size() && std::strchr(" \t\n", s[k])) ++k;
            if (k >= s.size() || s[k] != '"') break;
            i = k;
        }
        out.push_back(l);
    }
    return out;
}

// printf 占位符，按顺序
static std::string Specs(const char* p)
{
    std::string r;
    for (; *p; ++p) {
        if (*p != '%') continue;
        do r += *p++; while (*p && !std::isalpha((unsigned char)*p) && *p != '%');
        while (*p && std::strchr("hlz", *p)) r += *p++;
        if (!*p) break;
        r += *p;
    }
    return r;
}

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    static const struct { const char *zh, *en, *ja; } kRows[] = {
#define X(zh, en, ja) {zh, en, ja},
#include "../src/logtext.inc"
#undef X
    };
    std::map<std::string, int> used;
    {
        int bad = 0;
        for (const auto& r : kRows) {
            const bool ok = *r.en && *r.ja && Specs(r.zh) == Specs(r.en) && Specs(r.zh) == Specs(r.ja) && used.emplace(r.zh, 0).second;
            if (!ok) { ++bad; std::printf("  有问题：%s\n", r.zh); }
        }
        CHECK(!bad, "logtext.inc 共 %zu 句：三种语言都有，占位符一致，没有重复", used.size());
    }
    {
        // 这几个文件写的是音效诊断的数据（tools/audiodiag.py 按中文关键字读），只查里面写进日志的
        const char* const kData[] = {"audiodiag.cpp", "akmeter.cpp", "envinfo.cpp"};
        const char* const kKeep[] = {"中文", "日本語", "说明.txt", "测试版"};
        int missing = 0, files = 0, seen = 0;
        WIN32_FIND_DATAW fd;
        HANDLE h = ::FindFirstFileW(L"src\\*.cpp", &fd);
        for (BOOL more = h != INVALID_HANDLE_VALUE; more; more = ::FindNextFileW(h, &fd)) {
            const std::string name = ToUtf8(fd.cFileName);
            ++files;
            const bool data = std::any_of(std::begin(kData), std::end(kData), [&](const char* n) { return name == n; });
            for (const Lit& l : Scan(ReadAll(std::wstring(L"src\\") + fd.cFileName))) {
                const auto it = used.find(l.text);
                if (it != used.end()) ++it->second;
                if (!HasCjk(l.text)) continue;
                ++seen;
                if (std::any_of(std::begin(kKeep), std::end(kKeep), [&](const char* n) { return l.text == n; })) continue;
                if (l.line.find("kVersion =") != std::string::npos || l.line.find("audiodiag::Note(") != std::string::npos ||
                    l.text.compare(0, 24, "配置：回据点再接") == 0) continue;
                const bool wrapped = l.log || l.tr;
                if (data && !wrapped) continue;
                // 静态表里的（按键名、kTestNote）用的时候才包 Tr，这里只要求表里有
                const bool table = l.line.find("XINPUT_GAMEPAD_") != std::string::npos || l.line.find("kTestNote =") != std::string::npos;
                if (it == used.end() || (!wrapped && !table)) {
                    ++missing;
                    std::printf("  %s:%d %s：%s\n", name.c_str(), l.no, it == used.end() ? "没翻译" : "没包 Tr()", l.text.c_str());
                }
            }
        }
        if (h != INVALID_HANDLE_VALUE) ::FindClose(h);
        CHECK(files > 10 && seen > 300 && !missing, "扫了 %d 个文件、%d 段中文，漏翻 %d 段", files, seen, missing);
        int stale = 0;
        for (const auto& u : used) if (!u.second) { ++stale; std::printf("  代码里已经没有：%s\n", u.first.c_str()); }
        CHECK(!stale, "对照表里没有多余的");
    }
    {
        const std::wstring p = L"out\\lang_test.log";
        LogInit(p);
        for (Lang l : {Lang::Zh, Lang::En, Lang::Ja}) { SetLang(l); Log("猫饭：原地写入 %d 号", 3); Log("面板：%s", Tr("缓冲区格式已变更（可能启用了 HDR）")); }
        const std::string s = ReadAll(p);
        CHECK(s.find("猫饭：原地写入 3 号\n") != std::string::npos && s.find("Meal: wrote meal 3 in place\n") != std::string::npos &&
                  s.find("ネコ飯：3 番をその場で書き込み\n") != std::string::npos && s.find("Panel: the buffer format changed") != std::string::npos,
              "日志按当前语言写");
        ::DeleteFileW(p.c_str());
    }
    {
        // 配置文件：注释换了语言，内容读回来要一模一样
        const std::wstring p = L"out\\lang_test.ini";
        SetLang(Lang::Zh);
        Config a;
        std::string err;
        CHECK(LoadConfig(L"config\\BetterINQ.ini", a, err), "读入测试配置");
        a.logFileLoads = a.audioDiag = true;
        a.mantleFix = false;
        a.hkResetOnly = "LB+RB+View | Ctrl+F5";
        std::string text[3], again[3];
        for (Lang l : {Lang::Zh, Lang::En, Lang::Ja}) {
            SetLang(l);
            a.language = LangCode(l);
            Config b;
            const bool ok = SaveConfig(p, a) && LoadConfig(p, b, err);
            text[(int)l] = ReadAll(p);
            SaveConfig(p, b);
            again[(int)l] = ReadAll(p);
            CHECK(ok && text[(int)l] == again[(int)l] && b.activeSet == a.activeSet && b.sets.size() == a.sets.size() && b.hkResetOnly == a.hkResetOnly &&
                      b.hkRestart == a.hkRestart && b.questId == a.questId && b.audioDiag && !b.mantleFix && b.language == LangCode(l),
                  "%s 的配置文件：存了读回来一样", LangCode(l));
        }
        // 去掉注释和语言那一行，三份应该完全相同
        auto strip = [](const std::string& s) {
            std::string r;
            for (std::size_t i = 0; i < s.size();) {
                std::size_t e = std::min(s.find('\n', i), s.size());
                std::string l = s.substr(i, e - i);
                l = l.substr(0, l.find(';'));
                while (!l.empty() && l.back() == ' ') l.pop_back();
                if (!l.empty() && l.compare(0, 9, "Language=") != 0 && l != "\xEF\xBB\xBF") r += l + "\n";
                i = e + 1;
            }
            return r;
        };
        CHECK(strip(text[0]) == strip(text[1]) && strip(text[0]) == strip(text[2]) && text[0] != text[1] && text[1] != text[2], "三种语言只有注释不同");
        std::string en = strip(text[1]), notes = text[1];
        int cjk = 0;
        for (std::size_t i = 0; i < notes.size();) {
            const std::size_t e = std::min(notes.find('\n', i), notes.size());
            const std::string l = notes.substr(i, e - i);
            const std::size_t c = l.find(';');
            if (c != std::string::npos && HasCjk(l.substr(c)) && l.compare(0, 9, "Language=") != 0) { ++cjk; std::printf("  %s\n", l.c_str()); }
            i = e + 1;
        }
        CHECK(!cjk, "英文配置的注释里没有中文");
        ::DeleteFileW(p.c_str());
        SetLang(Lang::Zh);
    }
    std::printf("\n%s（%d 项失败）\n", g_fail ? "有失败" : "全部通过", g_fail);
    return g_fail ? 1 : 0;
}
