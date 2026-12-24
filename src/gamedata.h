#pragma once
// 任务表、猫饭技能名（都从 INQ.CT 抽出来，见 tools/gen_quests.py）
#include <string>

#include "lang.h"

struct QuestGroup { const char* zh; const char* en; const char* ja; };
struct QuestInfo { int group; int id; const char* zh; const char* en; const char* ja; const char* pinyin; };
struct FoodSkillName { int id; const char* zh; const char* en; const char* ja; };

namespace gamedata {

// 当前界面语言的名字
inline const char* GroupName(const QuestGroup& g) { return PickLang(g.zh, g.en, g.ja); }
inline const char* QuestName(const QuestInfo& q) { return PickLang(q.zh, q.en, q.ja); }
inline const char* SkillName(const FoodSkillName& f) { return PickLang(f.zh, f.en, f.ja); }

const QuestGroup* Groups(int& count);
const QuestInfo* Quests(int& count);
const QuestInfo* FindQuest(int id);
// 搜任务，按当前界面语言的名字搜：
//   数字      ID 开头是它（668 → 66845、66846…）
//   字母      英文、日文界面：英文名里包含它，不分大小写。中文界面：中文名的拼音：从任意一个字起，按顺序每个字打全拼或拼音开头都行，
//             heilong、hl、hlong、chuanshuo、cszdhl 都能搜到「传说中的黑龙」；多音字几个读音都认
//   其它      名字里包含它（英文界面下中文名、日文名都找）
bool QuestMatches(const QuestInfo& q, const std::string& needle);

const FoodSkillName* FoodSkills(int& count);
const char* FoodSkillNameOf(int id);   // 找不到返回 "?"

} // namespace gamedata
