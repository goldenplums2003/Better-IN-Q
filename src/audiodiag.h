#pragma once
// ============================================================================
//  audiodiag.h —— 音效诊断：把游戏和 Wwise 之间的声音调用完整记下来（排查用，配置 AudioDiag=1 才开）
//
//  查「重开多次后音质变差 / 见切的叮、大居合、终结审判没声音」。之前的 filelog 只看得到游戏去
//  nativePC 查文件，看不到声音本身。这里在四层各挂一处，只记录，游戏的行为不变：
//    1. 声音指令队列：游戏各处要放声音、更新位置、改参数，都先往一个环形队列里塞指令（约 1024 格），
//       声音线程再一条条交给 Wwise。队列满了游戏直接丢掉这条指令，不报错
//       → 入队时队列已满、出队时因为游戏对象或事件 ID 无效被跳过的，逐条记
//    2. Wwise 接口（sWwiseLib 虚表）：所有接口计数；PostEvent、读卸音效库、State、全局 RTPC、Switch、
//       游戏对象注册注销、StopAll、StopPlayingID、ExecuteActionOnEvent 逐条记
//    3. 播放结束回调：每次播放从开始到结束多久。本该响一秒多的音效几毫秒就结束 = 没响出来。
//       同时写出这个对象结束时的空间参数（离听者多远、遮挡、对象级 RTPC）：播满了时长却听不见、发闷，看这里
//    4. 音效库资源（rWwiseBank）：加载卸载时的文件路径、引用计数
//    5. 音效库内存：游戏原地加载音效库，Wwise 整局直接读游戏的那块内存。每个库加载后记下每 256 字节的
//       校验值，主循环一直轮着复查（约两秒一轮），哪里被改了记下是哪个库、哪一段、哪个 wem
//    6. 混音引擎内部（akmeter）：每个声音解码出来的波形、乘上的音量和低通、每条总线进出效果器的电平。
//       声音照样播满却听不见时，靠它看信号断在哪一步；有声音明显比平时轻会自动做快照
//  再定时读：Wwise 各内存池用量、sWwiseManager 里各张表的长度、指令队列占用、进程内存。
//
//  每次开游戏写一个新文件 BetterINQ\audiodiag\年月日_时分秒.log（只留最近 30 个），
//  一行一条，格式见 audiodiag.cpp 开头。
// ============================================================================
#include <cstdint>
#include <string>

namespace audiodiag {

// 开记录文件、挂钩。dir 是插件目录（末尾带 \）。要等游戏代码解密后再调；
// 没装全返回 false、info 写原因，过一会儿可以再调（装上的部分不会重复装）
bool Install(const std::wstring& dir, const char* version, std::string& info);
bool Installed();
// 主循环里调（16ms 一次）：写出攒下的记录，盯读盘、任务状态、重开、玩家动作的变化，按时做快照
void Tick();
// 插件自己的事（快捷键重开、改设置等）记一行
void Note(const std::string& utf8);
// 标记键：记下这一刻并做一次完整快照，返回这是第几次标记（没开诊断返回 0）
int Mark();

// ---- 测试用：不挂游戏，直接调各个钩子函数，看写出来的记录 ----
namespace test {
bool Open(const std::wstring& file);                         // 只开记录文件
void Post(std::uint32_t evt, std::uint32_t obj, std::uint32_t flags, std::uint32_t pid);
void End(std::uint32_t pid, std::uint32_t obj);
void Register(std::uint32_t obj);
void Unregister(std::uint32_t obj);
void State(std::uint32_t group, std::uint32_t state);
void RtpcGlobal(std::uint32_t id, float v);
void Switch(std::uint32_t group, std::uint32_t state, std::uint32_t obj);
void Bank(bool load, std::uint32_t id, int akResult, const char* path);
// 带库内存的加载 / 卸载（Wwise 返回成功），用来测库内存校验
void BankAt(bool load, std::uint32_t id, const void* data, std::uint32_t size, const char* path);
// 所有库立刻查一遍；drainFirst = false 时先不收记录，模拟「库刚卸、记录还没收进来」
void CheckBanks(bool drainFirst);
// 空间参数（游戏坐标）
void Position(std::uint32_t obj, float x, float y, float z);
void Listener(std::uint32_t idx, float x, float y, float z);
void ObsOcc(std::uint32_t obj, std::uint32_t listener, float obs, float occ);
void RtpcObj(std::uint32_t id, float v, std::uint32_t obj);
// 模拟一次入队：queue 是假的队列对象（+28 头 +2C 尾 +58 容量），cmd 是假的指令
void QueuePush(void* queue, void* cmd);
void QueueExec(void* cmd);
void Close();
} // namespace test

} // namespace audiodiag
