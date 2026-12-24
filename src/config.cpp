#include "config.h"

#include <windows.h>
#include <cstdlib>
#include <cstring>

namespace {

std::string Trim(const std::string& s)
{
    std::size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r')) ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r')) --e;
    return s.substr(b, e - b);
}

// 去掉行内注释：「 ;」或「 #」之后的都算注释（值里本身不会出现分号）
std::string StripComment(const std::string& v)
{
    for (std::size_t i = 0; i < v.size(); ++i)
        if ((v[i] == ';' || v[i] == '#') && (i == 0 || v[i - 1] == ' ' || v[i - 1] == '\t'))
            return v.substr(0, i);
    return v;
}

bool ReadAll(const std::wstring& path, std::string& out)
{
    HANDLE h = ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                             OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    ::GetFileSizeEx(h, &sz);
    out.resize((std::size_t)sz.QuadPart);
    DWORD rd = 0;
    const BOOL ok = out.empty() || ::ReadFile(h, &out[0], (DWORD)out.size(), &rd, nullptr);
    ::CloseHandle(h);
    if (!ok) return false;
    out.resize(rd);
    if (out.compare(0, 3, "\xEF\xBB\xBF") == 0) out.erase(0, 3);
    return true;
}

bool Bool(const std::string& v) { return v == "1" || v == "true" || v == "on" || v == "yes"; }
int Clamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
constexpr int kMaxFoodSkill = 56;   // 猫饭技能编号 0~56（见 foodskills.inc），-1 = 无

} // namespace

namespace {

// 配置 → ini 文本。默认配置和面板保存共用这一份模板。
std::string Render(const Config& c)
{
    auto kv = [](const char* k, const std::string& v, const char* note) {
        std::string line = std::string(k) + "=" + v;
        if (note && *note) {
            if (line.size() < 21) line.append(21 - line.size(), ' ');
            line += " ; ";
            line += note;
        }
        return line + "\r\n";
    };
    auto num = [](int v) { return std::to_string(v); };
    std::string o = "\xEF\xBB\xBF";
    o += Tr("; Better-IN-Q 配置。面板里改的设置会自动存回这里；手改的话下次进游戏生效。\r\n\r\n");
    o += "[General]\r\n";
    o += kv("QuestID", num(c.questId), Tr("重开时接的任务 ID，0 = 用上一次的任务，-1 = 无（不重开，原地套用）"));
    o += kv("Reset", num(c.reset), Tr("1 = 重置后回据点再接（慢，完全走正规流程）"));
    o += kv("AcceptOnly", num(c.acceptOnly), Tr("1 = 只接任务，不出发"));
    o += kv("WyvernStart", num(c.wyvern), Tr("1 = 普通地图用翼龙起始"));
    // 套装名在面板里打不进 ; 和 #，这一行可以照旧带行尾注释（老版本写的配置也是这样）
    o += kv("ActiveSet", c.activeSet, Tr("重开时套用的全套（下面 [Set.名字]），空 = 不套"));
    o += kv("Food", num(c.food), Tr("每次进任务都吃的猫饭（下面 [Food.编号]），0 = 不管"));
    o += kv("QuickBlackout", num(c.quickBlackout), Tr("缩短转场黑屏"));
    o += kv("QuickReset", num(c.quickReset), Tr("快速重置（关掉重开会慢一点）"));
    o += kv("FoodEveryQuest", num(c.foodEveryQuest), Tr("1 = 自己正常接任务也换成插件的猫饭，0 = 只有插件重开才换"));
    o += kv("PanelOpacity", num(c.panelOpacity), Tr("面板不透明度 30~100"));
    o += kv("Language", c.language, Tr("界面语言 Language / 言語: zh = 中文, en = English, ja = 日本語"));
    if (!c.foods.empty()) {
        std::string order;
        for (int id : c.FoodIds()) order += (order.empty() ? "" : ",") + num(id);
        o += kv("FoodOrder", order, Tr("猫饭在面板里的顺序"));
    }
    if (c.logFileLoads) o += kv("LogFileLoads", num(c.logFileLoads), Tr("1 = 把游戏读的音效文件写进日志（排查用）"));
    if (!c.mantleFix) o += kv("MantleFix", num(c.mantleFix), Tr("0 = 关掉黑龙开局脱衣装的修复（排查用）"));
    if (c.audioDiag) o += kv("AudioDiag", num(c.audioDiag), Tr("1 = 记录音效诊断（排查用）"));
    if (c.debug) o += kv("Debug", num(c.debug), "");
    o += "\r\n[Hotkeys]\r\n";
    o += Tr("; 手柄：A B X Y LB RB LT RT LS RS Up Down Left Right View Menu\r\n");
    o += Tr("; 键盘：Ctrl Shift Alt F1~F12 A~Z 0~9 Num0~Num9 Num/ Num* Num- Num+ Num.（小键盘） Insert Delete Home End PageUp PageDown\r\n");
    o += Tr("; 多个组合用 | 隔开\r\n");
    o += kv("Restart", c.hkRestart, Tr("重开"));
    o += kv("ResetOnly", c.hkResetOnly, Tr("只重置回据点（不接任务）"));
    o += kv("Panel", c.hkPanel, Tr("打开/关闭面板"));
    if (c.audioDiag) o += kv("AudioMark", c.hkAudioMark, Tr("音效诊断：标记音效异常的时刻"));
    o += Tr("\r\n; 全套：Equip/Item 写游戏里的套装名字，或游戏列表里看到的编号\r\n");
    if (c.sets.empty())
        o += Tr(";[Set.示例]\r\n;Equip=1\r\n;Item=1\r\n;LinkRadial=0\r\n;Food=1\r\n;Quest=66845\r\n");
    for (const auto& s : c.sets) {
        o += "[Set." + s.name + "]\r\n";
        o += kv("Equip", s.equip, "");
        o += kv("Item", s.item, "");
        o += kv("LinkRadial", num(s.linkRadial), Tr("套道具时联动快捷栏"));
        o += kv("Food", num(s.food), "");
        o += kv("Quest", num(s.quest), Tr("0 = 用上面的 QuestID，-1 = 无（原地套用）"));
        o += "\r\n";
    }
    o += Tr("; 猫饭：HP 0~5（+0~+50） Stamina 0~2（+0/+25/+50） Attack/Defense/ElemRes 0~3（无/小/中/大）"
         " Skills 三个技能编号，-1 = 无\r\n");
    if (c.foods.empty())
        o += ";[Food.1]\r\n;HP=5\r\n;Stamina=2\r\n;Attack=3\r\n;Defense=0\r\n;ElemRes=0\r\n;Skills=9,32,39\r\n";
    for (const auto& kvp : c.foods) {
        const FoodPreset& f = kvp.second;
        o += "[Food." + num(kvp.first) + "]\r\n";
        if (!f.name.empty()) o += kv("Name", f.name, "");
        o += kv("HP", num(f.hp), "");
        o += kv("Stamina", num(f.stamina), "");
        o += kv("Attack", num(f.attack), "");
        o += kv("Defense", num(f.defense), "");
        o += kv("ElemRes", num(f.elemRes), "");
        o += kv("Skills", num(f.skill[0]) + "," + num(f.skill[1]) + "," + num(f.skill[2]), "");
        o += "\r\n";
    }
    return o;
}

bool WriteAll(const std::wstring& path, const std::string& s, DWORD disposition)
{
    HANDLE h = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, disposition, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wr = 0;
    const BOOL ok = ::WriteFile(h, s.data(), (DWORD)s.size(), &wr, nullptr) && wr == s.size();
    ::CloseHandle(h);
    return ok != FALSE;
}

} // namespace

Lang SystemLang()
{
    const int id = PRIMARYLANGID(::GetUserDefaultUILanguage());
    return id == LANG_CHINESE ? Lang::Zh : id == LANG_JAPANESE ? Lang::Ja : Lang::En;
}

bool SaveDefaultConfig(const std::wstring& path)
{
    Config c;
    c.language = LangCode(SystemLang());
    return WriteAll(path, Render(c), CREATE_NEW);
}

bool SaveConfig(const std::wstring& path, const Config& cfg)
{
    const std::wstring tmp = path + L".tmp";
    if (!WriteAll(tmp, Render(cfg), CREATE_ALWAYS)) return false;
    return ::MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
}

bool LoadConfig(const std::wstring& path, Config& cfg, std::string& err)
{
    std::string txt;
    bool read = ReadAll(path, txt);
    // 文件在但读不了（杀毒、同步盘、编辑器正占着）：等一等再读，别当成没有
    for (int i = 0; i < 10 && !read && ::GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; ++i) {
        ::Sleep(200);
        read = ReadAll(path, txt);
    }
    if (!read) {
        if (::GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
            err = Tr("配置文件读取失败，可能被其他程序占用");
            return false;
        }
        SaveDefaultConfig(path);
        if (!ReadAll(path, txt)) { err = Tr("配置文件读取失败，且无法创建"); return false; }
    }
    cfg = Config();
    std::string sec;
    LoadoutSet* curSet = nullptr;
    FoodPreset* curFood = nullptr;
    std::size_t pos = 0;
    while (pos < txt.size()) {
        std::size_t eol = txt.find('\n', pos);
        if (eol == std::string::npos) eol = txt.size();
        std::string line = Trim(txt.substr(pos, eol - pos));
        pos = eol + 1;
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        if (line[0] == '[' && line.back() == ']') {
            sec = Trim(line.substr(1, line.size() - 2));
            curSet = nullptr;
            curFood = nullptr;
            if (sec.compare(0, 4, "Set.") == 0) {
                cfg.sets.push_back(LoadoutSet());
                curSet = &cfg.sets.back();
                curSet->name = Trim(sec.substr(4));
                // 手改出来的重名：后面的加编号（面板按名字区分每一行，重名会串）
                const std::string base = curSet->name;
                for (int k = 2; cfg.FindSet(curSet->name) != curSet; ++k) curSet->name = base + " (" + std::to_string(k) + ")";
            } else if (sec.compare(0, 5, "Food.") == 0) {
                const int id = std::atoi(sec.c_str() + 5);
                curFood = id > 0 ? &cfg.foods[id] : nullptr;   // 0 在别处表示「不吃」，手改出来的 0 号不认
            }
            continue;
        }
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = Trim(line.substr(0, eq));
        // 套装名、猫饭名是游戏里或面板里起的名字，可能带 # 或 ;：这几项不认行尾注释（存的时候也不往后面写注释）
        const bool nameKey = (curSet && (k == "Equip" || k == "Item")) || (curFood && k == "Name");
        const std::string v = nameKey ? Trim(line.substr(eq + 1)) : Trim(StripComment(line.substr(eq + 1)));
        const int n = std::atoi(v.c_str());
        if (sec == "General") {
            if (k == "QuestID") cfg.questId = n;
            else if (k == "Reset") cfg.reset = Bool(v);
            else if (k == "AcceptOnly") cfg.acceptOnly = Bool(v);
            else if (k == "WyvernStart") cfg.wyvern = Bool(v);
            else if (k == "ActiveSet") cfg.activeSet = v;
            else if (k == "Food") cfg.food = n < 0 ? 0 : n;   // 「当前猫饭」只在全套里选，全局不认
            else if (k == "QuickBlackout") cfg.quickBlackout = Bool(v);
            else if (k == "QuickReset") cfg.quickReset = Bool(v);
            else if (k == "LogFileLoads") cfg.logFileLoads = Bool(v);
            else if (k == "MantleFix") cfg.mantleFix = Bool(v);
            else if (k == "AudioDiag") cfg.audioDiag = Bool(v);
            else if (k == "FoodEveryQuest") cfg.foodEveryQuest = Bool(v);
            else if (k == "PanelOpacity") cfg.panelOpacity = n < 30 ? 30 : (n > 100 ? 100 : n);
            else if (k == "Language") cfg.language = LangCode(LangFromCode(v));
            else if (k == "Debug") cfg.debug = n;
            else if (k == "FoodOrder") {
                for (std::size_t p = 0; p <= v.size();) {
                    std::size_t e = v.find(',', p);
                    if (e == std::string::npos) e = v.size();
                    const std::string t = Trim(v.substr(p, e - p));
                    if (!t.empty()) cfg.foodOrder.push_back(std::atoi(t.c_str()));
                    p = e + 1;
                }
            }
        } else if (sec == "Hotkeys") {
            if (k == "Restart") cfg.hkRestart = v;
            else if (k == "ResetOnly") cfg.hkResetOnly = v;
            else if (k == "Panel") cfg.hkPanel = v;
            else if (k == "AudioMark") cfg.hkAudioMark = v;
        } else if (curSet) {
            if (k == "Equip") curSet->equip = v;
            else if (k == "Item") curSet->item = v;
            else if (k == "LinkRadial") curSet->linkRadial = Bool(v);
            else if (k == "Food") curSet->food = n < kFoodCurrent ? 0 : n;
            else if (k == "Quest") curSet->quest = n;
        } else if (curFood) {
            if (k == "Name") curFood->name = v;
            // 范围外的值游戏拿去查表会越界：夹到面板能选的范围
            else if (k == "HP") curFood->hp = Clamp(n, 0, 5);
            else if (k == "Stamina") curFood->stamina = Clamp(n, 0, 2);
            else if (k == "Attack") curFood->attack = Clamp(n, 0, 3);
            else if (k == "Defense") curFood->defense = Clamp(n, 0, 3);
            else if (k == "ElemRes") curFood->elemRes = Clamp(n, 0, 3);
            else if (k == "Skills") {
                int i = 0;
                for (std::size_t p = 0; p <= v.size() && i < 3;) {
                    std::size_t c = v.find(',', p);
                    if (c == std::string::npos) c = v.size();
                    const std::string t = Trim(v.substr(p, c - p));
                    if (!t.empty()) curFood->skill[i++] = Clamp(std::atoi(t.c_str()), -1, kMaxFoodSkill);
                    p = c + 1;
                }
            }
        }
    }
    return true;
}
