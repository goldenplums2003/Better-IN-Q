#pragma once
// ============================================================================
//  envinfo.h —— 音效诊断：记下这台机器的情况，免得远程排查时来回问
//
//  系统版本、内存、默认输出设备的格式（声道、采样率、空间音效）、游戏之外的模块、装了哪些插件和音效模组。
//  只记文件名、大小、版本：不记完整路径（里面可能有用户名），不记设备名（可能带人名）。
// ============================================================================
#include <string>
#include <vector>

namespace envinfo {

// 一次收集完（要读磁盘目录和音频接口，几十到几百毫秒，别在主循环里调）。每个元素是一行，已经带类别。
// pluginDir 是插件目录（末尾带 \），游戏的 nativePC 从它往上找
std::vector<std::string> Collect(const std::wstring& pluginDir);
// 还没写过的模块（同样只写文件名、版本、大小）；known 里放已经写过的
std::vector<std::string> NewModules(std::vector<std::string>& known);

} // namespace envinfo
