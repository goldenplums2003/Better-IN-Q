#pragma once
// 快捷键：手柄（XInput）和键盘组合，多个组合用 | 隔开。按下的那一刻触发一次。
#include <string>
#include <vector>

struct Combo {
    unsigned short pad = 0;      // XINPUT_GAMEPAD_* 按钮位
    bool lt = false, rt = false; // 扳机
    std::vector<int> keys;       // 键盘虚拟键
    bool IsPad() const { return pad || lt || rt; }
};

struct Hotkey {
    std::vector<Combo> alts;
    bool was = false;
    std::string bad;             // 认不出的写法（给日志）
    // 组合里的键都按着、但多按了组合里没有的 Ctrl / Shift / Alt，所以没触发：刚出现这种情况时
    // Fired 把那个修饰键（VK_*）记在这里，调用方写完日志清零
    int blockedBy = 0;
    bool blockedWas = false;
};

Hotkey ParseHotkey(const std::string& spec);

// ---- 设置快捷键时「按一下就认」用 ----
// 手柄按键位：XINPUT_GAMEPAD_* 的 16 位，加上两个扳机
constexpr unsigned kPadLT = 1u << 16, kPadRT = 1u << 17;
// 键盘上现在按着的、能当快捷键的键（虚拟键码；Esc 留给「取消」，空格回车这类不算；
// Delete / Backspace 也报，单按它们在面板里是「清除」）。小键盘是 Num0~Num9、Num/ Num* Num- Num+ Num.，
// 游戏默认不用，和 F 键一样可以单按；F13~F24 不报：键盘上一般没有，多半是别的软件发的，录键时会抢先被录进去
std::vector<int> KeysHeld();
std::string KeyName(int vk);   // Ctrl、F5、A……（给日志）
// 现在按着的 F13~F24（第一个），没有返回 0（给日志：查是不是别的软件在发这些键）
int ExtraFKeyHeld();

// 测试用：换掉查按键状态的函数（默认 GetAsyncKeyState）
void SetKeyStateForTest(short (*fn)(int));
// 一组键 → 快捷键写法（ParseHotkey 认得的），比如 LB+RB+LT+RT、Ctrl+F5
// ps = 按 PlayStation 的叫法写（L1、×、Share……），只用来显示，配置里一直存 Xbox 的
std::string PadComboText(unsigned mask, bool ps = false);
std::string KeyComboText(const std::vector<int>& vks);
// 同上，但不适合当快捷键时返回空串，why 里是原因（手柄单键、字母键不带修饰键……）
std::string PadComboSpec(unsigned mask, std::string& why);
std::string KeyComboSpec(const std::vector<int>& vks, std::string& why);

// 每帧调一次，返回这一帧是不是刚按下。只在游戏窗口在前台时生效。
class Input {
public:
    bool Init();
    void Poll();
    bool Fired(Hotkey& hk);
    unsigned PadHeld() const;    // 所有手柄现在按着的键（kPadLT/kPadRT 是扳机）
    void FocusForTest() { focused_ = true; }
private:
    bool Held(const Combo& c, int* extraMod) const;
    bool focused_ = false;
    bool padOk_ = false;
    unsigned short buttons_ = 0;
    unsigned char lt_ = 0, rt_ = 0;
};
