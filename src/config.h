#pragma once
#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "lang.h"

// 猫饭：HP、耐力、攻击、防御、属性耐性、技能×3（CT 里 fooditem 的 8 个数）
//   HP 0~5（+0 ~ +50）  耐力 0~2（+0/+25/+50）  攻击/防御/属性耐性 0~3（无/小/中/大）
//   技能 -1 = 无，0~56 见 food skill 表
struct FoodPreset {
    std::string name;         // 面板里显示的名字，空 = 「猫饭 编号」
    int hp = 0, stamina = 0, attack = 0, defense = 0, elemRes = 0;
    int skill[3] = {-1, -1, -1};
};

// 任务选「无」：按重开快捷键时不重开，原地套用装备、道具、猫饭
constexpr int kQuestNone = -1;
// 全套里猫饭选「当前猫饭」：不指定预设，重开后把玩家自己吃的那份写回去
constexpr int kFoodCurrent = -1;

// 全套：装备套装 + 道具套装 + 联动快捷栏 + 猫饭 + 任务（CT 里 allsetitem 的一行）
struct LoadoutSet {
    std::string name;
    std::string equip;        // 编号 1..224，或游戏里起的名字
    std::string item;         // 编号 1..80，或游戏里起的名字
    bool linkRadial = false;  // 套道具时联动快捷栏
    int food = 0;             // 猫饭编号，0 = 不改，kFoodCurrent = 当前猫饭
    int quest = 0;            // 任务 ID，0 = 不改（用全局的），kQuestNone = 无（原地套用）
};

struct Config {
    // [General]
    int questId = 0;            // 重开时接的任务，0 = 上一次的，kQuestNone = 无（原地套用）
    bool reset = false;         // 重置后从据点重接（慢，但完全走正规流程）
    bool acceptOnly = false;    // 只接任务不出发
    bool wyvern = false;        // 普通地图用翼龙起始
    std::string activeSet;      // 重开时套用的全套，空 = 不套用
    int food = 0;               // 每次进任务都吃的猫饭，0 = 不管
    bool quickBlackout = true;  // 缩短转场黑屏
    bool quickReset = true;     // 快速重置（CT 的 +1B71596 4→5，重置时跳过一段流程）
    bool logFileLoads = false;  // 把游戏读的音效文件写进日志（排查煌黑龙音效用，见 filelog.h）
    bool mantleFix = true;      // 黑龙开局脱衣装的修复（排查用：0 = 关掉做对照）
    bool audioDiag = false;     // 音效诊断：把游戏和 Wwise 之间的声音调用全记下来（排查用，见 audiodiag.h）
    bool foodEveryQuest = false;  // 自己正常接任务出发时也换成插件的猫饭（关着 = 只有插件重开才换）
    int panelOpacity = 80;      // 面板不透明度 %，越小越透
    std::string language = "zh";  // 界面语言 zh / en / ja（见 lang.h）。老配置里没有这一项 = 中文
    int debug = 0;

    // [Hotkeys]  多个组合用 | 隔开，例如  LB+RB+LT+RT | Ctrl+R
    std::string hkRestart = "LB+RB+LT+RT";
    std::string hkResetOnly;    // 只重置回据点（不接任务），默认不设
    std::string hkPanel = "View+Menu | Insert";
    std::string hkAudioMark = "Home";   // 音效诊断开着时：听到音效不对按一下，记下这一刻

    std::vector<LoadoutSet> sets;         // 面板里就按这个顺序列
    std::map<int, FoodPreset> foods;
    std::vector<int> foodOrder;           // 猫饭在面板里的顺序（按编号；没列到的排在后面）

    const LoadoutSet* FindSet(const std::string& n) const {
        for (const auto& s : sets) if (s.name == n) return &s;
        return nullptr;
    }
    // 重开时实际用的任务：套装里指定了就用套装的，否则用全局的
    int EffectiveQuest() const {
        const LoadoutSet* s = activeSet.empty() ? nullptr : FindSet(activeSet);
        return (s && s->quest) ? s->quest : questId;
    }
    // 进任务时实际吃的猫饭，同上
    int EffectiveFood() const {
        const LoadoutSet* s = activeSet.empty() ? nullptr : FindSet(activeSet);
        return (s && s->food) ? s->food : food;
    }
    // 在猫饭页选一份：当前套装里指定了猫饭就改套装里的（重开时以套装的为准，只改全局的不起作用），否则改全局的
    void PickFood(int id) {
        for (auto& s : sets)
            if (!activeSet.empty() && s.name == activeSet && s.food) { s.food = id; return; }
        food = id;
    }
    // 猫饭按面板里的顺序排好的编号
    std::vector<int> FoodIds() const {
        std::vector<int> r;
        for (int id : foodOrder)
            if (foods.count(id) && std::find(r.begin(), r.end(), id) == r.end()) r.push_back(id);
        for (const auto& kv : foods)
            if (std::find(r.begin(), r.end(), kv.first) == r.end()) r.push_back(kv.first);
        return r;
    }
    // 猫饭在面板里显示的名字
    std::string FoodName(int id) const {
        if (id == kFoodCurrent) return T(Str::FoodCurrent);
        auto it = foods.find(id);
        return (it != foods.end() && !it->second.name.empty()) ? it->second.name : TF(Str::FoodN, id);
    }
};

// 读 ini（UTF-8，可带 BOM）。文件不在就写一份默认的。
bool LoadConfig(const std::wstring& path, Config& cfg, std::string& err);
// 第一次运行、或者配置读不了时用的界面语言：跟 Windows 的显示语言走（中文、日文之外的都用英文）
Lang SystemLang();
bool SaveDefaultConfig(const std::wstring& path);
// 面板里改了设置后整份重写（注释是模板里的，手写的注释不会保留）。先写临时文件再替换，
// 写到一半崩了也不会留下半个文件。
bool SaveConfig(const std::wstring& path, const Config& cfg);
