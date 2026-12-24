#pragma once
// ============================================================================
//  lang.h —— 界面语言（中文 / 英文 / 日文）
//
//  给玩家看的文字在 strings.inc 里，按名字取：T(Str::Restart)；要填内容的用 TF(Str::SetN, 3)。
//  日志和配置文件的注释在代码里直接写中文，用 Tr("…") 换成当前语言（对照表 logtext.inc）；
//  Log 的第一个参数自动会换，不用包。
//  任务名、猫饭技能名自己带三种语言，用 PickLang 挑。语言随时能换，下一帧就生效。
// ============================================================================
#include <atomic>
#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>

enum class Lang { Zh = 0, En = 1, Ja = 2 };

enum class Str {
#define X(id, zh, en, ja) id,
#include "strings.inc"
#undef X
    Count
};

inline std::atomic<int> g_langNow{0};
inline Lang CurLang() { return (Lang)g_langNow.load(std::memory_order_relaxed); }
inline void SetLang(Lang l) { g_langNow = (int)l; }

// 配置文件里的写法。不认识的当中文
inline const char* LangCode(Lang l) { return l == Lang::En ? "en" : l == Lang::Ja ? "ja" : "zh"; }
inline Lang LangFromCode(const std::string& s) { return s == "en" ? Lang::En : s == "ja" ? Lang::Ja : Lang::Zh; }

// 表里三种语言写在一起的（任务名、技能名）：挑当前语言的，那一栏空着就用中文
inline const char* PickLang(const char* zh, const char* en, const char* ja)
{
    const char* s = CurLang() == Lang::En ? en : CurLang() == Lang::Ja ? ja : zh;
    return s && *s ? s : zh;
}

inline const char* TextOf(Str s, Lang l)
{
    static const char* const k[][3] = {
#define X(id, zh, en, ja) {zh, en, ja},
#include "strings.inc"
#undef X
    };
    return k[(std::size_t)s][(int)l];
}

inline const char* T(Str s) { return TextOf(s, CurLang()); }

// 日志、配置文件注释：中文 → 当前语言。表里没有的原样返回
inline const char* Tr(const char* zh)
{
    const Lang l = CurLang();
    if (l == Lang::Zh || !zh) return zh;
    struct Row { const char* en; const char* ja; };
    static const std::unordered_map<std::string_view, Row> k = {
#define X(zh_, en_, ja_) {zh_, {en_, ja_}},
#include "logtext.inc"
#undef X
    };
    const auto it = k.find(zh);
    return it == k.end() ? zh : (l == Lang::En ? it->second.en : it->second.ja);
}

inline std::string ToText(const std::string& s) { return s; }
inline std::string ToText(const char* s) { return s; }
inline std::string ToText(int v) { return std::to_string(v); }

// 把 {0}、{1} 换成内容（内容里碰巧有 {0} 也不会再换一遍）
template <class... A>
std::string TF(Str s, const A&... a)
{
    const std::string v[] = {ToText(a)...};
    std::string out;
    for (const char* p = T(s); *p; ++p) {
        if (p[0] == '{' && p[1] >= '0' && p[1] <= '9' && p[2] == '}' && (std::size_t)(p[1] - '0') < sizeof...(A)) {
            out += v[p[1] - '0'];
            p += 2;
        } else {
            out += *p;
        }
    }
    return out;
}
