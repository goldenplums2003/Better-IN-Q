#pragma once
// ============================================================================
//  updater.h —— 一键更新：从 GitHub Release 下载最新版，换掉插件文件，重启游戏生效
//
//  只在玩家点了按钮之后联网，不会自己检查。来源写死为本项目的仓库，只走 HTTPS；
//  发布包的 SHA-256 要和 GitHub 给出的一致才会装。
//  正在用的 DLL 不能覆盖、但可以改名：旧的挪成 BetterINQ\update.old，新的放到原位，
//  下次启动时删掉旧的。配置文件不动。
// ============================================================================
#include <string>

#include "lang.h"

namespace updater {

enum class State { Idle, Checking, Downloading, Latest, Done, Failed };
enum class Fail { None, Network, Reply, File, Write };

struct Status {
    State state = State::Idle;
    int percent = 0;         // 下载进度
    std::string version;     // Done：更新到的版本
    Fail fail = Fail::None;
    int http = 0;            // Fail::Reply：GitHub 返回的状态码
    bool Busy() const { return state == State::Checking || state == State::Downloading; }
};

// 失败原因，按界面语言
inline std::string FailText(const Status& s)
{
    switch (s.fail) {
    case Fail::Network: return T(Str::UpNoNet);
    case Fail::Reply: return TF(Str::UpBadReply, s.http);
    case Fail::File: return T(Str::UpBadFile);
    case Fail::Write: return T(Str::UpNoWrite);
    default: return std::string();
    }
}

// 在后台线程里做完整个更新；正在做或者已经更新好了就什么也不做。
// dll = 插件文件的完整路径，dataDir = 插件的数据文件夹（末尾带反斜杠），current = 现在的版本号
void Start(const std::wstring& dll, const std::wstring& dataDir, const std::string& current);
Status Get();
// 启动时调：删掉上次更新换下来的旧文件
void CleanUp(const std::wstring& dataDir);

// ---- 下面是各个步骤，拆开给测试用 ----
struct Release {
    std::string version;     // 标签名，去掉开头的 v
    std::string url;         // 发布包（zip）的下载地址
    std::string sha256;      // 小写十六进制
};
bool ParseRelease(const std::string& json, Release& out);
// 要不要装：release 比 current 新，或者版本号相同但 current 是测试版
bool ShouldInstall(const std::string& release, const std::string& current);
std::string Sha256(const std::string& data);
// 从 zip 里取一个文件（支持不压缩和 deflate），CRC 不对也算失败
bool Unzip(const std::string& zip, const std::string& name, std::string& out);
bool IsPluginDll(const std::string& data);
bool Install(const std::wstring& dll, const std::wstring& dataDir, const std::string& data);

} // namespace updater
