#include "updater.h"

#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

#include "log.h"

namespace updater {
namespace {

const wchar_t* const kApi = L"https://api.github.com/repos/goldenplums2003/Better-IN-Q/releases/latest";
const char* const kDownloadPrefix = "https://github.com/goldenplums2003/Better-IN-Q/releases/download/";
const char* const kDllInZip = "nativePC/plugins/BetterINQ.dll";
const char* const kDocs[] = {"说明.txt", "Readme_EN.txt", "Readme_JA.txt"};   // 在 nativePC/plugins/BetterINQ/ 里
constexpr std::size_t kMaxJson = 4u << 20, kMaxFile = 64u << 20;

std::mutex g_mx;
Status g_status;

void Set(State s, int percent = 0)
{
    std::lock_guard<std::mutex> lk(g_mx);
    g_status.state = s;
    g_status.percent = percent;
}

void SetFail(Fail f, int http = 0)
{
    std::lock_guard<std::mutex> lk(g_mx);
    g_status.state = State::Failed;
    g_status.fail = f;
    g_status.http = http;
}

// ---------------------------------------------------------------------------
//  JSON（只为读 GitHub 的回复，够用就行）
// ---------------------------------------------------------------------------
struct Json {
    char type = 0;                   // o 对象 a 数组 s 字符串 v 其它（数字、true…，原样放在 str 里）
    std::string str;
    std::vector<std::string> keys;   // 对象的键，和 items 一一对应
    std::vector<Json> items;
    const Json* Find(const char* key) const
    {
        for (std::size_t i = 0; i < keys.size(); ++i) if (keys[i] == key) return &items[i];
        return nullptr;
    }
    std::string Text(const char* key) const
    {
        const Json* j = Find(key);
        return j && j->type == 's' ? j->str : std::string();
    }
};

struct JsonReader {
    const char* p;
    const char* end;
    void Space() { while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) ++p; }
    bool Eat(char c) { Space(); if (p >= end || *p != c) return false; ++p; return true; }

    bool String(std::string& out)
    {
        if (!Eat('"')) return false;
        while (p < end && *p != '"') {
            if (*p != '\\') { out += *p++; continue; }
            if (++p >= end) return false;
            const char c = *p++;
            if (c == 'u') {
                if (end - p < 4) return false;
                unsigned u = 0;
                for (int i = 0; i < 4; ++i, ++p) {
                    const char h = *p;
                    u = u * 16 + (h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10 : h >= 'A' && h <= 'F' ? h - 'A' + 10 : 0);
                }
                if (u < 0x80) out += (char)u;
                else if (u < 0x800) { out += (char)(0xC0 | (u >> 6)); out += (char)(0x80 | (u & 0x3F)); }
                else { out += (char)(0xE0 | (u >> 12)); out += (char)(0x80 | ((u >> 6) & 0x3F)); out += (char)(0x80 | (u & 0x3F)); }
            } else {
                out += c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c == 'b' ? '\b' : c == 'f' ? '\f' : c;
            }
        }
        return p < end && *p++ == '"';
    }

    bool Value(Json& out, int depth = 0)
    {
        Space();
        if (p >= end || depth > 32) return false;
        if (*p == '"') { out.type = 's'; return String(out.str); }
        if (*p == '{' || *p == '[') {
            const bool obj = *p++ == '{';
            const char close = obj ? '}' : ']';
            out.type = obj ? 'o' : 'a';
            if (Eat(close)) return true;
            do {
                if (obj) {
                    out.keys.emplace_back();
                    if (!String(out.keys.back()) || !Eat(':')) return false;
                }
                out.items.emplace_back();
                if (!Value(out.items.back(), depth + 1)) return false;
            } while (Eat(','));
            return Eat(close);
        }
        out.type = 'v';
        while (p < end && !std::strchr(",]} \t\r\n", *p)) out.str += *p++;
        return !out.str.empty();
    }
};

// ---------------------------------------------------------------------------
//  deflate 解压（RFC 1951）。数据坏了只会返回失败，不会越界
// ---------------------------------------------------------------------------
struct Bits {
    const std::uint8_t* p;
    std::size_t size, at = 0;
    std::uint32_t buf = 0;
    int count = 0;
    bool bad = false;
    int Get(int n)
    {
        while (count < n) {
            if (at >= size) { bad = true; return 0; }
            buf |= (std::uint32_t)p[at++] << count;
            count += 8;
        }
        const int v = (int)(buf & ((1u << n) - 1));
        buf >>= n;
        count -= n;
        return v;
    }
};

struct Huffman {
    short count[16] = {};
    short symbol[288] = {};
    bool Build(const std::uint8_t* len, int n)
    {
        std::fill(count, count + 16, (short)0);
        for (int i = 0; i < n; ++i) ++count[len[i]];
        count[0] = 0;
        int left = 1;
        for (int i = 1; i < 16; ++i) {
            left = left * 2 - count[i];
            if (left < 0) return false;   // 码长分配超额：数据是坏的
        }
        short offs[16] = {};
        for (int i = 1; i < 15; ++i) offs[i + 1] = (short)(offs[i] + count[i]);
        for (int i = 0; i < n; ++i) if (len[i]) symbol[offs[len[i]]++] = (short)i;
        return true;
    }
    int Decode(Bits& b) const
    {
        int code = 0, first = 0, index = 0;
        for (int i = 1; i < 16; ++i) {
            code |= b.Get(1);
            if (b.bad) return -1;
            const int c = count[i];
            if (code - c < first) return symbol[index + (code - first)];
            index += c;
            first = (first + c) << 1;
            code <<= 1;
        }
        return -1;
    }
};

bool Inflate(const std::uint8_t* data, std::size_t size, std::size_t outSize, std::string& out)
{
    static const short lbase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const short lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const short dbase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const short dext[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    static const std::uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

    Bits b{data, size};
    out.clear();
    out.reserve(outSize);
    for (bool last = false; !last;) {
        last = b.Get(1) != 0;
        const int type = b.Get(2);
        if (b.bad || type == 3) return false;
        if (type == 0) {   // 没压缩的一段
            b.buf = 0;
            b.count = 0;
            if (b.size - b.at < 4) return false;
            const std::size_t n = b.p[b.at] | (b.p[b.at + 1] << 8), inv = b.p[b.at + 2] | (b.p[b.at + 3] << 8);
            b.at += 4;
            if ((n ^ inv) != 0xFFFF || b.size - b.at < n || outSize - out.size() < n) return false;
            out.append((const char*)b.p + b.at, n);
            b.at += n;
            continue;
        }
        std::uint8_t len[320] = {};
        Huffman lit, dist;
        if (type == 1) {
            for (int i = 0; i < 288; ++i) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            if (!lit.Build(len, 288)) return false;
            std::fill(len, len + 30, (std::uint8_t)5);
            if (!dist.Build(len, 30)) return false;
        } else {
            const int nlen = b.Get(5) + 257, ndist = b.Get(5) + 1, ncode = b.Get(4) + 4;
            if (b.bad || nlen > 286 || ndist > 30) return false;
            for (int i = 0; i < ncode; ++i) len[order[i]] = (std::uint8_t)b.Get(3);
            Huffman lens;
            if (b.bad || !lens.Build(len, 19)) return false;
            std::fill(len, len + 320, (std::uint8_t)0);
            for (int i = 0; i < nlen + ndist;) {
                const int sym = lens.Decode(b);
                if (sym < 0) return false;
                if (sym < 16) { len[i++] = (std::uint8_t)sym; continue; }
                if (sym == 16 && i == 0) return false;
                const std::uint8_t v = sym == 16 ? len[i - 1] : 0;
                int n = sym == 16 ? 3 + b.Get(2) : sym == 17 ? 3 + b.Get(3) : 11 + b.Get(7);
                if (b.bad || i + n > nlen + ndist) return false;
                while (n--) len[i++] = v;
            }
            if (!len[256] || !lit.Build(len, nlen) || !dist.Build(len + nlen, ndist)) return false;
        }
        for (;;) {
            int sym = lit.Decode(b);
            if (sym < 0) return false;
            if (sym == 256) break;
            if (sym < 256) {
                if (out.size() >= outSize) return false;
                out += (char)sym;
                continue;
            }
            sym -= 257;
            if (sym >= 29) return false;
            const std::size_t n = (std::size_t)(lbase[sym] + b.Get(lext[sym]));
            const int ds = dist.Decode(b);
            if (ds < 0 || ds >= 30) return false;
            const std::size_t back = (std::size_t)(dbase[ds] + b.Get(dext[ds]));
            if (b.bad || back > out.size() || outSize - out.size() < n) return false;
            for (std::size_t i = 0; i < n; ++i) out += out[out.size() - back];
        }
    }
    return out.size() == outSize;
}

std::uint32_t Crc32(const std::string& s)
{
    std::uint32_t c = ~0u;
    for (unsigned char ch : s) {
        c ^= ch;
        for (int i = 0; i < 8; ++i) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
    }
    return ~c;
}

// ---------------------------------------------------------------------------
//  HTTPS 下载
// ---------------------------------------------------------------------------
struct Handle {
    HINTERNET h;
    explicit Handle(HINTERNET v) : h(v) {}
    ~Handle() { if (h) ::WinHttpCloseHandle(h); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};

// http 返回状态码；没连上返回 false、http = 0
bool Download(const std::wstring& url, std::size_t limit, bool showProgress, std::string& out, int& http)
{
    http = 0;
    auto fail = [](const char* step) {
        Log("更新：%s失败（错误 %lu）", step, ::GetLastError());
        return false;
    };
    URL_COMPONENTS u{};
    u.dwStructSize = sizeof(u);
    wchar_t host[256] = {}, path[2048] = {};
    u.lpszHostName = host; u.dwHostNameLength = 256;
    u.lpszUrlPath = path; u.dwUrlPathLength = 2048;
    if (!::WinHttpCrackUrl(url.c_str(), 0, 0, &u) || u.nScheme != INTERNET_SCHEME_HTTPS) return fail(Tr("解析地址"));

    // 跟系统代理走（Win8.1 起支持自动取当前用户的代理设置）
    Handle session(::WinHttpOpen(L"Better-IN-Q", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session.h) session.h = ::WinHttpOpen(L"Better-IN-Q", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session.h) return fail(Tr("初始化网络"));
    ::WinHttpSetTimeouts(session.h, 10000, 10000, 15000, 30000);
    Handle conn(::WinHttpConnect(session.h, host, u.nPort, 0));
    if (!conn.h) return fail(Tr("连接"));
    Handle req(::WinHttpOpenRequest(conn.h, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
    if (!req.h) return fail(Tr("建立请求"));
    // 跳转（下载地址会转到 GitHub 的文件服务器）由 WinHTTP 处理，默认不许从 HTTPS 跳到 HTTP；证书不对会直接失败
    if (!::WinHttpSendRequest(req.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !::WinHttpReceiveResponse(req.h, nullptr))
        return fail(Tr("连接 GitHub "));

    DWORD code = 0, len = sizeof(code), total = 0;
    ::WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &len, WINHTTP_NO_HEADER_INDEX);
    http = (int)code;
    if (code != 200) {
        Log("更新：GitHub 返回 %lu", code);
        return false;
    }
    len = sizeof(total);
    if (!::WinHttpQueryHeaders(req.h, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &total, &len, WINHTTP_NO_HEADER_INDEX))
        total = 0;
    out.clear();
    std::vector<char> buf(64 * 1024);
    for (;;) {
        DWORD got = 0;
        if (!::WinHttpReadData(req.h, buf.data(), (DWORD)buf.size(), &got)) { http = 0; return fail(Tr("下载")); }
        if (!got) break;
        if (out.size() + got > limit) { Log("更新：文件超过大小上限"); return false; }
        out.append(buf.data(), got);
        if (showProgress && total) Set(State::Downloading, (int)std::min<std::uint64_t>(100, (std::uint64_t)out.size() * 100 / total));
    }
    if (total && out.size() != total) { Log("更新：下载中断（%zu / %lu 字节）", out.size(), total); http = 0; return false; }
    return true;
}

std::wstring Wide(const std::string& s)
{
    std::wstring w((std::size_t)::MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], (int)w.size());
    return w;
}

bool WriteNew(const std::wstring& path, const std::string& data)
{
    HANDLE h = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wr = 0;
    const bool ok = ::WriteFile(h, data.data(), (DWORD)data.size(), &wr, nullptr) && wr == data.size() && ::FlushFileBuffers(h);
    ::CloseHandle(h);
    if (!ok) ::DeleteFileW(path.c_str());
    return ok;
}

// 杀毒软件会在文件刚写完时占住它一小会儿：多试几次
bool Move(const std::wstring& from, const std::wstring& to)
{
    for (int i = 0; i < 10; ++i) {
        if (i) ::Sleep(200);
        if (::MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
    }
    return false;
}

struct Job { std::wstring dll, dataDir; std::string current; };

void Run(const Job& job)
{
    std::string body;
    int http = 0;
    Log("更新：开始检查，当前版本 %s", job.current.c_str());
    if (!Download(kApi, kMaxJson, false, body, http)) return SetFail(http ? Fail::Reply : Fail::Network, http);
    Release rel;
    if (!ParseRelease(body, rel)) {
        Log("更新：未能从 GitHub 的回复中找到发布包");
        return SetFail(Fail::File);
    }
    if (!ShouldInstall(rel.version, job.current)) {
        Log("更新：已是最新版（GitHub 上是 %s）", rel.version.c_str());
        return Set(State::Latest);
    }
    Log("更新：下载 %s", rel.url.c_str());
    Set(State::Downloading);
    std::string zip, dll, doc;
    if (!Download(Wide(rel.url), kMaxFile, true, zip, http)) return SetFail(http ? Fail::Reply : Fail::Network, http);
    const std::string sha = Sha256(zip);
    if (sha.empty() || sha != rel.sha256) {
        Log("更新：SHA-256 不一致，应为 %s，实为 %s", rel.sha256.c_str(), sha.c_str());
        return SetFail(Fail::File);
    }
    if (!Unzip(zip, kDllInZip, dll) || !IsPluginDll(dll)) {
        Log("更新：发布包中没有可用的插件文件");
        return SetFail(Fail::File);
    }
    if (!Install(job.dll, job.dataDir, dll)) return SetFail(Fail::Write);
    // 说明文件跟着换；换不成不影响使用
    for (const char* n : kDocs)
        if (Unzip(zip, std::string("nativePC/plugins/BetterINQ/") + n, doc) && !WriteNew(job.dataDir + Wide(n), doc)) Log("更新：说明文件未能更新");
    Log("更新：已更新到 %s，重启游戏后生效", rel.version.c_str());
    std::lock_guard<std::mutex> lk(g_mx);
    g_status.version = rel.version;
    g_status.state = State::Done;
}

DWORD WINAPI Thread(LPVOID arg)
{
    Job* job = (Job*)arg;
    Run(*job);
    delete job;
    return 0;
}

} // namespace

bool ParseRelease(const std::string& json, Release& out)
{
    Json j;
    JsonReader r{json.data(), json.data() + json.size()};
    if (!r.Value(j) || j.type != 'o') return false;
    out = Release();
    out.version = j.Text("tag_name");
    if (!out.version.empty() && (out.version[0] == 'v' || out.version[0] == 'V')) out.version.erase(0, 1);
    const Json* assets = j.Find("assets");
    if (out.version.empty() || !assets) return false;
    // 正式的发布包叫 Better-IN-Q.v<版本>.zip（GitHub 把空格换成点）；没有就用第一个 zip
    const std::string want = "Better-IN-Q.v" + out.version + ".zip";
    const Json* pick = nullptr;
    for (const Json& a : assets->items) {
        const std::string name = a.Text("name");
        if (name == want) { pick = &a; break; }
        if (!pick && name.size() > 4 && name.compare(name.size() - 4, 4, ".zip") == 0) pick = &a;
    }
    if (!pick) return false;
    out.url = pick->Text("browser_download_url");
    const std::string digest = pick->Text("digest");
    if (out.url.compare(0, std::strlen(kDownloadPrefix), kDownloadPrefix) != 0) return false;
    if (digest.compare(0, 7, "sha256:") != 0 || digest.size() != 7 + 64) return false;
    out.sha256 = digest.substr(7);
    return true;
}

bool ShouldInstall(const std::string& release, const std::string& current)
{
    auto parse = [](const std::string& s, int (&v)[4]) {
        std::size_t i = 0;
        for (int& n : v) {
            n = 0;
            for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i) n = std::min(n * 10 + (s[i] - '0'), 99999);
            if (i < s.size() && s[i] == '.') ++i;
        }
    };
    int r[4], c[4];
    parse(release, r);
    parse(current, c);
    for (int i = 0; i < 4; ++i) if (r[i] != c[i]) return r[i] > c[i];
    return current.find("测试版") != std::string::npos;
}

std::string Sha256(const std::string& data)
{
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (::BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return std::string();
    unsigned char h[32] = {};
    BCRYPT_HASH_HANDLE hash = nullptr;
    const bool ok = ::BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) >= 0 &&
                    ::BCryptHashData(hash, (PUCHAR)data.data(), (ULONG)data.size(), 0) >= 0 && ::BCryptFinishHash(hash, h, 32, 0) >= 0;
    if (hash) ::BCryptDestroyHash(hash);
    ::BCryptCloseAlgorithmProvider(alg, 0);
    std::string out;
    if (ok)
        for (unsigned char b : h) { out += "0123456789abcdef"[b >> 4]; out += "0123456789abcdef"[b & 15]; }
    return out;
}

bool Unzip(const std::string& zip, const std::string& name, std::string& out)
{
    const std::uint8_t* d = (const std::uint8_t*)zip.data();
    const std::size_t size = zip.size();
    auto u16 = [&](std::size_t o) { return (std::size_t)(d[o] | (d[o + 1] << 8)); };
    auto u32 = [&](std::size_t o) { return u16(o) | (u16(o + 2) << 16); };
    if (size < 22) return false;
    // 目录的位置写在文件末尾（后面可能跟着最多 65535 字节的注释）
    std::size_t e = size - 22;
    const std::size_t low = e > 65535 ? e - 65535 : 0;
    while (u32(e) != 0x06054B50) if (e-- == low) return false;
    std::size_t at = u32(e + 16);
    for (std::size_t left = u16(e + 10); left; --left) {
        if (at > size || size - at < 46 || u32(at) != 0x02014B50) return false;
        const std::size_t method = u16(at + 10), crc = u32(at + 16), packed = u32(at + 20), full = u32(at + 24);
        const std::size_t nameLen = u16(at + 28), skip = u16(at + 30) + u16(at + 32), local = u32(at + 42);
        if (size - at - 46 < nameLen) return false;
        if (zip.compare(at + 46, nameLen, name) == 0) {
            if (full > kMaxFile || local > size || size - local < 30 || u32(local) != 0x04034B50) return false;
            const std::size_t data = local + 30 + u16(local + 26) + u16(local + 28);
            if (data > size || size - data < packed) return false;
            if (method == 0) {
                if (packed != full) return false;
                out.assign(zip, data, full);
            } else if (method != 8 || !Inflate(d + data, packed, full, out)) {
                return false;
            }
            return Crc32(out) == crc;
        }
        at += 46 + nameLen + skip;
    }
    return false;
}

bool IsPluginDll(const std::string& s)
{
    if (s.size() < 0x200 || s.compare(0, 2, "MZ") != 0) return false;
    std::uint32_t pe = 0;
    std::memcpy(&pe, s.data() + 0x3C, 4);
    if (pe > s.size() - 24 || std::memcmp(s.data() + pe, "PE\0\0", 4) != 0) return false;
    std::uint16_t machine = 0, flags = 0;
    std::memcpy(&machine, s.data() + pe + 4, 2);
    std::memcpy(&flags, s.data() + pe + 22, 2);
    return machine == IMAGE_FILE_MACHINE_AMD64 && (flags & IMAGE_FILE_DLL);
}

bool Install(const std::wstring& dll, const std::wstring& dataDir, const std::string& data)
{
    // 临时文件名里不带 .dll，免得加载前置把它们也当插件
    const std::wstring fresh = dataDir + L"update.new", old = dataDir + L"update.old";
    if (!WriteNew(fresh, data)) {
        Log("更新：写入新文件失败（错误 %lu）", ::GetLastError());
        return false;
    }
    if (!Move(dll, old)) {
        Log("更新：移开旧文件失败（错误 %lu）", ::GetLastError());
        ::DeleteFileW(fresh.c_str());
        return false;
    }
    if (!Move(fresh, dll)) {
        Log("更新：放置新文件失败（错误 %lu），已还原旧文件", ::GetLastError());
        if (!Move(old, dll)) Log("更新：还原旧文件失败，旧文件在 BetterINQ\\update.old");
        ::DeleteFileW(fresh.c_str());
        return false;
    }
    return true;
}

void Start(const std::wstring& dll, const std::wstring& dataDir, const std::string& current)
{
    {
        std::lock_guard<std::mutex> lk(g_mx);
        if (g_status.Busy() || g_status.state == State::Done) return;
        g_status = Status();
        g_status.state = State::Checking;
    }
    Job* job = new Job{dll, dataDir, current};
    HANDLE t = ::CreateThread(nullptr, 0, Thread, job, 0, nullptr);
    if (t) {
        ::CloseHandle(t);
    } else {
        delete job;
        SetFail(Fail::Network);
    }
}

Status Get()
{
    std::lock_guard<std::mutex> lk(g_mx);
    return g_status;
}

void CleanUp(const std::wstring& dataDir)
{
    ::DeleteFileW((dataDir + L"update.old").c_str());
    ::DeleteFileW((dataDir + L"update.new").c_str());
}

} // namespace updater
