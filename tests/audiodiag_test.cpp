// 音效诊断（audiodiag）的测试：不挂游戏，直接喂各个钩子会记的东西，看写出来的记录文件。
// 查的是主循环那一侧：配对（开始 / 结束）、去重（RTPC、Switch）、音效库计数、指令队列满了的判断、快照里的现状。
#include "audiodiag.h"
#include "envinfo.h"
#include "log.h"
#include "inq.h"

#include <windows.h>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace inq { State g; }   // audiodiag 读它看插件重开到哪一步；测试里不链 inq.cpp

static int g_fail = 0;
#define CHECK(cond, ...) do { if (cond) std::printf("  ok   " __VA_ARGS__); \
    else { std::printf("  FAIL " __VA_ARGS__); ++g_fail; } std::printf("\n"); } while (0)

static int Count(const std::string& all, const std::string& s)
{
    int n = 0;
    for (std::size_t p = all.find(s); p != std::string::npos; p = all.find(s, p + 1)) ++n;
    return n;
}

int main()
{
    wchar_t tmp[MAX_PATH];
    ::GetTempPathW(MAX_PATH, tmp);
    const std::wstring file = std::wstring(tmp) + L"binq_audiodiag_test.log";
    CHECK(audiodiag::test::Open(file), "开记录文件");

    // 空间参数：对象 8 在 (100,0,0)，0 号听者在 (100,0,40) → 距离 40；1 号听者不算。
    // 遮挡只认 0 号听者；对象级 RTPC 同一个 id 只占一格。结束时写在 X 行末尾，按标记键写出 J 行
    audiodiag::test::Register(8);
    audiodiag::test::Position(8, 100, 0, 0);
    audiodiag::test::Listener(0, 100, 0, 40);
    audiodiag::test::Listener(1, 0, 0, 0);
    audiodiag::test::ObsOcc(8, 0, 0.25f, 0.5f);
    audiodiag::test::ObsOcc(8, 1, 0.9f, 0.9f);
    audiodiag::test::RtpcObj(77, 0.25f, 8);
    audiodiag::test::RtpcObj(78, 1.0f, 8);
    audiodiag::test::RtpcObj(77, 0.5f, 8);
    audiodiag::test::Post(500, 8, 1, 21);
    audiodiag::test::End(21, 8);
    const int mark = audiodiag::Mark();
    // 重新注册：表里清空，结束时四列是 - - - 0
    audiodiag::test::Register(8);
    audiodiag::test::Post(600, 8, 1, 22);
    audiodiag::test::End(22, 8);
    audiodiag::test::Unregister(8);

    // 播放：要了结束回调的配上结束；没要的不等；失败的（pid 0）照记
    audiodiag::test::Post(100, 5, 1, 11);
    audiodiag::test::Post(200, 5, 0, 12);
    audiodiag::test::Post(300, 6, 1, 0);
    audiodiag::test::Post(400, 7, 1, 13);   // 一直不结束
    audiodiag::test::End(11, 5);
    audiodiag::test::End(99, 5);             // 开始没记到的
    // 游戏对象
    audiodiag::test::Register(5);
    audiodiag::test::Register(6);
    audiodiag::test::Unregister(5);
    // State 每次都记；全局 RTPC、Switch 值变了才记
    audiodiag::test::State(1, 2);
    audiodiag::test::RtpcGlobal(7, 0.5f);
    audiodiag::test::RtpcGlobal(7, 0.5f);
    audiodiag::test::RtpcGlobal(7, 0.75f);
    audiodiag::test::Switch(3, 4, 5);
    audiodiag::test::Switch(3, 4, 5);
    audiodiag::test::Switch(3, 9, 5);
    audiodiag::test::Switch(3, 4, 6);        // 另一个对象：单独算
    // 音效库：加载两次卸载一次，还剩一份；加载失败的不算
    audiodiag::test::Bank(true, 1234, 1, "sound\\wp\\wp03\\wp03_se");
    audiodiag::test::Bank(true, 1234, 1, "-");
    audiodiag::test::Bank(false, 1234, 1, "-");
    audiodiag::test::Bank(true, 555, 2, "sound\\em\\em013");
    audiodiag::test::Bank(true, 777, 1, "sound\\st\\st101");
    audiodiag::test::Bank(false, 777, 1, "sound\\st\\st101");

    // 指令队列：容量 4，头 2 尾 3 → 下一格就是尾，满了，这条被丢
    alignas(8) unsigned char q[0x60] = {}, cmd[0xD0] = {};
    auto put = [](unsigned char* p, int off, std::uint32_t v) { std::memcpy(p + off, &v, 4); };
    put(q, 0x58, 4);
    put(q, 0x28, 2);
    put(q, 0x2C, 3);
    put(cmd, 0xC, 9);
    put(cmd, 0x20, 777);
    put(cmd, 0x8, 5);
    audiodiag::test::QueuePush(q, cmd);
    put(q, 0x28, 0);
    put(q, 0x2C, 0);
    audiodiag::test::QueuePush(q, cmd);      // 空队列：不丢
    put(q, 0x28, 3);
    put(q, 0x2C, 1);
    audiodiag::test::QueuePush(q, cmd);      // 头 3 尾 1：下一格 0，没满
    // 出队：被取消的、游戏对象无效的放音效指令记下；正常的不记
    cmd[0xC4] = 1;
    audiodiag::test::QueueExec(cmd);
    cmd[0xC4] = 0;
    put(cmd, 0x8, 0xFFFFFFFF);
    audiodiag::test::QueueExec(cmd);
    put(cmd, 0x8, 5);
    audiodiag::test::QueueExec(cmd);
    audiodiag::Note("说明一行");

    // 库内存校验。假库：BKHD(8) / DIDX 两段 wem（111 在 DATA 内 0~511，222 在 512~1023）/ DATA(1024) / HIRC(16)
    //   库内偏移：BKHD 0，DIDX 16，DATA 段头 48、内容 56~1079，HIRC 1080；共 1104 字节，256 字节一格
    const std::uint32_t kBankSize = 1104;
    auto build = [&](unsigned char* b) {
        std::memset(b, 0, kBankSize);
        auto sect = [&](int off, const char* tag, std::uint32_t len) { std::memcpy(b + off, tag, 4); put(b, off + 4, len); };
        sect(0, "BKHD", 8);
        sect(16, "DIDX", 24);
        put(b, 24, 111), put(b, 28, 0), put(b, 32, 512);
        put(b, 36, 222), put(b, 40, 512), put(b, 44, 512);
        sect(48, "DATA", 1024);
        for (int i = 56; i < 1080; ++i) b[i] = (unsigned char)(i * 7);
        sect(1080, "HIRC", 16);
    };
    unsigned char bank0[kBankSize];      // 原样一份，核对 I 行里写出的字节
    build(bank0);
    unsigned char* bank = static_cast<unsigned char*>(::VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    build(bank);
    audiodiag::test::BankAt(true, 4242, bank, kBankSize, "sound\\test\\bank");
    audiodiag::test::CheckBanks(true);   // 第一轮：记基准
    audiodiag::test::CheckBanks(true);   // 没变：不记
    bank[656] ^= 0xFF;                   // 第 2 格（512~767），DATA 内 600 → wem 222
    audiodiag::test::CheckBanks(true);   // 记一行 I
    audiodiag::test::CheckBanks(true);   // 基准已经换成现在的：不再记
    // 已经加载着又用另一块内存加载：记 i，引用加一；卸一次还在查，卸两次才不查
    unsigned char other[16] = {};
    audiodiag::test::BankAt(true, 4242, other, kBankSize, "sound\\test\\bank");
    audiodiag::test::BankAt(false, 4242, bank, 0, "-");
    bank[300] ^= 1;                      // 第 1 格（256~511），DATA 内 200 → wem 111
    audiodiag::test::CheckBanks(true);
    audiodiag::test::BankAt(false, 4242, bank, 0, "-");
    bank[200] ^= 1;
    audiodiag::test::CheckBanks(true);   // 已卸：不查
    // 库刚卸、记录还没收进来，游戏就把内存释放改掉了：查到的变化不算
    audiodiag::test::BankAt(true, 4343, bank, kBankSize, "sound\\test\\b2");
    audiodiag::test::CheckBanks(true);
    bank[700] ^= 1;
    audiodiag::test::BankAt(false, 4343, bank, 0, "-");
    audiodiag::test::CheckBanks(false);
    // 库还加载着，那块内存却已经不在了（释放了没卸）：记「读不了」
    unsigned char* gone = static_cast<unsigned char*>(::VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    build(gone);
    audiodiag::test::BankAt(true, 4444, gone, kBankSize, "sound\\test\\gone");
    audiodiag::test::CheckBanks(true);
    ::VirtualFree(gone, 0, MEM_RELEASE);
    audiodiag::test::CheckBanks(true);
    audiodiag::test::CheckBanks(true);   // 只记一次
    audiodiag::test::Close();
    ::VirtualFree(bank, 0, MEM_RELEASE);

    std::ifstream in(file.c_str(), std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string all = ss.str();
    std::printf("----\n%s----\n", all.c_str());

    CHECK(Count(all, "\tE\t100\t5\t1\t11\n") == 1 && Count(all, "\tE\t300\t6\t1\t0\n") == 1, "PostEvent 逐条记，失败的 pid 是 0");
    CHECK(Count(all, "\tX\t11\t5\t100\t") == 1, "结束回调配上开始：带事件 ID 和时长");
    CHECK(Count(all, "\tX\t99\t5\t-\t-\t") == 1, "开始没记到的结束：事件和时长写 -");
    CHECK(mark == 1, "标记键返回第几次");
    CHECK(Count(all, "\tX\t21\t8\t500\t") == 1 && Count(all, "\t40\t0.25\t0.50\t2\n") == 1,
          "播放结束带空间参数：距离 40、遮挡 0.25、闭塞 0.50、对象 RTPC 2 个（1 号听者不算，同一 id 只占一格）");
    CHECK(Count(all, "\tX\t22\t8\t600\t") == 1 && Count(all, "\t-\t-\t-\t0\n") >= 1, "对象重新注册后空间参数清空");
    CHECK(Count(all, "\tJ\t21\t8\t500\t") == 1 && Count(all, "\t100,0,0\t100,0,40\t0.25\t0.50\t77:0.5\t78:1\n") == 1,
          "标记时写出最近播放的完整空间参数：位置、听者位置、遮挡、闭塞、RTPC id:值");
    CHECK(Count(all, "\t=H\t0:100,0,40\t1:0,0,0\n") >= 1, "快照里列出设过的听者位置");
    CHECK(Count(all, "\tR\t7\t") == 2, "全局 RTPC 值没变不重复记（0.5 记一次，0.75 记一次）");
    CHECK(Count(all, "\tW\t3\t") == 3, "Switch：同一对象同一组的值变了才记，别的对象单独算");
    CHECK(Count(all, "\tS\t1\t2\n") == 1, "State 记下");
    CHECK(Count(all, "\tG\t5\t") == 1 && Count(all, "\tg\t5\t") == 1, "注册 / 注销游戏对象");
    CHECK(Count(all, "\tL\t1234\t1\t0\tsound\\wp\\wp03\\wp03_se\n") == 1, "加载音效库：id、错误码、触发它的资源路径");
    CHECK(Count(all, "\tL\t555\t2\t") == 1, "加载失败的错误码照记");
    CHECK(Count(all, "\t1234:1:sound\\wp\\wp03\\wp03_se") == 1 && Count(all, "\t555:") == 0 && Count(all, "\t777:") == 0,
          "快照里的音效库：加载两次卸载一次还剩 1 份，失败的、卸掉的不在");
    CHECK(Count(all, "\tD\t9\t777\t5\t3\n") == 1, "指令队列满了：记下被丢的指令（类型、事件、对象、占用）");
    CHECK(Count(all, "\tD\t") == 1, "没满的不记");
    CHECK(Count(all, "\tZ\t9\t777\t5\t1\n") == 1 && Count(all, "\tZ\t9\t777\t-\t2\n") == 1, "出队被跳过的：已取消、对象无效");
    CHECK(Count(all, "\tZ\t") == 2, "正常执行的不记");
    CHECK(Count(all, "对象 1\t未结束 1\t") == 1, "快照：注册着 1 个对象，1 个播放没结束");
    CHECK(Count(all, "\t=P\t13:400:7:") == 1, "快照：列出没结束的播放（pid:事件:对象:多久）");
    CHECK(Count(all, "\t#\t说明一行\n") == 1, "插件自己的说明");
    CHECK(Count(all, "\t=Q\t0\t0\t0\t0\t3\t1\n") == 1, "快照：队列占用峰值 3、累计丢 1（测试里读不到真队列，前几项是 0）");
    {
        unsigned char now[256];
        std::memcpy(now, bank0 + 512, 256);
        now[656 - 512] ^= 0xFF;
        char hex[520] = {};
        for (int i = 0; i < 256; ++i) std::snprintf(hex + 2 * i, 3, "%02x", now[i]);
        CHECK(Count(all, std::string("\tI\t4242\t512\t768\t1\tDATA\t111,222\tsound\\test\\bank\t") + hex + "\n") == 1,
              "库内存变了：库 id、偏移范围、格数、段、这一格碰到的 wem、路径、这一格现在的全部字节");
    }
    CHECK(Count(all, "\tI\t4242\t256\t512\t1\tDATA\t111\t") == 1, "又加载过一次、只卸了一次：还在查");
    CHECK(Count(all, "\tI\t4242\t") == 2, "没变不记，同一处只记一次，卸干净后不再查");
    CHECK(Count(all, "\ti\t4242\t") == 1, "已加载着又用另一块内存加载：记一行 i");
    CHECK(Count(all, "\tI\t4343\t") == 0, "刚卸的库被改：先收记录再确认，不算");
    CHECK(Count(all, "\tI\t4444\t-\t-\t0\t读不了\t-\tsound\\test\\gone\t") == 1, "加载着的库内存读不了：记一次");
    CHECK(Count(all, "\t=I\t1\t1\t1\t") == 1, "快照 =I：还在查 1 个库（读不了的那个），1KB，基准 1KB");

    ::DeleteFileW(file.c_str());
    // 环境信息：真去问系统和音频接口（曾经只在优化版里崩，所以要在这里跑一遍）
    {
        wchar_t tmp[MAX_PATH] = {}, user[256] = {};
        ::GetTempPathW(MAX_PATH, tmp);
        const std::wstring np = std::wstring(tmp) + L"binq_env_test\\";
        for (const wchar_t* d : {L"", L"plugins", L"sound", L"sound\\wwise"}) ::CreateDirectoryW((np + d).c_str(), nullptr);
        for (const wchar_t* f : {L"plugins\\a.dll", L"sound\\wwise\\b.nbnk"}) {
            HANDLE h = ::CreateFileW((np + f).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
            if (h != INVALID_HANDLE_VALUE) ::CloseHandle(h);
        }
        const std::vector<std::string> l = envinfo::Collect(np + L"plugins\\");
        int sys = 0, audio = 0, mod = 0, plug = 0, snd = 0;
        for (const std::string& s : l) {
            sys += s.compare(0, 7, "系统\t") == 0;
            audio += s.compare(0, 6, "音频") == 0;
            mod += s.compare(0, 6, "模块") == 0;
            plug += s.find("插件\ta.dll\t0") == 0;
            snd += s.find("音效模组\tsound\\wwise\\b.nbnk\t0") == 0;
        }
        CHECK(sys == 2 && audio >= 1 && mod >= 1 && plug == 1 && snd == 1, "环境信息：系统 %d、音频 %d、模块 %d、插件 %d、音效模组 %d", sys, audio, mod,
              plug, snd);
        ::GetEnvironmentVariableW(L"USERPROFILE", user, 256);
        const std::string home = ToUtf8(user);
        bool leak = false;
        for (const std::string& s : l) leak = leak || (!home.empty() && s.find(home) != std::string::npos);
        CHECK(!leak, "环境信息里没有用户目录");
        std::vector<std::string> known;
        CHECK(!envinfo::NewModules(known).empty() && envinfo::NewModules(known).empty(), "新模块只写一次");
    }

    std::printf(g_fail ? "audiodiag_test：%d 项失败\n" : "audiodiag_test：全部通过\n", g_fail);
    return g_fail ? 1 : 0;
}
