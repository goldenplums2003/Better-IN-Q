#define IMGUI_DEFINE_MATH_OPERATORS
#include "ui.h"

#include "gamedata.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "input.h"
#include "lang.h"

#include <windows.h>
#include <xinput.h>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace ui {
namespace {

#ifdef EGG_ICON_INC
#include EGG_ICON_INC   // 预览、测试换成别的图
#else
#include "eggicon.inc"
#endif

// ---------------------------------------------------------------------------
//  配色：怪猎菜单的深褐黑半透明底 + 金色。层次靠字号和亮度，不靠颜色种类。
// ---------------------------------------------------------------------------
const ImU32 kGold     = IM_COL32(226, 194, 122, 255);
const ImU32 kGoldHot  = IM_COL32(238, 211, 148, 255);
const ImU32 kGoldDown = IM_COL32(201, 164, 92, 255);
const ImU32 kInk      = IM_COL32(26, 20, 11, 255);     // 金底上的字
const ImU32 kTitle    = IM_COL32(246, 236, 210, 255);
const ImU32 kText     = IM_COL32(237, 230, 214, 255);
const ImU32 kMuted    = IM_COL32(150, 140, 118, 255);
const ImU32 kFaint    = IM_COL32(111, 102, 86, 255);
const ImU32 kWarn     = IM_COL32(232, 140, 110, 255);
const ImU32 kSoft     = IM_COL32(237, 230, 214, 26);   // 次要按钮底
const ImU32 kSoftHot  = IM_COL32(237, 230, 214, 44);
ImVec4 V(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

float S = 1.0f;
ImFont* fReg = nullptr;
ImFont* fBold = nullptr;
ImFont* fCn[2] = {};   // 中文、英文界面用的正文 / 粗体
ImFont* fJp[2] = {};   // 日文界面用的（汉字按日文字形），第一次切到日文时才加载
float szBody, szSmall, szTitle, szPage, szBtn;

enum Page { kHome, kQuests, kSets, kSetEdit, kFood, kFoodEdit, kSettings };
Page g_page = kHome;
float g_contentH[8] = {};   // 每页上一帧量出来的内容高度（0 = 还没量过）
// 进页后把焦点放到默认项。连续两帧都设：面板刚弹出那一帧 ImGui 自己的「窗口默认焦点」
// 会在帧尾把焦点挪走，第二帧再设一次才稳。
int g_focus = 2;
bool g_focusUsed = false;
int g_editSet = -1;         // 正在编辑的全套（cfg.sets 下标）
int g_editFood = 0;         // 正在编辑的猫饭编号
int g_nameFor = -1;         // 名字框现在装的是哪一份猫饭 / 哪一套的名字（换了就重新填；进编辑页时清掉）
char g_nameBuf[64] = {};
bool g_focusName = false;
std::string g_nameWarn;     // 套装名字不合规（空的、重名）的提示

// 排序：鼠标按住一行上下拖；手柄选中一行按 LB / RB 上下挪；键盘 Ctrl + 上下
//（手柄 X 不能用：ImGui 拿它切菜单层，一按焦点就跑了）
bool g_dragMoved = false;   // 这一下鼠标按住拖过位置：松开时别当成点开
ImVec2 g_panelMin, g_panelMax;   // 面板外框（确认弹窗摆在它正中）
bool g_openDelete = false;       // 测试用：下一帧直接弹出删除确认
bool g_openLang = false;         // 测试用：下一帧直接弹出语言列表
bool g_ps = false;               // 手柄按键按 PlayStation 的叫法显示（设置里选的）
std::vector<ImRect> g_rowRects;   // 测试用：这一帧列表各行的位置
ImRect g_clearRect;              // 测试用：这一帧快捷键格子上的清除按钮（没显示 = 空）
int g_questTarget = -1;     // 给谁选任务：-1 = 全局，>=0 = cfg.sets[i]
char g_search[96] = {};
int g_scrollToSel = 0;      // 还要把选中的任务滚到视野里几帧（新建的列表头一帧还不知道自己多长，滚不过去）
bool g_groupOpen[16] = {};
bool g_questInit = true;      // 刚进「换任务」：只展开当前任务所在的那一组
bool g_sideFocusedLast = false;

Page g_questFrom = kHome;   // 从哪一页进的「换任务」（返回时回那里）
bool g_popupLastFrame = false;   // 上一帧有没有开着的弹窗（下拉选项、删除确认）
// 面板关掉时开着的弹窗不会自己关（ImGui 只在每帧里处理），重开后看不见却挡着鼠标和 B 键
bool g_closePopups = false;
ImGuiID g_sideCurId = 0;    // 侧栏里当前页那一格（十字键从内容区往左就落到它）
int g_sideFocusIdx = -1;    // 这一帧焦点在侧栏第几格（测试用）
double g_eggAt = -1e9;       // 彩蛋：什么时候点的版本号（见 VersionLine）
double g_eggHop = -1e9;      // 彩蛋出来以后又点了一下：跳一跳
ImFontAtlasRectId g_eggIcon = ImFontAtlasRectId_Invalid;   // 作者的图标在图集里的位置（第一次点出来时才放进去）
ImRect g_eggBox;             // 测试用：这一帧彩蛋那行字占的地方
ImRect g_versionRect;       // 测试用：这一帧版本号那行的位置
float g_animHc = 0;         // 内容区高度的动画值（0 = 下一帧直接到位）
float g_frameH = 0;         // 这一帧画出来的外框高度（测试用）

// 按 B / 点返回箭头回到哪一页（主页面返回自己 = 没有上一级）
Page Back(Page p)
{
    switch (p) {
    case kQuests: return g_questFrom;
    case kSetEdit: return kSets;
    case kFoodEdit: return kFood;
    default: return p;
    }
}

// 侧栏上高亮哪一页
Page MainOf(Page p)
{
    switch (p) {
    case kQuests: return g_questFrom == kSetEdit ? kSets : kHome;
    case kSetEdit: return kSets;
    case kFoodEdit: return kFood;
    default: return p;
    }
}


void Go(Page p)
{
    g_page = p;
    g_focus = 2;
    if (p == kQuests) { g_search[0] = 0; g_scrollToSel = 3; g_questInit = true; }
    if (p == kSetEdit || p == kFoodEdit) g_nameFor = -1;   // 名字框重新填
    g_nameWarn.clear();
}

// 编辑页最上面的「名字」一栏。打字时要输入法（能打中文）；; 和 # 不收（配置文件的注释符）
struct NameEdit {
    bool changed = false;     // 这一帧框里的字变了
    bool active = false;      // 还在打字
    bool committed = false;   // 刚打完（回车、点了别处），而且改过
    std::string text;         // 框里的字，去掉首尾空格
};
// 输入法正在打的拼音和候选词，画在名字框正下方（输入法自己的候选窗口在游戏里出不来）
void ImeStrip(const Model& m, ImVec2 fieldMin, ImVec2 fieldMax)
{
    auto width = [](const std::string& s) { return fReg->CalcTextSizeA(szBody, FLT_MAX, 0.0f, s.c_str()).x; };
    const float padX = 12 * S, padY = 8 * S, gap = 18 * S, numGap = 5 * S, lineH = szBody + 6 * S;
    // 和名字框一样宽，候选一行放不下就换行（不伸到面板外面去）
    const float inner = std::max(fieldMax.x - fieldMin.x - padX * 2, 120 * S);
    struct Cell { std::string num; float numW, wordW, x; int row; };
    std::vector<Cell> cells;
    float x = 0, used = 0;
    int row = 0;
    for (std::size_t i = 0; i < m.imeCands.size(); ++i) {
        Cell c{std::to_string(i + 1), 0, 0, 0, 0};
        c.numW = width(c.num);
        c.wordW = width(m.imeCands[i]);
        const float cw = c.numW + numGap + c.wordW;
        if (x > 0 && x + cw > inner) { ++row; x = 0; }
        c.x = x;
        c.row = row;
        x += cw + gap;
        used = std::max(used, c.x + cw);
        cells.push_back(c);
    }
    const float compW = m.imeComp.empty() ? 0 : width(m.imeComp);
    const int lines = (compW > 0 ? 1 : 0) + (cells.empty() ? 0 : row + 1);
    if (!lines) return;
    const float w = std::max(compW, used) + padX * 2, h = lines * lineH + padY * 2 - 6 * S;
    const ImVec2 a(fieldMin.x, fieldMax.y + 6 * S);
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    dl->AddRectFilled(a, ImVec2(a.x + w, a.y + h), IM_COL32(24, 22, 18, 248), 10 * S);
    dl->AddRect(a, ImVec2(a.x + w, a.y + h), IM_COL32(226, 194, 122, 110), 10 * S, 0, 1.0f * S);
    float y = a.y + padY;
    if (compW > 0) {
        dl->AddText(fReg, szBody, ImVec2(a.x + padX, y), kGold, m.imeComp.c_str());
        y += lineH;
    }
    for (std::size_t i = 0; i < cells.size(); ++i) {
        const Cell& c = cells[i];
        const ImVec2 p(a.x + padX + c.x, y + c.row * lineH);
        dl->AddText(fReg, szBody, p, kMuted, c.num.c_str());
        dl->AddText(fReg, szBody, ImVec2(p.x + c.numW + numGap, p.y), (int)i == m.imeSel ? kGold : kText, m.imeCands[i].c_str());
    }
}

NameEdit NameField(Model& m, const char* hint)
{
    NameEdit r;
    const float w = ImGui::GetContentRegionAvail().x;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddText(fReg, szBody, ImVec2(p.x + 14 * S, p.y + 10 * S), kMuted, T(Str::NameLabel));
    ImGui::SetCursorScreenPos(ImVec2(p.x + w * 0.3f, p.y + 4 * S));
    ImGui::SetNextItemWidth(w * 0.7f - 6 * S);
    ImGui::PushFont(fReg, szBody);
    if (g_focusName) { ImGui::SetKeyboardFocusHere(); g_focusName = false; }
    auto noComment = [](ImGuiInputTextCallbackData* d) { return (d->EventChar == ';' || d->EventChar == '#') ? 1 : 0; };
    r.changed = ImGui::InputTextWithHint("##name", hint, g_nameBuf, sizeof(g_nameBuf), ImGuiInputTextFlags_CallbackCharFilter,
                                         noComment);
    r.active = ImGui::IsItemActive();
    r.committed = ImGui::IsItemDeactivatedAfterEdit();
    if (r.active) m.wantIme = true;
    if (r.active) ImeStrip(m, ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    ImGui::PopFont();
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + 46 * S));
    ImGui::Dummy(ImVec2(0, 0));
    const std::string n = g_nameBuf;
    const std::size_t a = n.find_first_not_of(' '), b = n.find_last_not_of(' ');
    r.text = a == std::string::npos ? std::string() : n.substr(a, b - a + 1);
    return r;
}

bool NavVisible() { return GImGui->NavCursorVisible; }

// 刚画完的这个控件拿默认焦点（进页后头两帧）。
// 不用 SetKeyboardFocusHere：它按 Tab 键的逻辑找「下一个可输入的控件」，会跳过按钮，
// 落到后面的滑条上还会把滑条切成输入框。
void FocusDefault()
{
    if (g_focus <= 0) return;
    --g_focus;
    g_focusUsed = true;
    ImGui::SetFocusID(ImGui::GetItemID(), ImGui::GetCurrentWindow());
    ImGui::SetNavCursorVisible(true);
    // ImGui 上下移动时会保持一个横向位置，没有就靠最左。进页时定成默认项的中线：
    // 从通栏的「重开」往下落到正下方中间那个，而不是最左边
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    const float cx = GImGui->LastItemData.NavRect.GetCenter().x - w->DC.CursorStartPos.x;
    w->RootWindowForNav->NavPreferredScoringPosRel[0] = ImVec2(cx, FLT_MAX);
}

void Text(ImFont* f, float size, ImU32 col, const char* s, bool wrap = false)
{
    ImGui::PushFont(f, size);
    ImGui::PushStyleColor(ImGuiCol_Text, V(col));
    if (wrap) ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(s);
    if (wrap) ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

ImVec2 TextSize(ImFont* f, float size, const char* s) { return f->CalcTextSizeA(size, FLT_MAX, 0.0f, s); }

void CenterText(ImDrawList* dl, ImFont* f, float size, ImVec2 center, ImU32 col, const char* s)
{
    const ImVec2 ts = TextSize(f, size, s);
    dl->AddText(f, size, ImVec2(std::floor(center.x - ts.x * 0.5f), std::floor(center.y - ts.y * 0.5f)), col, s);
}

// 不画 ImGui 默认的方形焦点框，自定义控件自己画
void BeginCustom() { ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0, 0, 0, 0)); }
void EndCustom() { ImGui::PopStyleColor(); }
bool Focused() { return ImGui::IsItemFocused() && NavVisible(); }

// ---------------------------------------------------------------------------
//  线条图标（在 c 为中心、半边长 r 的方块里画）
// ---------------------------------------------------------------------------
enum Icon { kIcRefresh, kIcSearch, kIcShield, kIcBowl, kIcFlag, kIcGear, kIcBack, kIcPlus, kIcGlobe, kIcEdit, kIcGrip };

void DrawIcon(ImDrawList* dl, Icon ic, ImVec2 c, float r, ImU32 col)
{
    const float t = std::fmax(1.6f, r * 0.16f);
    auto P = [&](float x, float y) { return ImVec2(c.x + x * r, c.y + y * r); };
    switch (ic) {
    case kIcRefresh: {
        dl->PathArcTo(c, r * 0.72f, -1.25f, 4.15f, 28);
        dl->PathStroke(col, 0, t);
        const ImVec2 tip = ImVec2(c.x + std::cos(-1.25f) * r * 0.72f, c.y + std::sin(-1.25f) * r * 0.72f);
        dl->AddTriangleFilled(ImVec2(tip.x - r * 0.05f, tip.y - r * 0.30f), ImVec2(tip.x + r * 0.33f, tip.y + r * 0.02f),
                              ImVec2(tip.x - r * 0.12f, tip.y + r * 0.26f), col);
        break;
    }
    case kIcSearch:
        dl->AddCircle(P(-0.15f, -0.15f), r * 0.52f, col, 24, t);
        dl->AddLine(P(0.24f, 0.24f), P(0.72f, 0.72f), col, t * 1.2f);
        break;
    case kIcShield: {
        const ImVec2 pts[] = {P(-0.62f, -0.70f), P(0.0f, -0.86f), P(0.62f, -0.70f), P(0.62f, 0.02f),
                              P(0.0f, 0.82f), P(-0.62f, 0.02f)};
        dl->AddPolyline(pts, 6, col, ImDrawFlags_Closed, t);
        break;
    }
    case kIcBowl:
        dl->AddLine(P(-0.80f, -0.05f), P(0.80f, -0.05f), col, t);
        dl->PathArcTo(P(0.0f, -0.05f), r * 0.80f, 0.0f, 3.14159f, 20);
        dl->PathStroke(col, 0, t);
        dl->AddLine(P(-0.30f, 0.84f), P(0.30f, 0.84f), col, t);
        dl->AddLine(P(-0.25f, -0.35f), P(-0.25f, -0.75f), col, t * 0.8f);
        dl->AddLine(P(0.15f, -0.35f), P(0.15f, -0.80f), col, t * 0.8f);
        break;
    case kIcFlag: {
        dl->AddLine(P(-0.55f, -0.80f), P(-0.55f, 0.85f), col, t);
        const ImVec2 pts[] = {P(-0.55f, -0.78f), P(0.65f, -0.50f), P(-0.55f, -0.12f)};
        dl->AddPolyline(pts, 3, col, ImDrawFlags_Closed, t);
        break;
    }
    case kIcGear:
        dl->AddCircle(c, r * 0.48f, col, 24, t);
        dl->AddCircle(c, r * 0.16f, col, 12, t);
        for (int i = 0; i < 8; ++i) {
            const float a = i * 3.14159f / 4.0f;
            dl->AddLine(ImVec2(c.x + std::cos(a) * r * 0.50f, c.y + std::sin(a) * r * 0.50f),
                        ImVec2(c.x + std::cos(a) * r * 0.80f, c.y + std::sin(a) * r * 0.80f), col, t * 1.3f);
        }
        break;
    case kIcBack:
        dl->AddLine(P(0.25f, -0.55f), P(-0.25f, 0.0f), col, t);
        dl->AddLine(P(-0.25f, 0.0f), P(0.25f, 0.55f), col, t);
        break;
    case kIcPlus:
        dl->AddLine(P(-0.6f, 0.0f), P(0.6f, 0.0f), col, t);
        dl->AddLine(P(0.0f, -0.6f), P(0.0f, 0.6f), col, t);
        break;
    case kIcGlobe:
        dl->AddCircle(c, r * 0.82f, col, 28, t);
        dl->AddEllipse(c, ImVec2(r * 0.36f, r * 0.82f), col, 0.0f, 24, t);
        dl->AddLine(P(-0.82f, 0.0f), P(0.82f, 0.0f), col, t);
        break;
    case kIcEdit: {   // 铅笔
        const ImVec2 pts[] = {P(-0.78f, 0.78f), P(-0.64f, 0.20f), P(0.32f, -0.76f), P(0.76f, -0.32f), P(-0.20f, 0.64f)};
        dl->AddPolyline(pts, 5, col, ImDrawFlags_Closed, t);
        dl->AddLine(P(0.06f, -0.50f), P(0.50f, -0.06f), col, t);
        break;
    }
    case kIcGrip:     // 拖动把手：两列三行的点
        for (int i = 0; i < 6; ++i) dl->AddCircleFilled(P(i % 2 ? 0.36f : -0.36f, (i / 2 - 1) * 0.72f), r * 0.17f, col, 12);
        break;
    }
}

// ---------------------------------------------------------------------------
//  控件
// ---------------------------------------------------------------------------
// 胶囊按钮。一页最多一个主按钮（金色实心），其余是淡底金字；删除这类是不带底的淡红字。
enum BtnStyle { kPrimary, kSecondary, kDanger, kDangerSolid };   // kDanger 红字无底，kDangerSolid 红底

bool PillButton(const char* id, const char* label, float w, float h, BtnStyle style, Icon icon = (Icon)-1)
{
    BeginCustom();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    EndCustom();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rr = h * 0.5f;
    if (style == kPrimary) dl->AddRectFilled(a, b, act ? kGoldDown : (hov ? kGoldHot : kGold), rr);
    else if (style == kSecondary) dl->AddRectFilled(a, b, (hov || act) ? kSoftHot : kSoft, rr);
    else if (style == kDangerSolid)
        dl->AddRectFilled(a, b, act ? IM_COL32(186, 80, 60, 255) : (hov ? IM_COL32(226, 112, 90, 255) : IM_COL32(210, 96, 74, 255)), rr);
    else if (hov || act) dl->AddRectFilled(a, b, IM_COL32(232, 140, 110, 22), rr);
    if (Focused()) dl->AddRect(a - ImVec2(4, 4) * S, b + ImVec2(4, 4) * S, kGold, rr + 4 * S, 0, 2.0f * S);
    const float fs = style == kPrimary ? szBtn : szBody;
    ImFont* font = style == kDanger ? fReg : fBold;
    const ImVec2 ts = TextSize(font, fs, label);
    const float iconW = (int)icon >= 0 ? fs * 1.15f : 0.0f;
    const float x0 = (a.x + b.x - ts.x - iconW) * 0.5f;
    const float cy = (a.y + b.y) * 0.5f;
    const ImU32 col = style == kPrimary ? kInk : style == kDanger ? kWarn : style == kDangerSolid ? IM_COL32(255, 247, 238, 255) : kGold;
    if ((int)icon >= 0) DrawIcon(dl, icon, ImVec2(x0 + fs * 0.42f, cy), fs * 0.48f, col);
    dl->AddText(font, fs, ImVec2(std::floor(x0 + iconW), std::floor(cy - ts.y * 0.5f)), col, label);
    return pressed;
}

// 一排芯片单选（猫饭的档位）：手柄左右移动、A 选中，比拖滑条顺手
bool SegRow(const char* id, const char* label, int* v, int count, const char* const* labels, bool takeFocus)
{
    ImGui::PushID(id);
    const float w = ImGui::GetContentRegionAvail().x;
    const float rowH = 48 * S, h = 36 * S, gap = 6 * S;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddText(fReg, szBody, ImVec2(p.x + 14 * S, p.y + (rowH - szBody) * 0.5f), kMuted, label);
    const float x0 = p.x + w * 0.30f;
    const float segW = (w * 0.70f - 6 * S - gap * (count - 1)) / count;
    bool changed = false;
    for (int i = 0; i < count; ++i) {
        ImGui::SetCursorScreenPos(ImVec2(x0 + i * (segW + gap), p.y + (rowH - h) * 0.5f));
        ImGui::PushID(i);
        BeginCustom();
        if (ImGui::InvisibleButton("##seg", ImVec2(segW, h), ImGuiButtonFlags_EnableNav)) { *v = i; changed = true; }
        EndCustom();
        if (takeFocus && i == *v) FocusDefault();
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        const bool on = i == *v, hov = ImGui::IsItemHovered();
        dl->AddRectFilled(a, b, on ? kGold : (hov ? kSoftHot : kSoft), h * 0.5f);
        if (Focused()) dl->AddRect(a - ImVec2(3, 3) * S, b + ImVec2(3, 3) * S, kGold, h * 0.5f + 3 * S, 0, 2.0f * S);
        CenterText(dl, on ? fBold : fReg, szSmall, ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f), on ? kInk : kText, labels[i]);
        ImGui::PopID();
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + rowH));
    ImGui::Dummy(ImVec2(0, 0));
    ImGui::PopID();
    return changed;
}

// 圆形图标按钮 + 下方短标签（主页那一排）
bool RoundButton(const char* id, Icon icon, const char* label, float colW)
{
    const float d = 54 * S;
    const float h = d + 10 * S + szSmall + 4 * S;
    BeginCustom();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(colW, h), ImGuiButtonFlags_EnableNav);
    EndCustom();
    const ImVec2 a = ImGui::GetItemRectMin();
    const ImVec2 c(a.x + colW * 0.5f, a.y + d * 0.5f);
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddCircleFilled(c, d * 0.5f, (hov || act) ? kSoftHot : kSoft, 40);
    if (Focused()) dl->AddCircle(c, d * 0.5f + 4 * S, kGold, 40, 2.0f * S);
    DrawIcon(dl, icon, c, d * 0.26f, kGold);
    CenterText(dl, fReg, szSmall, ImVec2(c.x, a.y + d + 10 * S + szSmall * 0.5f), Focused() ? kText : kMuted, label);
    return pressed;
}

// 整行可点的列表项：左边主文字，右边次要文字
bool Row(const char* id, const char* left, const char* right, bool selected, float h = 0)
{
    if (h <= 0) h = 46 * S;
    ImGui::PushID(id);
    const bool pressed = ImGui::Selectable("##row", selected, ImGuiSelectableFlags_None, ImVec2(0, h));
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float rightW = 0;
    if (right && *right) {
        const ImVec2 ts = TextSize(fReg, szSmall, right);
        rightW = ts.x + 16 * S;
        dl->AddText(fReg, szSmall, ImVec2(b.x - 14 * S - ts.x, std::floor(a.y + (h - ts.y) * 0.5f)), kMuted, right);
    }
    dl->PushClipRect(a, ImVec2(b.x - rightW - 8 * S, b.y), true);
    float x = a.x + 14 * S;
    if (selected) {
        dl->AddCircleFilled(ImVec2(x + 3 * S, (a.y + b.y) * 0.5f), 3.5f * S, kGold);
        x += 14 * S;
    }
    const ImVec2 ts = TextSize(fReg, szBody, left);
    dl->AddText(fReg, szBody, ImVec2(x, std::floor(a.y + (h - ts.y) * 0.5f)), selected ? kGold : kText, left);
    dl->PopClipRect();
    ImGui::PopID();
    return pressed;
}

// 正在用手柄移动焦点（不是键盘、鼠标）
bool PadNav() { return NavVisible() && GImGui->NavInputSource == ImGuiInputSource_Gamepad; }

// 套装 / 猫饭列表的一行：名字，下面小字概要，行尾拖动把手（手柄选中时换成上下挪的两个键）。
// radio = 行首画单选圈，点一下就换成它；否则只在正在用的那行前面点个金点
bool ListRow(const char* id, const char* title, const char* sub, bool selected, bool radio, bool grip, float w)
{
    const float h = 60 * S;
    BeginCustom();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    EndCustom();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const float cy = (a.y + b.y) * 0.5f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (selected) dl->AddRectFilled(a, b, IM_COL32(226, 194, 122, 30), 12 * S);
    if (ImGui::IsItemHovered() || Focused()) dl->AddRectFilled(a, b, IM_COL32(237, 230, 214, 12), 12 * S);
    if (Focused()) dl->AddRect(a, b, kGold, 12 * S, 0, 1.5f * S);
    float x = a.x + 14 * S;
    if (radio) {
        const ImVec2 c(x + 9 * S, cy);
        dl->AddCircle(c, 9 * S, selected ? kGold : kMuted, 24, 1.8f * S);
        if (selected) dl->AddCircleFilled(c, 5 * S, kGold, 20);
        x += 32 * S;
    } else {
        if (selected) dl->AddCircleFilled(ImVec2(x + 3 * S, cy), 3.5f * S, kGold);
        x += 16 * S;
    }
    const float gripW = grip ? 42 * S : 8 * S;
    if (grip && ImGui::IsItemFocused() && PadNav()) {
        const float fs = szSmall * 0.84f, kx = b.x - 40 * S, r = 4 * S;
        for (int k = 0; k < 2; ++k) {
            const float y = cy + (k ? 10 : -10) * S, d = k ? r : -r;
            const std::string key = PadComboText(k ? XINPUT_GAMEPAD_RIGHT_SHOULDER : XINPUT_GAMEPAD_LEFT_SHOULDER, g_ps);
            dl->AddText(fBold, fs, ImVec2(std::floor(kx), std::floor(y - fs * 0.62f)), kGold, key.c_str());
            const float tx = b.x - 13 * S;
            dl->AddTriangleFilled(ImVec2(tx - r, y - d * 0.6f), ImVec2(tx + r, y - d * 0.6f), ImVec2(tx, y + d * 0.8f), kGold);
        }
    } else if (grip) {
        DrawIcon(dl, kIcGrip, ImVec2(b.x - 20 * S, cy), 9 * S, ImGui::IsItemHovered() || ImGui::IsItemActive() ? kGold : kMuted);
    }
    dl->PushClipRect(a, ImVec2(b.x - gripW, b.y), true);
    dl->AddText(fReg, szBody, ImVec2(x, std::floor(cy - szBody * 1.18f)), selected ? kGold : kText, title);
    dl->AddText(fReg, szSmall, ImVec2(x, std::floor(cy + 4 * S)), kMuted, sub);
    dl->PopClipRect();
    return pressed;
}

// 只有图标的小按钮（列表行右边的「编辑」）
bool IconButton(const char* id, Icon icon, float w, float h)
{
    BeginCustom();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    EndCustom();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax(), c((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
    const float r = std::fmin(w, h) * 0.5f - 2 * S;
    const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddCircleFilled(c, r, hot ? kSoftHot : kSoft, 32);
    if (Focused()) dl->AddCircle(c, r + 3 * S, kGold, 36, 2.0f * S);
    DrawIcon(dl, icon, c, r * 0.46f, kGold);
    return pressed;
}

// 开关行：左边文字（下面可带一行小字说明），右边开关
bool ToggleRow(const char* id, const char* label, const char* note, bool* v)
{
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = (note && *note) ? 58 * S : 46 * S;
    BeginCustom();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    EndCustom();
    if (pressed) *v = !*v;
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (ImGui::IsItemHovered() || Focused()) dl->AddRectFilled(a, b, IM_COL32(237, 230, 214, 12), 12 * S);
    if (Focused()) dl->AddRect(a, b, kGold, 12 * S, 0, 1.5f * S);
    const float ty = (note && *note) ? a.y + 8 * S : a.y + (h - szBody) * 0.5f;
    dl->AddText(fReg, szBody, ImVec2(a.x + 14 * S, ty), kText, label);
    if (note && *note) dl->AddText(fReg, szSmall, ImVec2(a.x + 14 * S, ty + szBody + 4 * S), kMuted, note);
    const float sw = 46 * S, sh = 26 * S;
    const ImVec2 sa(b.x - 14 * S - sw, (a.y + b.y - sh) * 0.5f);
    dl->AddRectFilled(sa, sa + ImVec2(sw, sh), *v ? kGold : IM_COL32(237, 230, 214, 46), sh * 0.5f);
    const float kx = *v ? sa.x + sw - sh * 0.5f : sa.x + sh * 0.5f;
    dl->AddCircleFilled(ImVec2(kx, sa.y + sh * 0.5f), sh * 0.5f - 3 * S, *v ? kInk : kText, 24);
    return pressed;
}

// 单选行
bool RadioRow(const char* id, const char* label, const char* note, bool on)
{
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = (note && *note) ? 58 * S : 46 * S;
    BeginCustom();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    EndCustom();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (ImGui::IsItemHovered() || Focused()) dl->AddRectFilled(a, b, IM_COL32(237, 230, 214, 12), 12 * S);
    if (Focused()) dl->AddRect(a, b, kGold, 12 * S, 0, 1.5f * S);
    const ImVec2 c(a.x + 24 * S, (a.y + b.y) * 0.5f);
    dl->AddCircle(c, 9 * S, on ? kGold : kMuted, 24, 1.8f * S);
    if (on) dl->AddCircleFilled(c, 5 * S, kGold, 20);
    const float tx = a.x + 44 * S;
    const float ty = (note && *note) ? a.y + 8 * S : a.y + (h - szBody) * 0.5f;
    dl->AddText(fReg, szBody, ImVec2(tx, ty), on ? kTitle : kText, label);
    if (note && *note) dl->AddText(fReg, szSmall, ImVec2(tx, ty + szBody + 4 * S), kMuted, note);
    return pressed;
}

// 「名称 …… 值 ›」的行，按下打开选择弹窗
bool ValueRow(const char* id, const char* label, const char* value)
{
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = 46 * S;
    BeginCustom();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    EndCustom();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (ImGui::IsItemHovered() || Focused()) dl->AddRectFilled(a, b, IM_COL32(237, 230, 214, 12), 12 * S);
    if (Focused()) dl->AddRect(a, b, kGold, 12 * S, 0, 1.5f * S);
    dl->AddText(fReg, szBody, ImVec2(a.x + 14 * S, a.y + (h - szBody) * 0.5f), kMuted, label);
    const ImVec2 ts = TextSize(fReg, szBody, value);
    dl->AddText(fReg, szBody, ImVec2(b.x - 34 * S - ts.x, a.y + (h - szBody) * 0.5f), kText, value);
    DrawIcon(dl, kIcBack, ImVec2(b.x - 18 * S, (a.y + b.y) * 0.5f), -7 * S, kMuted);   // r<0 = 镜像成 ›
    return pressed;
}

// 页标题。子页带返回箭头：箭头加标题整块可以用鼠标点（手柄用 B，所以不进十字键导航）
void PageHeader(const char* title, const char* sub, bool back)
{
    if (back) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec2 ts = TextSize(fBold, szPage, title);
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
        BeginCustom();
        if (ImGui::InvisibleButton("##back", ImVec2(ts.x + 34 * S, ts.y))) Go(Back(g_page));
        EndCustom();
        ImGui::PopItemFlag();
        const bool hov = ImGui::IsItemHovered();
        DrawIcon(dl, kIcBack, ImVec2(p.x + 6 * S, p.y + ts.y * 0.5f), 9 * S, hov ? kGold : kMuted);
        dl->AddText(fBold, szPage, ImVec2(p.x + 24 * S, p.y), hov ? kGold : kTitle, title);
    } else {
        Text(fBold, szPage, kTitle, title);
    }
    if (sub && *sub) Text(fReg, szSmall, kMuted, sub);
    ImGui::Dummy(ImVec2(0, 10 * S));
}

// 选择弹窗：返回选中的下标（没选返回 -1）。head = 最上面一行小标题（选的是谁的）
int PickPopup(const char* id, const std::vector<std::string>& items, int current, float minW = 320, const char* head = nullptr)
{
    int picked = -1;
    ImGui::SetNextWindowSizeConstraints(ImVec2(minW * S, 0), ImVec2(420 * S, 460 * S));
    if (ImGui::BeginPopup(id)) {
        if (head) {
            ImGui::Dummy(ImVec2(0, 6 * S));
            ImGui::Indent(10 * S);
            Text(fReg, szSmall, kMuted, head);
            ImGui::Unindent(10 * S);
        }
        for (int i = 0; i < (int)items.size(); ++i) {
            ImGui::PushID(i);
            if (Row("it", items[i].c_str(), nullptr, i == current, 40 * S)) { picked = i; ImGui::CloseCurrentPopup(); }
            if (i == current && ImGui::IsWindowAppearing()) {   // 打开时焦点停在现在选中的那一项
                ImGui::SetFocusID(ImGui::GetItemID(), ImGui::GetCurrentWindow());
                ImGui::SetItemDefaultFocus();   // 弹窗刚出现时 ImGui 自己还会挑一次默认项（第一项），也换成它
                ImGui::SetScrollHereY(0.4f);
            }
            ImGui::PopID();
        }
        ImGui::EndPopup();
    }
    return picked;
}

// 界面语言：设置页标题右边的小按钮，点开选。地球图标 + 语言自己的写法，看不懂现在这种语言的人也找得到
void LangButton(Model& m)
{
    static const std::vector<std::string> names = {"中文", "English", "日本語"};
    const int cur = (int)CurLang();
    const ImVec2 back = ImGui::GetCursorScreenPos();
    const ImVec2 ts = TextSize(fReg, szBody, names[cur].c_str());
    const float h = 36 * S, icon = 8 * S, padX = 14 * S, gap = 8 * S;
    const float w = padX * 2 + icon * 2 + gap + ts.x;
    const float x1 = back.x + ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorScreenPos(ImVec2(std::floor(x1 - w), std::floor(back.y + (szPage - h) * 0.5f)));
    BeginCustom();
    const bool pressed = ImGui::InvisibleButton("##lang", ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    EndCustom();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, ImGui::IsItemHovered() || ImGui::IsPopupOpen("pick_lang") ? kSoftHot : kSoft, h * 0.5f);
    if (Focused()) dl->AddRect(a - ImVec2(3, 3) * S, b + ImVec2(3, 3) * S, kGold, h * 0.5f + 3 * S, 0, 2.0f * S);
    DrawIcon(dl, kIcGlobe, ImVec2(a.x + padX + icon, (a.y + b.y) * 0.5f), icon, kGold);
    dl->AddText(fReg, szBody, ImVec2(a.x + padX + icon * 2 + gap, std::floor((a.y + b.y - ts.y) * 0.5f)), kText, names[cur].c_str());
    if (pressed || g_openLang) { g_openLang = false; ImGui::OpenPopup("pick_lang"); }
    ImGui::SetNextWindowPos(ImVec2(b.x, b.y + 6 * S), ImGuiCond_Always, ImVec2(1.0f, 0.0f));   // 贴着按钮右下角往下展开
    const int p = PickPopup("pick_lang", names, cur, 170);
    if (p >= 0 && p != cur) {
        SetLang((Lang)p);
        m.cfg->language = LangCode((Lang)p);
        m.reqSave = true;
    }
    ImGui::SetCursorScreenPos(back);
}

std::string QuestLabel(int id, const char* zeroText)
{
    if (id == 0) return zeroText;
    if (id == kQuestNone) return T(Str::InPlace);
    const QuestInfo* q = gamedata::FindQuest(id);
    return q ? gamedata::QuestName(*q) : TF(Str::QuestN, id);
}

std::string FoodSummary(const FoodPreset& f)
{
    const char* const lv[] = {T(Str::None), T(Str::Small), T(Str::Medium), T(Str::Large)};
    std::string s = TF(Str::SumBase, f.hp * 10, f.stamina * 25);
    if (f.attack > 0 && f.attack <= 3) s += TF(Str::SumAttack, lv[f.attack]);
    if (f.defense > 0 && f.defense <= 3) s += TF(Str::SumDefense, lv[f.defense]);
    if (f.elemRes > 0 && f.elemRes <= 3) s += TF(Str::SumRes, lv[f.elemRes]);
    return s;
}

std::string SetSummary(const Config& c, const LoadoutSet& s)
{
    std::string r;
    auto add = [&](const std::string& t) { if (!r.empty()) r += " · "; r += t; };
    if (!s.equip.empty()) add(TF(Str::SumEquip, s.equip));
    if (!s.item.empty()) add(TF(Str::SumItem, s.item));
    if (s.food) add(c.FoodName(s.food));
    if (s.quest == kQuestNone) add(T(Str::InPlace));
    return r.empty() ? T(Str::EmptySet) : r;
}

// 手柄按键显示成什么：按设置里选的叫法（Xbox / PlayStation）
std::string PadText(unsigned mask) { return PadComboText(mask, g_ps); }

// 快捷键里的一组（不带 |）显示成什么：手柄的按上面的叫法，键盘的照原样
std::string AltText(const std::string& alt)
{
    const Hotkey h = ParseHotkey(alt);
    if (h.alts.size() != 1 || !h.alts[0].IsPad() || !h.alts[0].keys.empty()) return alt;
    const Combo& k = h.alts[0];
    return PadText(k.pad | (k.lt ? kPadLT : 0u) | (k.rt ? kPadRT : 0u));
}

std::string HotkeyText(const std::string& spec)
{
    std::string r;
    for (std::size_t p = 0; p <= spec.size();) {
        const std::size_t bar = std::min(spec.find('|', p), spec.size());
        std::string alt = spec.substr(p, bar - p);
        p = bar + 1;
        alt.erase(std::remove(alt.begin(), alt.end(), ' '), alt.end());
        if (alt.empty()) continue;
        if (!r.empty()) r += T(Str::Or);
        for (char ch : AltText(alt)) {
            if (ch == '+') r += " + ";
            else r += ch;
        }
    }
    return r;
}

// ---------------------------------------------------------------------------
//  各页
// ---------------------------------------------------------------------------
int ActiveSetIndex(const Config& c)
{
    for (int i = 0; i < (int)c.sets.size(); ++i) if (c.sets[i].name == c.activeSet) return i;
    return -1;
}

// 选某一套装的猫饭（主页「换猫饭」和套装编辑页共用）。先 OpenPopup("pick_fd")
void PickSetFood(Model& m, LoadoutSet& s, const char* head = nullptr)
{
    const Config& c = *m.cfg;
    std::vector<std::string> foods = {T(Str::NoChange), c.FoodName(kFoodCurrent)};
    std::vector<int> ids = {0, kFoodCurrent};
    int cur = s.food == kFoodCurrent ? 1 : 0;
    for (int id : c.FoodIds()) {
        foods.push_back(c.FoodName(id));
        ids.push_back(id);
        if (id == s.food) cur = (int)foods.size() - 1;
    }
    const int p = PickPopup("pick_fd", foods, cur, 320, head);
    if (p >= 0) { s.food = ids[p]; m.reqSave = true; }
}

void PageHome(Model& m)
{
    Config& c = *m.cfg;
    const float w = ImGui::GetContentRegionAvail().x;
    const int setIdx = ActiveSetIndex(c);
    LoadoutSet* const set = setIdx >= 0 ? &c.sets[setIdx] : nullptr;
    const int quest = c.EffectiveQuest();
    const bool inPlace = quest == kQuestNone;   // 任务选「原地换装」：重开键 = 原地套用

    ImGui::Dummy(ImVec2(0, 4 * S));
    Text(fReg, szSmall, kMuted, T(Str::CurrentQuest));
    ImGui::Dummy(ImVec2(0, 2 * S));
    Text(fBold, szTitle, kTitle, inPlace ? T(Str::NoneInPlace) : QuestLabel(quest, T(Str::LastQuest)).c_str(), true);
    // 副标题：重开时会套用什么（套装、道具套装、猫饭）
    std::string sub;
    auto add = [&](const std::string& t) { sub += (sub.empty() ? "" : " · ") + t; };
    if (set) add(TF(Str::SubSet, set->name));
    if (set && !set->item.empty()) add(TF(Str::SubItem, set->item));
    const int food = c.EffectiveFood();
    if (food) add(c.FoodName(food));
    if (!sub.empty()) Text(fReg, szSmall, kMuted, sub.c_str(), true);
    ImGui::Dummy(ImVec2(0, 24 * S));

    if (!m.ready) {
        Text(fReg, szSmall, kWarn, T(Str::NotReady), true);
        ImGui::Dummy(ImVec2(0, 6 * S));
    }
    if (PillButton("##restart", inPlace ? T(Str::InPlace) : T(Str::Restart), w, 58 * S, kPrimary, kIcRefresh)) {
        m.reqRestart = true;
        m.reqClose = true;
    }
    FocusDefault();
    if (!c.hkRestart.empty()) {
        const std::string hk = HotkeyText(c.hkRestart);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        CenterText(ImGui::GetWindowDrawList(), fReg, szSmall, ImVec2(p.x + w * 0.5f, p.y + szSmall * 0.8f), kFaint, hk.c_str());
        ImGui::Dummy(ImVec2(0, szSmall * 1.6f));
    }
    ImGui::Dummy(ImVec2(0, 18 * S));

    const float col = w / 3.0f;
    if (RoundButton("##q", kIcSearch, T(Str::ChangeQuest), col)) {
        // 套装里指定了任务的话，重开进的是套装的任务 —— 那就直接改套装里的
        g_questTarget = (set && set->quest) ? setIdx : -1;
        g_questFrom = kHome;
        Go(kQuests);
    }
    ImGui::SameLine(0, 0);
    if (RoundButton("##s", kIcShield, T(Str::ChangeSet), col)) Go(kSets);
    ImGui::SameLine(0, 0);
    if (RoundButton("##f", kIcBowl, T(Str::ChangeFood), col)) {
        // 和「换任务」一样：套装里带了猫饭的话，重开吃的是套装的，直接换套装里的
        if (set && set->food) ImGui::OpenPopup("pick_fd");
        else Go(kFood);
    }
    if (set) {   // 贴着按钮往下展开、右边对齐，不伸到面板外面；太长就往上让，不出屏幕
        const ImVec2 b = ImGui::GetItemRectMax();
        const float est = std::fmin(460 * S, (float)(c.foods.size() + 2) * 46 * S + 40 * S);
        ImGui::SetNextWindowPos(ImVec2(b.x, std::fmin(b.y + 4 * S, ImGui::GetIO().DisplaySize.y - est - 8 * S)), ImGuiCond_Always,
                                ImVec2(1.0f, 0.0f));
        PickSetFood(m, *set, TF(Str::QuestOfSet, set->name).c_str());
    }
}

// 可展开的分组行：左边箭头，右边这一组的任务数
bool GroupRow(const char* id, const char* label, int count, bool open)
{
    const float h = 44 * S;
    ImGui::PushID(id);
    const bool pressed = ImGui::Selectable("##grp", false, ImGuiSelectableFlags_None, ImVec2(0, h));
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 c(a.x + 18 * S, (a.y + b.y) * 0.5f);
    const float r = 5 * S, t = 1.8f * S;
    if (open) {   // ⌄
        dl->AddLine(ImVec2(c.x - r, c.y - r * 0.5f), ImVec2(c.x, c.y + r * 0.5f), kGold, t);
        dl->AddLine(ImVec2(c.x, c.y + r * 0.5f), ImVec2(c.x + r, c.y - r * 0.5f), kGold, t);
    } else {      // ›
        dl->AddLine(ImVec2(c.x - r * 0.5f, c.y - r), ImVec2(c.x + r * 0.5f, c.y), kMuted, t);
        dl->AddLine(ImVec2(c.x + r * 0.5f, c.y), ImVec2(c.x - r * 0.5f, c.y + r), kMuted, t);
    }
    const ImVec2 ts = TextSize(fBold, szBody, label);
    dl->AddText(fBold, szBody, ImVec2(a.x + 36 * S, std::floor(a.y + (h - ts.y) * 0.5f)), open ? kTitle : kText, label);
    char n[16];
    std::snprintf(n, sizeof(n), "%d", count);
    const ImVec2 ns = TextSize(fReg, szSmall, n);
    dl->AddText(fReg, szSmall, ImVec2(b.x - 14 * S - ns.x, std::floor(a.y + (h - ns.y) * 0.5f)), kFaint, n);
    ImGui::PopID();
    return pressed;
}

void PageQuests(Model& m)
{
    Config& c = *m.cfg;
    const bool forSet = g_questTarget >= 0 && g_questTarget < (int)c.sets.size();
    int& target = forSet ? c.sets[g_questTarget].quest : c.questId;
    PageHeader(T(Str::ChangeQuest), forSet ? TF(Str::QuestOfSet, c.sets[g_questTarget].name).c_str() : nullptr, true);

    ImGui::SetNextItemWidth(-1);
    ImGui::PushFont(fReg, szBody);
    ImGui::InputTextWithHint("##search", T(Str::SearchHint), g_search, sizeof(g_search));
    // 搜索框也挂输入法（能打中文搜任务名）。中文界面下，正在打、还没选词的拼音直接参与搜索：不切英文也照样按拼音筛
    const bool searchActive = ImGui::IsItemActive();
    if (searchActive) {
        m.wantIme = true;
        ImeStrip(m, ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    }
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 4 * S));

    const float listH = ImGui::GetContentRegionAvail().y;
    ImGui::BeginChild("##qlist", ImVec2(0, listH), ImGuiChildFlags_NavFlattened);
    auto pick = [&](int id) { target = id; m.reqSave = true; Go(Back(kQuests)); };

    int gn = 0, qn = 0;
    const QuestGroup* groups = gamedata::Groups(gn);
    const QuestInfo* qs = gamedata::Quests(qn);
    if (gn > 16) gn = 16;
    if (g_questInit) {
        g_questInit = false;
        for (bool& o : g_groupOpen) o = false;
        if (const QuestInfo* tq = gamedata::FindQuest(target))
            if (tq->group >= 0 && tq->group < gn) g_groupOpen[tq->group] = true;
    }

    const std::string needle = std::string(g_search) + (searchActive && CurLang() == Lang::Zh ? m.imeComp : std::string());
    const bool searching = !needle.empty();
    // 0：全局的是「当前任务」（重开刚打完 / 正在打的那个），套装的是「跟随全局」（不单独指定，选过别的也能改回来）。
    // 全局和套装都能选「原地换装」：按重开键不重开，原地套用装备、道具、猫饭。搜索时这两行和搜的字无关，不列
    const bool zeroRow = !searching;
    const bool noneRow = !searching;
    if (zeroRow) {
        if (Row("q0", forSet ? T(Str::FollowGlobal) : T(Str::CurrentQuest), nullptr, target == 0)) pick(0);
        if (target == 0) FocusDefault();
        if (target == 0 && g_scrollToSel > 0) { ImGui::SetScrollHereY(0.3f); --g_scrollToSel; }
    }
    if (noneRow) {
        if (Row("qn", T(Str::InPlace), nullptr, target == kQuestNone)) pick(kQuestNone);
        if (target == kQuestNone) FocusDefault();
        if (target == kQuestNone && g_scrollToSel > 0) { ImGui::SetScrollHereY(0.3f); --g_scrollToSel; }
    }
    // 没有选中的就把焦点放在第一组上
    const bool hasSel = gamedata::FindQuest(target) || (zeroRow && target == 0) || (noneRow && target == kQuestNone);

    // 先按组归好（搜索时只留匹配的），再画：每帧只做一遍字符串比较
    std::vector<int> byGroup[16];
    for (int i = 0; i < qn; ++i)
        if (qs[i].group >= 0 && qs[i].group < gn && gamedata::QuestMatches(qs[i], needle)) byGroup[qs[i].group].push_back(i);

    for (int gi = 0; gi < gn; ++gi) {
        if (byGroup[gi].empty()) continue;
        const bool open = searching || g_groupOpen[gi];
        char gid[8];
        std::snprintf(gid, sizeof(gid), "g%d", gi);
        ImGui::Dummy(ImVec2(0, 2 * S));
        if (GroupRow(gid, gamedata::GroupName(groups[gi]), (int)byGroup[gi].size(), open) && !searching) g_groupOpen[gi] = !g_groupOpen[gi];
        if (!hasSel && gi == 0) FocusDefault();
        if (!open) continue;
        ImGui::Indent(10 * S);
        for (int i : byGroup[gi]) {
            const QuestInfo& q = qs[i];
            char idbuf[16];
            std::snprintf(idbuf, sizeof(idbuf), "%d", q.id);
            const bool sel = (q.id == target);
            if (Row(idbuf, gamedata::QuestName(q), idbuf, sel, 42 * S)) pick(q.id);
            if (sel) FocusDefault();
            if (sel && g_scrollToSel > 0) { ImGui::SetScrollHereY(0.3f); --g_scrollToSel; }
        }
        ImGui::Unindent(10 * S);
    }
    if (searching && std::all_of(byGroup, byGroup + gn, [](const std::vector<int>& v) { return v.empty(); }))
        Text(fReg, szSmall, kMuted, T(Str::NotFound));
    ImGui::EndChild();
}

// 列表里能挪位置的一行（刚画完 Row 之后调）。i = 现在的位置，n = 总共几行。
// 要挪就把目标位置写进 moveTo（画完整个列表再挪）。返回「点开」：拖过位置后松开的那一下不算
bool ReorderRow(bool pressed, int i, int n, int& moveTo)
{
    if (i == 0) g_rowRects.clear();
    g_rowRects.push_back(ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()));
    // 鼠标：按住往上 / 往下拖出这一行，就和上 / 下一行换位置（这一行的 ID 跟着内容走，换完还按着它）
    //（要越过行间的空隙才算：换完之后鼠标正好落在这一行上，不会又换回去）
    const float my = ImGui::GetIO().MousePos.y, gapY = ImGui::GetStyle().ItemSpacing.y;
    const int dir = my < ImGui::GetItemRectMin().y - gapY ? -1 : my > ImGui::GetItemRectMax().y + gapY ? 1 : 0;
    if (dir && ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
        const int to = i + dir;
        if (to >= 0 && to < n) {
            moveTo = to;
            ImGui::ResetMouseDragDelta(ImGuiMouseButton_Left);
            g_dragMoved = true;
        }
    }
    if (pressed && g_dragMoved) { g_dragMoved = false; pressed = false; }
    // 手柄 LB / RB、键盘 Ctrl + 上下：选中的这一行挪一格（ID 跟着内容走，焦点留在它身上）
    if (ImGui::IsItemFocused()) {
        const bool ctrl = ImGui::GetIO().KeyCtrl;
        int to = -1;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1) || (ctrl && ImGui::IsKeyPressed(ImGuiKey_UpArrow))) to = i - 1;
        else if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1) || (ctrl && ImGui::IsKeyPressed(ImGuiKey_DownArrow))) to = i + 1;
        if (to != -1) {
            if (ctrl) ImGui::NavMoveRequestCancel();   // Ctrl + 上下是挪这一行，不是挪焦点
            if (to >= 0 && to < n) moveTo = to;
        }
    }
    return pressed;
}

// 编辑页底部的「删除」：先弹框确认，确认了返回 true
// 垃圾桶图标：盖子、提手、桶身、两道竖纹
void DrawTrash(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
{
    const float t = 1.8f * S;
    dl->AddLine(ImVec2(c.x - r * 0.8f, c.y - r * 0.55f), ImVec2(c.x + r * 0.8f, c.y - r * 0.55f), col, t);
    dl->AddRect(ImVec2(c.x - r * 0.28f, c.y - r * 0.85f), ImVec2(c.x + r * 0.28f, c.y - r * 0.55f), col, 1.5f * S, 0, t);
    dl->AddRect(ImVec2(c.x - r * 0.58f, c.y - r * 0.38f), ImVec2(c.x + r * 0.58f, c.y + r * 0.85f), col, 3 * S,
                ImDrawFlags_RoundCornersBottom, t);
    dl->AddLine(ImVec2(c.x - r * 0.2f, c.y - r * 0.12f), ImVec2(c.x - r * 0.2f, c.y + r * 0.58f), col, t);
    dl->AddLine(ImVec2(c.x + r * 0.2f, c.y - r * 0.12f), ImVec2(c.x + r * 0.2f, c.y + r * 0.58f), col, t);
}

// 一行居中的字
void CenterLine(ImFont* f, float size, ImU32 col, const char* s)
{
    const float cw = ImGui::GetContentRegionAvail().x;
    const ImVec2 ts = TextSize(f, size, s);
    if (ts.x > cw) { Text(f, size, col, s, true); return; }   // 太长：换行，靠左
    const ImVec2 q = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddText(f, size, ImVec2(std::floor(q.x + (cw - ts.x) * 0.5f), q.y), col, s);
    ImGui::Dummy(ImVec2(cw, ts.y));
}

// 编辑页底部的「删除」：先弹一张确认卡片（盖在面板正中，背后压暗）。
// 焦点默认在「取消」上，免得手柄连按 A 误删；B / Esc 也是取消。确认删除返回 true
bool DeleteButton(const std::string& what)
{
    if (PillButton("##del", T(Str::Delete), ImGui::GetContentRegionAvail().x, 46 * S, kDanger) || g_openDelete) {
        g_openDelete = false;
        ImGui::OpenPopup("confirm_del");
    }
    bool yes = false;
    ImGui::SetNextWindowPos(ImVec2((g_panelMin.x + g_panelMax.x) * 0.5f, (g_panelMin.y + g_panelMax.y) * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(372 * S, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(26 * S, 26 * S));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 20 * S);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.0f * S);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.125f, 0.105f, 0.08f, 0.98f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.89f, 0.76f, 0.48f, 0.25f));
    const bool open = ImGui::BeginPopupModal("confirm_del", nullptr,
                                             ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
    if (open) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float cw = ImGui::GetContentRegionAvail().x;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float ir = 24 * S;
        const ImVec2 ic(p.x + cw * 0.5f, p.y + ir);
        dl->AddCircleFilled(ic, ir, IM_COL32(232, 140, 110, 36));
        DrawTrash(dl, ic, 12 * S, kWarn);
        ImGui::Dummy(ImVec2(cw, ir * 2 + 16 * S));
        CenterLine(fBold, szBody * 1.15f, kTitle, TF(Str::DeleteWhat, what).c_str());
        ImGui::Dummy(ImVec2(0, 6 * S));
        CenterLine(fReg, szSmall, kMuted, T(Str::DeleteNote));
        ImGui::Dummy(ImVec2(0, 22 * S));
        const float gap = 12 * S, bw = std::floor((cw - gap) * 0.5f), bh = 44 * S;
        const bool cancel = PillButton("##no", T(Str::Cancel), bw, bh, kSecondary);
        // 焦点放在「取消」上，并且显示焦点框：ImGui 在焦点框藏着时不认手柄 A
        //（用鼠标点的「删除」再拿手柄按 A，不显示的话就没反应）
        if (ImGui::IsWindowAppearing()) {
            ImGui::SetFocusID(ImGui::GetItemID(), ImGui::GetCurrentWindow());
            ImGui::SetNavCursorVisible(true);
        }
        ImGui::SameLine(0, gap);
        if (PillButton("##yes", T(Str::Delete), bw, bh, kDangerSolid)) {
            yes = true;
            ImGui::CloseCurrentPopup();
        }
        if (cancel || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    return yes;
}

// 套装列表：点某一套就换成它，右边的铅笔进编辑页
void PageSets(Model& m)
{
    Config& c = *m.cfg;
    const int activeIdx = ActiveSetIndex(c);
    PageHeader(T(Str::SetsTitle), nullptr, false);
    int from = -1, to = -1, open = -1;
    const int n = (int)c.sets.size();
    const float editW = 44 * S, gap = 10 * S;
    for (int i = 0; i < n; ++i) {
        ImGui::PushID(c.sets[i].name.c_str());   // ID 跟着套装走：挪了位置焦点、拖动都还在它身上
        const bool pressed = ListRow("set", c.sets[i].name.c_str(), SetSummary(c, c.sets[i]).c_str(), i == activeIdx, true, n > 1,
                                     ImGui::GetContentRegionAvail().x - editW - gap);
        int moveTo = -1;
        if (ReorderRow(pressed, i, n, moveTo) && i != activeIdx) { c.activeSet = c.sets[i].name; m.reqSave = true; }
        if (moveTo >= 0) { from = i; to = moveTo; }
        if (i == (activeIdx >= 0 ? activeIdx : 0)) FocusDefault();
        ImGui::SameLine(0, gap);
        if (IconButton("##edit", kIcEdit, editW, 60 * S)) open = i;
        ImGui::PopID();
    }
    if (from >= 0) {
        std::swap(c.sets[from], c.sets[to]);
        m.reqSave = true;
    }
    if (open >= 0) {
        g_editSet = open;
        Go(kSetEdit);
    }
    ImGui::Dummy(ImVec2(0, 8 * S));
    const bool newSet = PillButton("##newset", T(Str::NewSet), ImGui::GetContentRegionAvail().x, 46 * S, kSecondary, kIcPlus);
    if (c.sets.empty()) FocusDefault();
    if (newSet) {
        int n = (int)c.sets.size() + 1;
        std::string name;
        do { name = TF(Str::SetN, n++); } while (c.FindSet(name));
        LoadoutSet s;
        s.name = name;
        c.sets.push_back(s);
        g_editSet = (int)c.sets.size() - 1;
        m.reqSave = true;
        Go(kSetEdit);
    }
}

void PageSetEdit(Model& m)
{
    Config& c = *m.cfg;
    if (g_editSet < 0 || g_editSet >= (int)c.sets.size()) { Go(kSets); return; }
    LoadoutSet& s = c.sets[g_editSet];
    const bool active = s.name == c.activeSet;
    PageHeader(s.name.c_str(), nullptr, true);

    // 名字：套装是按名字认的（重开时套用哪一套、配置文件里的分节），不能空、不能和别的套装重名。
    // 打完（回车、点别处）才改名；不合规的不改，框下面说明原因，框里退回原来的名字
    if (g_nameFor != g_editSet) {
        g_nameFor = g_editSet;
        std::snprintf(g_nameBuf, sizeof(g_nameBuf), "%s", s.name.c_str());
    }
    {
        const NameEdit e = NameField(m, T(Str::SetNameHint));
        auto problem = [&](const std::string& n) -> std::string {
            if (n.empty()) return T(Str::NameEmpty);
            if (n != s.name && c.FindSet(n)) return TF(Str::NameTaken, n);
            return std::string();
        };
        if (e.changed) g_nameWarn = problem(e.text);
        if (e.committed && problem(e.text).empty() && e.text != s.name) {
            if (c.activeSet == s.name) c.activeSet = e.text;   // 重开时套用的就是这套：跟着改
            s.name = e.text;
            m.reqSave = true;
        }
        // 不打字了：框里是实际的名字（不合规没改成的退回去）。提示留着说明为什么没改，再打字或离开这页才收
        if (!e.active && s.name != g_nameBuf) std::snprintf(g_nameBuf, sizeof(g_nameBuf), "%s", s.name.c_str());
        if (!g_nameWarn.empty()) {
            Text(fReg, szSmall, kWarn, g_nameWarn.c_str());
            ImGui::Dummy(ImVec2(0, 4 * S));
        }
    }

    // 装备。游戏里没起名字的套装：显示「装备套装 n」，存编号（存显示的字就再也认不出来了）
    auto isNum = [](const std::string& v) { return !v.empty() && v.find_first_not_of("0123456789") == std::string::npos; };
    // 游戏里的名字和存的名字是不是同一个（存的读配置时去掉了首尾空格；套用时也这样认，见 inq.cpp 的 SameName）
    auto sameName = [](std::string a, const std::string& b) {
        while (!a.empty() && (a.back() == ' ' || a.back() == '\t')) a.pop_back();
        std::size_t i = 0;
        while (i < a.size() && (a[i] == ' ' || a[i] == '\t')) ++i;
        return !b.empty() && a.compare(i, std::string::npos, b) == 0;
    };
    // 游戏里有同名的套装：存名字的话只认得第一个，选中的是哪个就存哪个的编号
    auto dup = [](const std::vector<LoadoutName>& v, const std::string& n) {
        int k = 0;
        for (const auto& x : v) k += x.name == n;
        return k > 1;
    };
    // 存的是编号：显示游戏里那一格的名字（没起名字的显示「xx套装 n」）
    auto shown = [&](const std::string& v, const std::vector<LoadoutName>& names, Str unnamed) -> std::string {
        if (v.empty()) return T(Str::NoChange);
        if (!isNum(v)) return v;
        for (const auto& x : names)
            if (std::to_string(x.number) == v && !x.name.empty()) return x.name;
        return TF(unnamed, v);
    };
    std::vector<std::string> equips = {T(Str::NoChange)};
    int curE = 0;
    for (const auto& e : m.equipNames) {
        equips.push_back(e.name.empty() ? TF(Str::EquipN, e.number) : e.name);
        if (!curE && (isNum(s.equip) ? std::to_string(e.number) == s.equip : sameName(e.name, s.equip)))
            curE = (int)equips.size() - 1;
    }
    const std::string eqShown = shown(s.equip, m.equipNames, Str::EquipN);
    if (ValueRow("##eq", T(Str::Equip), eqShown.c_str())) ImGui::OpenPopup("pick_eq");
    FocusDefault();
    int p = PickPopup("pick_eq", equips, curE);
    if (p >= 0) {
        const LoadoutName* e = p == 0 ? nullptr : &m.equipNames[p - 1];
        // 没起名字、或者名字全是数字（会被当成编号）的：存编号
        s.equip = !e ? std::string()
                     : ((e->name.empty() || isNum(e->name) || dup(m.equipNames, e->name)) ? std::to_string(e->number) : e->name);
        m.reqSave = true;
    }

    // 道具：选中时存名字（玩家在游戏里排过序也认得）。没起名字的、和别的同名的存显示编号
    std::vector<std::string> items = {T(Str::NoChange)};
    int curI = 0;
    for (const auto& it : m.itemNames) {
        items.push_back(std::to_string(it.number) + "  " + (it.name.empty() ? TF(Str::ItemN, it.number) : it.name));
        if (!curI && (isNum(s.item) ? std::to_string(it.number) == s.item : sameName(it.name, s.item)))
            curI = (int)items.size() - 1;
    }
    const std::string itShown = shown(s.item, m.itemNames, Str::ItemN);
    if (ValueRow("##it", T(Str::Item), itShown.c_str())) ImGui::OpenPopup("pick_it");
    p = PickPopup("pick_it", items, curI);
    if (p >= 0) {
        const LoadoutName* it = p == 0 ? nullptr : &m.itemNames[p - 1];
        s.item = !it ? std::string()
                     : ((it->name.empty() || isNum(it->name) || dup(m.itemNames, it->name)) ? std::to_string(it->number) : it->name);
        m.reqSave = true;
    }

    if (ToggleRow("##lr", T(Str::LinkRadial), nullptr, &s.linkRadial)) m.reqSave = true;

    if (ValueRow("##fd", T(Str::Food), s.food ? c.FoodName(s.food).c_str() : T(Str::NoChange))) ImGui::OpenPopup("pick_fd");
    PickSetFood(m, s);

    if (ValueRow("##qs", T(Str::Quest), QuestLabel(s.quest, T(Str::FollowGlobal)).c_str())) {
        g_questTarget = g_editSet;
        g_questFrom = kSetEdit;
        Go(kQuests);
    }

    // 「保存」「应用」固定在页面底部，见 EditFooter。
    // 原地换上：设成这套，并且马上原地换装（不管任务选的什么），关面板
    ImGui::Dummy(ImVec2(0, 4 * S));
    if (PillButton("##now", T(Str::ApplyNow), ImGui::GetContentRegionAvail().x, 46 * S, kSecondary)) {
        c.activeSet = s.name;
        m.reqSave = true;
        m.reqApplySet = s.name;
        m.reqClose = true;
    }
    if (DeleteButton(s.name)) {
        if (active) c.activeSet.clear();
        c.sets.erase(c.sets.begin() + g_editSet);
        g_editSet = -1;
        m.reqSave = true;
        Go(kSets);
    }
}

// 猫饭列表：点某一份进编辑页，在那里按「应用」就每次进任务都吃它
void PageFood(Model& m)
{
    Config& c = *m.cfg;
    const int cur = c.food;              // 「应用」的那份，和套装里的无关
    const bool has = c.foods.count(cur) > 0;
    PageHeader(T(Str::FoodTitle), nullptr, false);
    std::vector<int> ids = c.FoodIds();
    int from = -1, to = -1, open = 0;
    const int n = (int)ids.size();
    for (int i = 0; i < n; ++i) {
        const int id = ids[i];
        ImGui::PushID(id);
        const bool pressed = ListRow("food", c.FoodName(id).c_str(), FoodSummary(c.foods.at(id)).c_str(), id == cur, false, n > 1,
                                     ImGui::GetContentRegionAvail().x);
        int moveTo = -1;
        if (ReorderRow(pressed, i, n, moveTo)) open = id;
        if (moveTo >= 0) { from = i; to = moveTo; }
        if (has ? id == cur : i == 0) FocusDefault();
        ImGui::PopID();
    }
    if (from >= 0) {
        std::swap(ids[from], ids[to]);
        c.foodOrder = ids;
        m.reqSave = true;
    }
    if (open) {
        g_editFood = open;
        Go(kFoodEdit);
    }
    ImGui::Dummy(ImVec2(0, 8 * S));
    const bool newFood = PillButton("##newfood", T(Str::NewFood), ImGui::GetContentRegionAvail().x, 46 * S, kSecondary, kIcPlus);
    if (c.foods.empty()) FocusDefault();
    if (newFood) {
        int n = 1;
        while (c.foods.count(n)) ++n;
        c.foods[n] = FoodPreset();
        g_editFood = n;
        m.reqSave = true;
        Go(kFoodEdit);
    }
}

void PageFoodEdit(Model& m)
{
    Config& c = *m.cfg;
    auto it = c.foods.find(g_editFood);
    if (it == c.foods.end()) { Go(kFood); return; }
    FoodPreset& f = it->second;
    const std::string title = c.FoodName(g_editFood);
    PageHeader(title.c_str(), nullptr, true);

    // 名字：空着就叫「猫饭 编号」。这一格打字时输入法照常能用（别处面板会把输入法摘掉）
    if (g_nameFor != g_editFood) {
        g_nameFor = g_editFood;
        std::snprintf(g_nameBuf, sizeof(g_nameBuf), "%s", f.name.c_str());
    }
    {
        // 猫饭按编号认，名字随打随改；空着就叫「猫饭 编号」
        const NameEdit e = NameField(m, TF(Str::FoodN, g_editFood).c_str());
        if (e.changed) {
            f.name = e.text;
            m.reqSave = true;
        }
    }

    static const char* hp[] = {"+0", "+10", "+20", "+30", "+40", "+50"};
    static const char* st[] = {"+0", "+25", "+50"};
    const char* const lv[] = {T(Str::None), T(Str::Small), T(Str::Medium), T(Str::Large)};
    if (SegRow("hp", T(Str::Health), &f.hp, 6, hp, true)) m.reqSave = true;
    if (SegRow("st", T(Str::Stamina), &f.stamina, 3, st, false)) m.reqSave = true;
    if (SegRow("at", T(Str::Attack), &f.attack, 4, lv, false)) m.reqSave = true;
    if (SegRow("df", T(Str::Defense), &f.defense, 4, lv, false)) m.reqSave = true;
    if (SegRow("er", T(Str::ElemRes), &f.elemRes, 4, lv, false)) m.reqSave = true;

    int sn = 0;
    const FoodSkillName* skills = gamedata::FoodSkills(sn);
    std::vector<std::string> names;
    for (int i = 0; i < sn; ++i) names.push_back(gamedata::SkillName(skills[i]));
    for (int k = 0; k < 3; ++k) {
        char id[16], pid[16];
        std::snprintf(id, sizeof(id), "##sk%d", k);
        std::snprintf(pid, sizeof(pid), "pick_sk%d", k);
        int cur = 0;
        for (int i = 0; i < sn; ++i) if (skills[i].id == f.skill[k]) cur = i;
        if (ValueRow(id, TF(Str::SkillN, k + 1).c_str(), gamedata::FoodSkillNameOf(f.skill[k]))) ImGui::OpenPopup(pid);
        const int p = PickPopup(pid, names, cur);
        if (p >= 0) { f.skill[k] = skills[p].id; m.reqSave = true; }
    }

    // 「保存」「应用」固定在页面底部，见 EditFooter
    ImGui::Dummy(ImVec2(0, 4 * S));
    if (DeleteButton(title)) {
        if (c.food == g_editFood) c.food = 0;
        for (auto& s : c.sets) if (s.food == g_editFood) s.food = 0;
        c.foods.erase(it);
        m.reqSave = true;
        Go(kFood);
    }
}

// 套装、猫饭编辑页底部固定的一排，不跟着内容滚。保存 = 回列表（内容随改随存）；
// 应用 = 重开时用这套 / 每次进任务都吃这份（不动套装里的），再按一次取消
float FooterH(Page p) { return p == kSetEdit || p == kFoodEdit ? (12 + 50 + 6) * S : 0.0f; }

void EditFooter(Model& m, float w)
{
    Config& c = *m.cfg;
    const bool set = g_page == kSetEdit;
    if (set ? (g_editSet < 0 || g_editSet >= (int)c.sets.size()) : !c.foods.count(g_editFood)) return;
    const bool active = set ? c.sets[g_editSet].name == c.activeSet : c.food == g_editFood;
    const float gap = 12 * S, bw = std::floor((w - gap) * 0.5f);
    const bool save = PillButton("##save", T(Str::Save), bw, 50 * S, kSecondary);
    ImGui::SameLine(0, gap);
    const bool apply = PillButton("##apply", active ? T(Str::Unapply) : T(Str::Apply), bw, 50 * S, active ? kSecondary : kPrimary);
    if (!save && !apply) return;
    if (apply && set) c.activeSet = active ? std::string() : c.sets[g_editSet].name;
    if (apply && !set) { c.food = active ? 0 : g_editFood; m.reqEat = !active; }
    m.reqSave = true;
    Go(Back(g_page));
}

// ---------------------------------------------------------------------------
//  快捷键：选中一格按 A（或点一下）开始录，按下想用的键、全部松开就记住
// ---------------------------------------------------------------------------
struct Capture {
    std::string* spec = nullptr;   // 录完写进哪个快捷键（nullptr = 没在录）
    bool pad = false;              // 录手柄那一组还是键盘那一组
    bool required = false;         // 不能清空（打开面板：清空了就再也打不开）
    bool armed = false;            // 开始录之前按着的键（比如刚按下去的 A）都松开了
    unsigned padAcc = 0;           // 这一轮按过的键，全松开时认这一组
    std::vector<int> keyAcc;
    unsigned prevPad = 0;
    double lastInput = 0;          // 太久没动静就取消
    ImRect rect;                   // 正在录的那一格（点别处 = 取消）
};
Capture g_cap;
std::string g_capWhy;              // 刚才那组为什么不能用（录的过程中显示）

void EndCapture()
{
    g_cap = Capture();
    g_capWhy.clear();
}

// 快捷键写法拆成手柄那组和键盘那组（面板上各显示第一组）。ini 里手写的更多组放进 rest，写回时原样带上
void SplitSpec(const std::string& spec, std::string& pad, std::string& key, std::string* rest = nullptr)
{
    pad.clear();
    key.clear();
    if (rest) rest->clear();
    for (std::size_t p = 0; p <= spec.size();) {
        std::size_t bar = spec.find('|', p);
        if (bar == std::string::npos) bar = spec.size();
        std::string alt = spec.substr(p, bar - p);
        p = bar + 1;
        alt.erase(std::remove(alt.begin(), alt.end(), ' '), alt.end());
        const Hotkey h = ParseHotkey(alt);
        if (h.alts.size() != 1) continue;
        std::string& to = h.alts[0].keys.empty() ? pad : key;
        if (to.empty()) to = alt;
        else if (rest) *rest += (rest->empty() ? "" : " | ") + alt;
    }
}

std::string JoinSpec(const std::string& pad, const std::string& key, const std::string& rest = std::string())
{
    std::string out;
    for (const std::string* s : {&pad, &key, &rest})
        if (!s->empty()) out += (out.empty() ? "" : " | ") + *s;
    return out;
}

// 把录到的（或清空的）一组写回快捷键
void SetCapturedPart(Model& m, const std::string& combo)
{
    std::string pad, key, rest;
    SplitSpec(*g_cap.spec, pad, key, &rest);
    (g_cap.pad ? pad : key) = combo;
    const std::string next = JoinSpec(pad, key, rest);
    if (next.empty() && g_cap.required) {   // 最后一个也清掉，就再也打不开面板了：不让清，接着录
        g_capWhy = T(Str::HkPanelNeedsOne);
        g_cap.padAcc = 0;
        g_cap.keyAcc.clear();
        return;
    }
    *g_cap.spec = next;
    m.reqSave = true;
    EndCapture();
}

// 每帧调一次：录键的状态机。单按手柄 X 或键盘 Delete / Backspace 再松开 = 清除这一格
//（手柄单键、单按 Delete 本来就不能当快捷键，不会和录键冲突）
void UpdateCapture(Model& m)
{
    if (!g_cap.spec) return;
    const double now = ImGui::GetTime();
    const bool padB = (m.padHeld & XINPUT_GAMEPAD_B) && !(g_cap.prevPad & XINPUT_GAMEPAD_B);
    g_cap.prevPad = m.padHeld;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || now - g_cap.lastInput > 8.0 ||
        (ImGui::IsMouseClicked(0) && !g_cap.rect.Contains(ImGui::GetIO().MousePos)) ||
        (!g_cap.pad && padB)) {   // 录键盘时按手柄 B = 取消（录手柄时 B 本身可以是组合里的键）
        EndCapture();
        return;
    }
    if (g_cap.pad && g_cap.armed &&
        (ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false))) {
        SetCapturedPart(m, std::string());   // 录手柄时键盘不参与，Delete 直接就是清除
        return;
    }
    const bool held = g_cap.pad ? m.padHeld != 0 : !m.keysHeld.empty();
    if (!g_cap.armed) {
        if (!held) { g_cap.armed = true; g_cap.lastInput = now; }
        return;
    }
    if (held) {
        g_cap.lastInput = now;
        if (g_cap.pad) g_cap.padAcc |= m.padHeld;
        else
            for (int vk : m.keysHeld)
                if (std::find(g_cap.keyAcc.begin(), g_cap.keyAcc.end(), vk) == g_cap.keyAcc.end()) g_cap.keyAcc.push_back(vk);
        return;
    }
    if (!g_cap.padAcc && g_cap.keyAcc.empty()) return;   // 还没按
    const bool clear = g_cap.pad ? g_cap.padAcc == XINPUT_GAMEPAD_X
                                 : std::all_of(g_cap.keyAcc.begin(), g_cap.keyAcc.end(),
                                               [](int vk) { return vk == VK_DELETE || vk == VK_BACK; });
    if (clear) { SetCapturedPart(m, std::string()); return; }
    std::string why;
    const std::string combo = g_cap.pad ? PadComboSpec(g_cap.padAcc, why) : KeyComboSpec(g_cap.keyAcc, why);
    g_cap.padAcc = 0;
    g_cap.keyAcc.clear();
    if (combo.empty()) { g_capWhy = why; return; }      // 不能用：说明原因，接着录
    SetCapturedPart(m, combo);
}

constexpr float kHkLabelW = 0.30f;   // 快捷键行左边标签占的宽度比例

// 一格：某个快捷键的手柄组或键盘组。按 A / 点一下开始录（录的时候再点一下取消）
void HotkeyChip(const char* id, std::string& spec, bool pad, float w, float h, Model& m, bool required)
{
    std::string padPart, keyPart, rest;
    SplitSpec(spec, padPart, keyPart, &rest);
    const std::string cur = pad ? padPart : keyPart;
    BeginCustom();
    ImGui::SetNextItemAllowOverlap();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    EndCustom();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const bool focused = Focused(), hov = ImGui::IsItemHovered();
    bool mine = g_cap.spec == &spec && g_cap.pad == pad;
    // 清除按钮：选中或鼠标指着的那一格，右上角挂一个垃圾桶，手柄 / 键盘选中时前面带上对应的键。
    // 打开面板的最后一个键不能清，就不画
    const std::string cleared = pad ? JoinSpec(std::string(), keyPart, rest) : JoinSpec(padPart, std::string(), rest);
    const bool canClear = !cur.empty() && !g_cap.spec && !(required && cleared.empty());
    const std::string clearKey = !focused ? std::string() : PadNav() ? PadText(XINPUT_GAMEPAD_X) : std::string("Del");
    const float cfs = szSmall * 0.84f, cr = 7 * S;
    const float ch = 22 * S, ckw = clearKey.empty() ? 0 : TextSize(fBold, cfs, clearKey.c_str()).x + 5 * S;
    const float cw = ckw + cr * 2 + 12 * S;
    const ImRect cb(b.x - cw + 4 * S, a.y - ch * 0.5f, b.x + 4 * S, a.y + ch * 0.5f);
    //（按着它的时候窗口不算「指着」，要带上这个标志，不然一按下去按钮就没了）
    const bool onClear = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImGui::IsMouseHoveringRect(cb.Min, cb.Max);
    const bool clearShown = canClear && (focused || hov || onClear);
    if (pressed) {
        if (mine) EndCapture();
        else if (!g_cap.spec) {
            EndCapture();
            g_cap.spec = &spec;
            g_cap.pad = pad;
            g_cap.required = required;
            g_cap.lastInput = ImGui::GetTime();
        }
        mine = g_cap.spec == &spec && g_cap.pad == pad;
    }
    if (mine) g_cap.rect = ImRect(a, b);
    bool clear = focused && (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft, false) || ImGui::IsKeyPressed(ImGuiKey_Delete, false) ||
                             ImGui::IsKeyPressed(ImGuiKey_Backspace, false));

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rr = 12 * S;
    std::string text;
    ImU32 col = kText;
    if (mine) {
        const float t = 0.5f + 0.5f * std::sin((float)ImGui::GetTime() * 6.0f);
        dl->AddRectFilled(a, b, IM_COL32(226, 194, 122, (int)(22 + 28 * t)), rr);
        dl->AddRect(a, b, kGold, rr, 0, 2.0f * S);
        if (g_cap.armed) {
            std::vector<int> keys = g_cap.keyAcc;
            for (int vk : m.keysHeld) if (std::find(keys.begin(), keys.end(), vk) == keys.end()) keys.push_back(vk);
            text = pad ? PadText(g_cap.padAcc | m.padHeld) : KeyComboText(keys);
        }
        if (text.empty()) text = g_cap.armed ? T(Str::HkPress) : T(Str::HkRelease);
        col = kGold;
    } else {
        dl->AddRectFilled(a, b, hov ? kSoftHot : kSoft, rr);
        if (focused) dl->AddRect(a - ImVec2(3, 3) * S, b + ImVec2(3, 3) * S, kGold, rr + 3 * S, 0, 2.0f * S);
        text = cur.empty() ? T(Str::HkUnset) : AltText(cur);
        col = cur.empty() ? kFaint : kText;
    }
    float fs = szBody;
    if (TextSize(fReg, fs, text.c_str()).x > w - 16 * S) fs = szSmall;   // 长组合缩小字号
    dl->PushClipRect(a, b, true);
    CenterText(dl, fReg, fs, ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f), col, text.c_str());
    dl->PopClipRect();

    if (clearShown) {
        g_clearRect = cb;
        ImGui::SetCursorScreenPos(cb.Min);
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);   // 手柄直接按 X，不用把焦点移过来
        ImGui::PushID(id);
        clear |= ImGui::InvisibleButton("##clear", cb.GetSize());
        ImGui::PopID();
        ImGui::PopItemFlag();
        const bool hot = ImGui::IsItemHovered();
        dl->AddRectFilled(cb.Min, cb.Max, hot ? IM_COL32(110, 62, 48, 255) : IM_COL32(66, 44, 36, 255), ch * 0.5f);
        dl->AddRect(cb.Min, cb.Max, IM_COL32(232, 140, 110, hot ? 255 : 150), ch * 0.5f, 0, 1.0f * S);
        const float cy = (cb.Min.y + cb.Max.y) * 0.5f;
        if (ckw > 0) dl->AddText(fBold, cfs, ImVec2(std::floor(cb.Min.x + 6 * S), std::floor(cy - cfs * 0.62f)), kWarn, clearKey.c_str());
        DrawTrash(dl, ImVec2(cb.Max.x - 6 * S - cr, cy), cr, kWarn);
    }
    if (clear && canClear) { spec = cleared; m.reqSave = true; }
}

void HotkeyRow(const char* id, const char* label, std::string& spec, Model& m, bool required = false)
{
    const float w = ImGui::GetContentRegionAvail().x;
    const float rowH = 50 * S, h = 38 * S, gap = 8 * S;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddText(fReg, szBody, ImVec2(p.x + 14 * S, p.y + (rowH - szBody) * 0.5f), kMuted, label);
    const float x0 = p.x + w * kHkLabelW;
    const float cw = (w * (1.0f - kHkLabelW) - 6 * S - gap) * 0.5f;
    ImGui::PushID(id);
    ImGui::SetCursorScreenPos(ImVec2(x0, p.y + (rowH - h) * 0.5f));
    HotkeyChip("##pad", spec, true, cw, h, m, required);
    ImGui::SetCursorScreenPos(ImVec2(x0 + cw + gap, p.y + (rowH - h) * 0.5f));
    HotkeyChip("##key", spec, false, cw, h, m, required);
    ImGui::PopID();
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + rowH));
    ImGui::Dummy(ImVec2(0, 0));
}

// 两列的列名（手柄 / 键盘），和 HotkeyRow 的两格对齐
void HotkeyHeader()
{
    const float w = ImGui::GetContentRegionAvail().x, gap = 8 * S;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float x0 = p.x + w * kHkLabelW;
    const float cw = (w * (1.0f - kHkLabelW) - 6 * S - gap) * 0.5f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    CenterText(dl, fReg, szSmall, ImVec2(x0 + cw * 0.5f, p.y + szSmall * 0.6f), kFaint, T(Str::Gamepad));
    CenterText(dl, fReg, szSmall, ImVec2(x0 + cw + gap + cw * 0.5f, p.y + szSmall * 0.6f), kFaint, T(Str::Keyboard));
    ImGui::Dummy(ImVec2(0, szSmall * 1.3f));
}

#include "pixelfont.inc"

// 一句话要用的字和总宽（格）。字宽各不相同，字距一格
std::vector<const PixelGlyph*> PixelText(const char* s, int& width)
{
    std::vector<const PixelGlyph*> out;
    width = -1;
    while (*s) {
        const PixelGlyph* hit = nullptr;
        for (const PixelGlyph& g : kPixelFont)
            if (std::strncmp(s, g.ch, std::strlen(g.ch)) == 0) { hit = &g; break; }
        if (!hit) { ++s; continue; }
        out.push_back(hit);
        width += (int)std::strcspn(hit->rows, "/") + 1;
        s += std::strlen(hit->ch);
    }
    return out;
}

// 作者的图标，按面积平均缩到 w×h 放进 ImGui 的图集，之后一比一贴出来
bool EggIcon(int w, int h, ImFontAtlasRect& r)
{
    ImFontAtlas* at = ImGui::GetIO().Fonts;
    if (at->GetCustomRect(g_eggIcon, &r)) return true;
    if (!at->TexData || at->TexData->Format != ImTextureFormat_RGBA32) return false;
    g_eggIcon = at->AddCustomRect(w, h, &r);
    if (g_eggIcon == ImFontAtlasRectId_Invalid) return false;
    at->TexPixelsUseColors = true;
    std::vector<ImU32> src(kEggW * kEggH, 0);
    for (unsigned run : kEggRun)
        for (unsigned i = 0; i < ((run >> 8) & 255); ++i) src[(run >> 24) * kEggW + ((run >> 16) & 255) + i] = kEggPal[run & 255];
    const float kx = (float)kEggW / w, ky = (float)kEggH / h;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const float x0 = x * kx, x1 = x0 + kx, y0 = y * ky, y1 = y0 + ky;
            float c[3] = {}, a = 0;                              // 透明的格子不参与配色，边缘才不会发黑
            for (int v = (int)y0; v < kEggH && v < y1; ++v)
                for (int u = (int)x0; u < kEggW && u < x1; ++u) {
                    const ImU32 p = src[v * kEggW + u];
                    if (!p) continue;
                    const float cover = (std::fmin(x1, u + 1.0f) - std::fmax(x0, (float)u)) * (std::fmin(y1, v + 1.0f) - std::fmax(y0, (float)v));
                    for (int k = 0; k < 3; ++k) c[k] += ((p >> (k * 8)) & 255) * cover;
                    a += cover;
                }
            unsigned char* d = static_cast<unsigned char*>(at->TexData->GetPixelsAt(r.x + x, r.y + y));
            for (int k = 0; k < 3; ++k) d[k] = a > 0 ? (unsigned char)std::fmin(255.0f, c[k] / a + 0.5f) : 0;
            d[3] = (unsigned char)(std::fmin(1.0f, a / (kx * ky)) * 255 + 0.5f);
        }
    return true;
}

// 名字和版本号。用鼠标点一下，作者的图标（像素画）从下面的按钮后面跳出来，旁边像控制台一样敲出一行字，几秒后都自己收走。
// 字和爱心按大像素的格子画，动作一步一步地跳。只画图：不响、不开网页、不记账；手柄不经过这里，十字键的走法不变
constexpr double kEggJump = 0.5, kEggTalk = 0.95, kEggChar = 0.05, kEggStay = 4.8, kEggErase = 0.3, kEggSink = 0.25, kEggHop = 0.35;

void VersionLine(const std::string& version)
{
    const std::string s = "Better-IN-Q " + version;
    const ImVec2 p = ImGui::GetCursorScreenPos(), ts = TextSize(fReg, szSmall, s.c_str());
    g_versionRect = ImRect(p.x, p.y, p.x + ts.x, p.y + ts.y);
    const ImVec2 grow(4 * S, 4 * S);
    const bool hot = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(g_versionRect.Min - grow, g_versionRect.Max + grow);
    Text(fReg, szSmall, hot ? kMuted : kFaint, s.c_str());
    ImGui::Dummy(ImVec2(0, 4 * S));

    int tw = 0;
    const std::string say = std::string("> ") + T(Str::EggFollow), who = "goldenplums";
    const auto text = PixelText(say.c_str(), tw);
    const double now = ImGui::GetTime();
    double t = now - g_eggAt;
    if (hot && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        const double said = kEggTalk + kEggChar * (double)text.size();
        if (t > kEggJump && t < kEggStay) { g_eggHop = now; g_eggAt = now - std::fmin(t, said); }   // 已经在了：跳一下，多待一会儿
        else if (t < 0 || t >= kEggStay + kEggSink) g_eggAt = now;
        t = now - g_eggAt;
    }
    if (t < 0 || t >= kEggStay + kEggSink) return;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float u = std::fmax(1.0f, std::floor(2 * S + 0.01f));   // 一格几个像素（爱心、间距）
    const int h = (int)std::lround(54 * S), w = (int)std::lround(h * (float)kEggW / kEggH);   // 图标大小
    const float m = std::fmax(1.0f, std::floor(2.3f * S + 0.01f));   // 图标每次动几个像素
    ImFontAtlasRect icon;
    if (!EggIcon(w, h, icon)) return;
    const ImVec2 cur = ImGui::GetCursorScreenPos();              // 下面那个按钮的左上角
    const ImVec2 ground(std::floor(cur.x + ImGui::GetContentRegionAvail().x - 8 * S - w - m), std::floor(cur.y));
    // 从 o 起第 (x, y) 格画 w×h 格
    auto Cell = [&](ImVec2 o, int x, int y, int cw, int ch, ImU32 col) {
        dl->AddRectFilled(ImVec2(o.x + x * u, o.y + y * u), ImVec2(o.x + (x + cw) * u, o.y + (y + ch) * u), col);
    };

    // 图标离地几步（负的 = 藏在按钮后面，一步是 m 个像素）。时间按 1/20 秒一跳，动作才有老游戏的顿挫
    const double step = std::floor(t * 20) / 20, hopT = std::floor((now - g_eggHop) * 20) / 20;
    const float deep = std::ceil(h / m);
    float lift = 0;
    bool squash = false;
    int side = 0;
    if (t < kEggJump) {   // 抛物线：从地下跳出来，最高离地 3 步，再落到地上
        const float x = (float)(step / kEggJump), b = 2 * deep + 12, q = (b + std::sqrt(b * b - 4 * deep * deep)) * 0.5f;
        lift = -deep + (q + deep) * x - q * x * x;
    } else if (t >= kEggStay) {
        const float x = (float)((step - kEggStay) / kEggSink);
        lift = -deep * x * x;
    } else if (hopT >= 0 && hopT < kEggHop) {
        const float x = (float)(hopT / kEggHop);
        lift = 14 * x * (1 - x);
    } else {              // 小碎步：蹲一下、挪一步，左右来回
        static const signed char kSide[] = {0, 0, -1, -1, 0, 0, 1, 1};
        const int beat = (int)(std::fmin(t - kEggJump, now - g_eggHop - kEggHop) / 0.22);
        squash = beat % 2 == 0;
        side = kSide[beat % 8];
    }
    const ImVec2 io(ground.x + side * m, ground.y - h - std::round(lift) * m);
    // 贴图标的第 y0～y1 行，往下挪 down
    auto Rows = [&](float y0, float y1, float down) {
        const float ty = (icon.uv1.y - icon.uv0.y) / h;
        dl->AddImage(ImGui::GetIO().Fonts->TexRef, ImVec2(io.x, io.y + y0 + down), ImVec2(io.x + w, io.y + y1 + down),
                     ImVec2(icon.uv0.x, icon.uv0.y + y0 * ty), ImVec2(icon.uv1.x, icon.uv0.y + y1 * ty));
    };
    ImGui::PushClipRect(ImVec2(io.x, ground.y - h * 2), ImVec2(io.x + w, ground.y), true);   // 按钮上沿以下的看不见
    float from = 0;
    if (squash)                                                  // 蹲下：下半身分散着抽掉 m 行，上面的往下挪
        for (int i = 0; i < (int)m; ++i) {
            const float cut = std::floor(h * (0.45f + 0.45f * (i + 0.5f) / m));
            Rows(from, cut, m - i);
            from = cut + 1;
        }
    Rows(from, (float)h, 0);
    ImGui::PopClipRect();

    // 旁边像控制台一样打一行字：光标先闪一下，再把字一个个敲出来，图标收走前退格删掉
    const float v = std::fmax(1.0f, u * 0.75f);                  // 字的一格比图标的小，笔画粗一点
    const float thick = std::floor(v * 1.34f + 0.5f);
    const ImVec2 size(std::ceil((tw + 6) * v) + 8 * u, 14 * u);
    const ImVec2 bo(ground.x - 5 * u - size.x, std::floor(p.y - 2 * S) - size.y);
    g_eggBox = ImRect(bo, bo + size);
    if (t < kEggJump || t >= kEggStay) return;
    const double typed = t < kEggStay - kEggErase ? std::floor((t - kEggTalk) / kEggChar) : std::ceil((kEggStay - t) / kEggErase * (double)text.size());
    const int shown = 2 + (int)std::fmin((double)text.size() - 2, std::fmax(0.0, typed));   // 提示符一直在
    int name0 = 0;                                               // 名字是金色的
    for (std::size_t i = 0; i < say.find(who); ++i) name0 += (say[i] & 0xC0) != 0x80;
    int x = 0;
    for (int i = 0; i < shown; ++i) {
        const ImU32 col = i == 0 ? kGoldDown : i >= name0 && i < name0 + (int)who.size() ? kGold : kTitle;
        const float flat = (text[i]->ch[0] & 0x80) ? std::floor(v + 0.5f) : thick;   // 汉字横笔画密，横的不加粗
        int cx = 0, cy = text[i]->top;
        for (const char* c = text[i]->rows; *c; ++c) {
            if (*c == '/') { cx = 0; ++cy; continue; }
            int n = 0;
            while (c[n] == '#') ++n;
            if (n) {
                const float px = bo.x + 4 * u, py = std::floor(bo.y + 3.5f * u + cy * v + 0.5f);
                dl->AddRectFilled(ImVec2(px + std::floor((x + cx) * v + 0.5f), py), ImVec2(px + std::floor((x + cx + n - 1) * v + 0.5f) + thick, py + flat), col);
                c += n - 1;
                cx += n;
            } else {
                ++cx;
            }
        }
        x += (int)std::strcspn(text[i]->rows, "/") + 1;
    }
    const double idle = t < kEggTalk ? t - kEggJump : t - kEggTalk - kEggChar * (double)text.size();   // 没在打字时光标才闪
    if (idle < 0 || t > kEggStay - kEggErase || std::fmod(idle, 0.7) < 0.42)
        dl->AddRectFilled(ImVec2(bo.x + 4 * u + std::floor((x + 1) * v + 0.5f), bo.y + std::floor(3.5f * u)),
                          ImVec2(bo.x + 4 * u + std::floor((x + 5.5f) * v + 0.5f), bo.y + std::floor(3.5f * u + 9 * v + 0.5f)), kGold);

    static const unsigned char heart[] = {0x36, 0x7F, 0x7F, 0x3E, 0x1C, 0x08};   // 7×6 的爱心，说完话冒两颗
    for (int i = 0; i < 2; ++i) {
        const double f = t - kEggTalk - kEggChar * (double)text.size() - 0.1 - i * 0.95;
        if (f < 0 || f >= 0.9 || (f > 0.6 && (int)(f * 20) % 2)) continue;   // 消失前闪几下
        const ImVec2 ho(ground.x + w - (i ? 9 : 5) * u, ground.y - h + (1 - (int)(f * 9)) * u);
        for (int y = 0; y < 6; ++y)
            for (int b = 0; b < 7; ++b)
                if (heart[y] & (0x40 >> b)) Cell(ho, b, y, 1, 1, y == 1 && b == 1 ? IM_COL32(255, 214, 200, 255) : IM_COL32(226, 82, 74, 255));
    }
}

void PageSettings(Model& m)
{
    Config& c = *m.cfg;
    LangButton(m);
    PageHeader(T(Str::SettingsTitle), nullptr, false);

    Text(fReg, szSmall, kFaint, T(Str::RestartMode));
    ImGui::Dummy(ImVec2(0, 2 * S));
    const int mode = c.acceptOnly ? 2 : (c.reset ? 1 : 0);
    if (RadioRow("##m0", T(Str::ModeDirect), nullptr, mode == 0)) { c.reset = false; c.acceptOnly = false; m.reqSave = true; }
    if (mode == 0) FocusDefault();
    if (RadioRow("##m1", T(Str::ModeBase), nullptr, mode == 1)) { c.reset = true; c.acceptOnly = false; m.reqSave = true; }
    if (mode == 1) FocusDefault();
    if (RadioRow("##m2", T(Str::ModeAccept), nullptr, mode == 2)) { c.reset = false; c.acceptOnly = true; m.reqSave = true; }
    if (mode == 2) FocusDefault();
    ImGui::Dummy(ImVec2(0, 10 * S));

    {
        const char* const from[] = {T(Str::StartCamp), T(Str::StartWyvern)};
        int v = c.wyvern;
        if (SegRow("wy", T(Str::StartFrom), &v, 2, from, false)) { c.wyvern = v == 1; m.reqSave = true; }
    }
    ImGui::Dummy(ImVec2(0, 10 * S));

    Text(fReg, szSmall, kFaint, T(Str::Panel));
    ImGui::Dummy(ImVec2(0, 2 * S));
    {
        const float w = ImGui::GetContentRegionAvail().x;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddText(fReg, szBody, ImVec2(p.x + 14 * S, p.y + 10 * S), kMuted, T(Str::Opacity));
        ImGui::SetCursorScreenPos(ImVec2(p.x + w * 0.42f, p.y + 4 * S));
        ImGui::SetNextItemWidth(w * 0.58f - 6 * S);
        ImGui::PushFont(fReg, szBody);
        if (ImGui::SliderInt("##op", &c.panelOpacity, 30, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput))
            m.reqSave = true;
        ImGui::PopFont();
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + 46 * S));
        ImGui::Dummy(ImVec2(0, 0));
    }
    ImGui::Dummy(ImVec2(0, 10 * S));

    Text(fReg, szSmall, kFaint, T(Str::Hotkeys));
    ImGui::Dummy(ImVec2(0, 2 * S));
    {
        // 手柄按键按哪种手柄的叫法显示。只换显示，按键本身不变
        static const char* const pads[] = {"Xbox", "PlayStation"};
        int v = c.psPad;
        if (SegRow("padstyle", T(Str::PadButtons), &v, 2, pads, false)) { c.psPad = v == 1; m.reqSave = true; }
    }
    ImGui::Dummy(ImVec2(0, 4 * S));
    HotkeyHeader();
    HotkeyRow("##hk1", T(Str::Restart), c.hkRestart, m);
    HotkeyRow("##hk2", T(Str::HkResetOnly), c.hkResetOnly, m);
    HotkeyRow("##hk3", T(Str::HkPanel), c.hkPanel, m, true);
    ImGui::Dummy(ImVec2(0, 4 * S));
    if (g_capWhy.empty()) ImGui::Dummy(ImVec2(0, szSmall));   // 空着一行，出提示时下面的不跳
    else Text(fReg, szSmall, kWarn, g_capWhy.c_str(), true);
    ImGui::Dummy(ImVec2(0, 4 * S));

    VersionLine(m.version);
    {
        using updater::State;
        const updater::Status& u = m.update;
        const std::string label = u.state == State::Checking      ? T(Str::UpChecking)
                                  : u.state == State::Downloading ? TF(Str::UpDownloading, u.percent)
                                  : u.state == State::Latest      ? T(Str::UpLatest)
                                  : u.state == State::Done        ? TF(Str::UpDone, u.version)
                                                                  : T(Str::UpdateNow);
        if (PillButton("##update", label.c_str(), ImGui::GetContentRegionAvail().x, 46 * S, kSecondary) && !u.Busy() && u.state != State::Done)
            m.reqUpdate = true;
        if (u.state == State::Failed) Text(fReg, szSmall, kWarn, updater::FailText(u).c_str(), true);
    }
    ImGui::Dummy(ImVec2(0, 4 * S));
    Text(fReg, szSmall, kFaint, T(Str::Author), true);
}

// ---------------------------------------------------------------------------
//  左侧栏。返回这一帧焦点在不在侧栏上。
// ---------------------------------------------------------------------------
bool Sidebar(float x, float y, float w, float h)
{
    struct It { Page p; Icon ic; Str label; };
    static const It items[] = {{kHome, kIcFlag, Str::SideQuest}, {kSets, kIcShield, Str::SideSets}, {kFood, kIcBowl, Str::SideFood},
                               {kSettings, kIcGear, Str::SideSettings}};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetWindowPos();
    dl->AddLine(ImVec2(o.x + x + w, o.y + y + 14 * S), ImVec2(o.x + x + w, o.y + y + h - 14 * S),
                IM_COL32(201, 164, 92, 40), 1.0f);
    // 十字键：内容里往左就进侧栏（落在当前页那一格），在侧栏里上下移直接切页，往右或按 A 回到内容
    const Page cur = MainOf(g_page);
    ImGuiID ids[4] = {};
    int focused = -1, pressed = -1, curIdx = 0;
    for (int k = 0; k < 4; ++k) {
        ImGui::PushID(k);
        ids[k] = ImGui::GetID("##side");
        ImGui::PopID();
        if (items[k].p == cur) curIdx = k;
    }
    g_sideCurId = ids[curIdx];
    // 焦点不在侧栏时，侧栏不参与十字键导航：不然 ImGui 会按几何位置挑离得最近的一格
    //（从「重开」往左会先落到「猫饭」）。从内容区进侧栏由 Draw 接手，直接落到当前页那一格。
    const bool inSide = std::find(ids, ids + 4, GImGui->NavId) != ids + 4;
    if (!inSide) ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    float iy = y + 18 * S;
    for (int k = 0; k < 4; ++k) {
        const It& it = items[k];
        const float bw = 60 * S, bh = 62 * S;
        ImGui::SetCursorPos(ImVec2(x + (w - bw) * 0.5f, iy));
        ImGui::PushID(k);
        BeginCustom();
        if (ImGui::InvisibleButton("##side", ImVec2(bw, bh), ImGuiButtonFlags_EnableNav)) pressed = k;
        EndCustom();
        if (ImGui::IsItemFocused()) focused = k;
        ImGui::PopID();
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        const bool on = cur == it.p;
        if (on) dl->AddRectFilled(a, b, IM_COL32(226, 194, 122, 40), 14 * S);
        else if (ImGui::IsItemHovered()) dl->AddRectFilled(a, b, IM_COL32(237, 230, 214, 14), 14 * S);
        if (focused == k && NavVisible()) dl->AddRect(a - ImVec2(3, 3) * S, b + ImVec2(3, 3) * S, kGold, 16 * S, 0, 2.0f * S);
        const ImU32 col = on ? kGold : kMuted;
        DrawIcon(dl, it.ic, ImVec2((a.x + b.x) * 0.5f, a.y + 22 * S), 10 * S, col);
        CenterText(dl, fReg, szSmall, ImVec2((a.x + b.x) * 0.5f, a.y + 46 * S), col, T(it.label));
        iy += bh + 6 * S;
    }
    if (!inSide) ImGui::PopItemFlag();
    g_sideFocusIdx = focused;
    const bool rightKey = ImGui::IsKeyPressed(ImGuiKey_GamepadDpadRight, false) || ImGui::IsKeyPressed(ImGuiKey_RightArrow, false);
    if (pressed >= 0) {
        Go(items[pressed].p);              // 鼠标点 / 按 A：切过去，焦点进内容的默认项
        g_sideFocusedLast = false;
    } else if (focused >= 0 && rightKey) {
        g_focus = 2;                       // 往右：回到这一页的默认项（不让 ImGui 按几何位置乱挑）
        g_sideFocusedLast = false;
    } else if (focused >= 0) {
        if (!g_sideFocusedLast && focused != curIdx) {
            // 刚从内容移进来：落点是离原焦点最近的那格，不一定是当前页 —— 挪回当前页那格
            ImGui::SetFocusID(ids[curIdx], ImGui::GetCurrentWindow());
        } else if (focused != curIdx) {
            g_page = items[focused].p;     // 在侧栏里上下移：直接切页，焦点留在侧栏
            g_focus = 0;
        }
        g_sideFocusedLast = true;
    } else {
        if (g_sideFocusedLast) g_focus = 2;   // 从侧栏往右回到内容：落到这一页的默认项
        g_sideFocusedLast = false;
    }
    ImGui::SetCursorPos(ImVec2(x, y + h - 28 * S));
    const ImVec2 p = ImGui::GetCursorScreenPos();
    CenterText(dl, fReg, szSmall * 0.9f, ImVec2(p.x + w * 0.5f, p.y), kFaint,
               TF(Str::BackHint, PadText(XINPUT_GAMEPAD_B)).c_str());
    return focused >= 0;
}

// Windows 自带的字体。merge = 补进上一个加载的字体（那个字体没有的字从这里取）
ImFont* LoadFont(std::initializer_list<const char*> names, int index = 0, bool merge = false, const ImWchar* exclude = nullptr)
{
    wchar_t win[MAX_PATH] = {};
    ::GetWindowsDirectoryW(win, MAX_PATH);
    char dir[MAX_PATH * 3] = {};
    ::WideCharToMultiByte(CP_UTF8, 0, win, -1, dir, sizeof(dir), nullptr, nullptr);
    ImFontConfig fc;
    fc.OversampleH = 1;
    fc.FontNo = index;
    fc.MergeMode = merge;
    fc.GlyphExcludeRanges = exclude;
    // 字体文件不在（精简过的系统、Wine 下是 .ttf）：返回空、换下一个。不带这个标志 ImGui 会直接断言
    fc.Flags |= ImFontFlags_NoLoadError;
    for (const char* n : names)
        if (ImFont* f = ImGui::GetIO().Fonts->AddFontFromFileTTF((std::string(dir) + "\\Fonts\\" + n).c_str(), szBody, &fc)) return f;
    return nullptr;
}

// 按当前语言换字体。日文用游ゴシック UI；套装名里它没有的字（简体字）从雅黑补
void UseLangFonts()
{
    if (CurLang() == Lang::Ja && !fJp[0]) {
        fJp[0] = LoadFont({"YuGothM.ttc"}, 1);
        if (fJp[0]) LoadFont({"msyh.ttc", "msyh.ttf"}, 0, true);
        fJp[1] = fJp[0] ? LoadFont({"YuGothB.ttc"}, 1) : nullptr;
        if (fJp[1]) LoadFont({"msyhbd.ttc", "msyhbd.ttf"}, 0, true);
        if (!fJp[0]) fJp[0] = fCn[0];   // 没有这个字体：接着用雅黑（也有假名）
        if (!fJp[1]) fJp[1] = fJp[0] == fCn[0] ? fCn[1] : fJp[0];
    }
    ImFont* const* f = CurLang() == Lang::Ja ? fJp : fCn;
    fReg = f[0];
    fBold = f[1];
}

} // namespace

// ---------------------------------------------------------------------------
void Init(float scale)
{
    S = scale < 0.7f ? 0.7f : (scale > 2.5f ? 2.5f : scale);
    szBody = 19 * S;
    szSmall = 15 * S;
    szTitle = 34 * S;
    szPage = 26 * S;
    szBtn = 22 * S;

    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard;

    // PS 手柄的 □ △ ○：雅黑里的又小又淡，换成 Segoe UI Symbol 的（没有这个字体就还用雅黑的）
    static const ImWchar kPadShapes[] = {0x25A1, 0x25A1, 0x25B3, 0x25B3, 0x25CB, 0x25CB, 0};
    fCn[0] = LoadFont({"msyh.ttc", "msyh.ttf", "simhei.ttf", "simsun.ttc"}, 0, false, kPadShapes);
    if (fCn[0]) LoadFont({"seguisym.ttf", "msyh.ttc", "msyh.ttf", "simhei.ttf", "simsun.ttc"}, 0, true);
    fCn[1] = LoadFont({"msyhbd.ttc", "msyhbd.ttf"}, 0, false, kPadShapes);
    if (fCn[1]) LoadFont({"seguisym.ttf", "msyhbd.ttc", "msyhbd.ttf"}, 0, true);
    if (!fCn[0]) fCn[0] = io.Fonts->AddFontDefault();
    if (!fCn[1]) fCn[1] = fCn[0];
    io.FontDefault = fCn[0];
    fJp[0] = fJp[1] = nullptr;   // 图形设备重建时会再进来一次，旧字体已经没了
    g_eggIcon = ImFontAtlasRectId_Invalid;
    UseLangFonts();

    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 22 * S;
    st.WindowBorderSize = 1.0f;
    st.WindowPadding = ImVec2(0, 0);
    st.ChildRounding = 0;
    st.ChildBorderSize = 0;
    st.PopupRounding = 16 * S;
    st.PopupBorderSize = 1.0f;
    st.FrameRounding = 12 * S;
    st.FramePadding = ImVec2(14 * S, 10 * S);
    st.ItemSpacing = ImVec2(8 * S, 6 * S);
    st.GrabRounding = 10 * S;
    st.GrabMinSize = 18 * S;
    st.ScrollbarSize = 6 * S;
    st.ScrollbarRounding = 6 * S;
    st.SelectableTextAlign = ImVec2(0, 0.5f);

    ImVec4* c = st.Colors;
    c[ImGuiCol_Text] = V(kText);
    c[ImGuiCol_TextDisabled] = V(kMuted);
    c[ImGuiCol_WindowBg] = ImVec4(0.063f, 0.051f, 0.035f, 0.80f);
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = ImVec4(0.094f, 0.078f, 0.055f, 0.97f);
    c[ImGuiCol_Border] = V(IM_COL32(201, 164, 92, 90));
    c[ImGuiCol_FrameBg] = ImVec4(0, 0, 0, 0.35f);
    c[ImGuiCol_FrameBgHovered] = V(IM_COL32(226, 194, 122, 30));
    c[ImGuiCol_FrameBgActive] = V(IM_COL32(226, 194, 122, 46));
    c[ImGuiCol_Header] = V(IM_COL32(226, 194, 122, 30));
    c[ImGuiCol_HeaderHovered] = V(IM_COL32(237, 230, 214, 18));
    c[ImGuiCol_HeaderActive] = V(IM_COL32(226, 194, 122, 56));
    c[ImGuiCol_SliderGrab] = V(kGold);
    c[ImGuiCol_SliderGrabActive] = V(kGoldHot);
    c[ImGuiCol_CheckMark] = V(kGold);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = V(IM_COL32(237, 230, 214, 40));
    c[ImGuiCol_ScrollbarGrabHovered] = V(IM_COL32(237, 230, 214, 70));
    c[ImGuiCol_ScrollbarGrabActive] = V(IM_COL32(226, 194, 122, 120));
    c[ImGuiCol_NavCursor] = V(kGold);
    c[ImGuiCol_TextSelectedBg] = V(IM_COL32(226, 194, 122, 80));
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0.02f, 0.015f, 0.01f, 0.5f);   // 确认弹窗背后压暗
}

void DebugGo(int page, int editIndex)
{
    static const Page map[] = {kHome, kQuests, kSets, kSetEdit, kFood, kFoodEdit, kSettings};
    if (page < 0 || page > 6) return;
    g_editSet = editIndex;
    g_editFood = editIndex;
    g_questTarget = -1;
    g_questFrom = kHome;
    Go(map[page]);
}

int DebugPage()
{
    static const Page map[] = {kHome, kQuests, kSets, kSetEdit, kFood, kFoodEdit, kSettings};
    for (int i = 0; i < 7; ++i) if (map[i] == g_page) return i;
    return -1;
}

bool DebugSidebarFocused() { return g_sideFocusedLast; }
int DebugSidebarFocusIndex() { return g_sideFocusIdx; }
float DebugFrameHeight() { return g_frameH; }

void DebugStartCapture(Model& m, int row, bool pad)
{
    std::string* const specs[] = {&m.cfg->hkRestart, &m.cfg->hkPanel, &m.cfg->hkResetOnly};
    if (row < 0 || row > 2) return;
    g_page = kSettings;
    EndCapture();
    g_cap.spec = specs[row];
    g_cap.pad = pad;
    g_cap.lastInput = ImGui::GetTime();
}

std::string DebugCaptureWhy() { return g_capWhy; }

void DebugSetSearch(const char* text) { std::snprintf(g_search, sizeof(g_search), "%s", text); }
void DebugFocusName() { g_focusName = true; }
void DebugOpenDelete() { g_openDelete = true; }
void DebugOpenLang() { g_openLang = true; }
bool DebugRowCenter(int i, float& x, float& y)
{
    if (i < 0 || i >= (int)g_rowRects.size()) return false;
    x = g_rowRects[i].GetCenter().x;
    y = g_rowRects[i].GetCenter().y;
    return true;
}
std::string DebugNameWarn() { return g_nameWarn; }
bool DebugVersionCenter(float& x, float& y)
{
    x = (g_versionRect.Min.x + g_versionRect.Max.x) * 0.5f;
    y = (g_versionRect.Min.y + g_versionRect.Max.y) * 0.5f;
    return g_versionRect.GetWidth() > 0;
}
bool DebugEgg(float* left, float* above)
{
    if (left) *left = g_eggBox.Min.x - g_versionRect.Min.x;
    if (above) *above = g_versionRect.Min.y - g_eggBox.Max.y;
    return g_eggBox.GetWidth() > 0;
}
bool DebugClearCenter(float& x, float& y)
{
    if (g_clearRect.GetWidth() <= 0) return false;
    x = g_clearRect.GetCenter().x;
    y = g_clearRect.GetCenter().y;
    return true;
}

void OnOpen(Model& m)
{
    g_page = kHome;
    g_focus = 2;
    g_sideFocusedLast = false;   // 上次关面板时焦点在侧栏：不清的话第一帧会被当成「在侧栏里移动」，直接切到那一页
    g_search[0] = 0;
    g_eggAt = g_eggHop = -1e9;
    g_animHc = 0;
    g_popupLastFrame = false;
    g_closePopups = true;   // 上次关面板时开着的弹窗（删除确认、下拉选项）：下一帧里关掉
    EndCapture();
    m.capturing = false;
    ImGui::SetNavCursorVisible(true);
}

void Draw(Model& m, float screenW, float screenH)
{
    if (!m.cfg) return;
    UseLangFonts();
    g_ps = m.cfg->psPad;
    m.wantIme = false;   // 名字框这一帧在打字的话会再置上
    g_clearRect = g_versionRect = g_eggBox = ImRect();
    const float W = 560 * S;
    const float sideW = 86 * S;
    const float pad = 26 * S;
    const ImVec2 inPad(12 * S, 8 * S);   // 内容区内边距：控件的焦点描边画在控件外面，贴边会被裁
    const float statusH = m.status.empty() ? 0 : szSmall + 14 * S;
    // 内容区高度按这一页上一帧量出来的实际内容收紧（主页就很矮），长的页面封顶后滚动；
    // 换任务是长列表，直接用满
    const float maxHc = 560 * S, minHc = 300 * S;
    const bool measured = g_page != kQuests && g_contentH[g_page] > 0;
    const float hc = measured ? std::fmin(maxHc, std::fmax(minHc, g_contentH[g_page])) : maxHc;
    // 换页时面板外框的高度平滑过渡（约 0.2 秒），以屏幕中线为轴上下一起收放。
    // 只有画出来的外框在动：ImGui 窗口一换页就放在最终的位置和大小，内容按最终排版，
    // 外框外面的部分这一帧裁掉。窗口自己每帧挪动或变高的话，ImGui 的十字键导航和滚动定位会乱。
    // 第一次进这页还没量过：先别动，下一帧量完再变。刚打开面板就碰上没量过的页时 g_animHc 还是 0，
    // 这一帧整个不画（外框高度 0，内容全裁掉），下一帧量完直接到位，免得先撑满再缩回来
    float target = hc;
    if (g_page != kQuests && !measured) target = g_animHc;
    if (g_animHc <= 0) g_animHc = target;
    else g_animHc += (target - g_animHc) * (1.0f - std::exp(-ImGui::GetIO().DeltaTime * 16.0f));
    if (std::fabs(target - g_animHc) < 0.5f) g_animHc = target;
    const float H = (pad - inPad.y) + hc + statusH + pad;               // 这一页的最终大小
    const float Hf = g_animHc > 0 ? (pad - inPad.y) + g_animHc + statusH + pad : 0.0f;   // 看得见的外框（动画中）
    // 左边有侧栏、上面是标题，正中摆放时视觉重心会偏右下。整体往左挪四分之一个侧栏宽、
    // 再往上提一点，主页的「重开」落在屏幕正中略偏上
    const float cy = std::floor(screenH * 0.5f - 26 * S);
    const ImVec2 pos(std::floor((screenW - W) * 0.5f - sideW * 0.25f), std::floor(cy - H * 0.5f));
    const ImVec2 fMin(pos.x, std::floor(cy - Hf * 0.5f)), fMax(pos.x + W, std::floor(cy - Hf * 0.5f) + Hf);
    g_frameH = Hf;
    g_panelMin = pos;
    g_panelMax = ImVec2(pos.x + W, pos.y + H);
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(W, H), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.0f);   // 底和边框自己画（按动画中的外框大小）
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const ImGuiWindowFlags wf = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    if (g_closePopups) {   // 上次关面板时没关的弹窗：关掉（ClosePopupToLevel 要求栈里真有东西）
        g_closePopups = false;
        if (!GImGui->OpenPopupStack.empty()) ImGui::ClosePopupToLevel(0, false);
    }
    const bool shown = ImGui::Begin("IN-Q##panel", nullptr, wf);
    ImGui::PopStyleVar();
    if (!shown) { ImGui::End(); return; }
    if (ImGui::IsWindowAppearing()) ImGui::SetWindowFocus();
    ImGuiWindow* const panel = ImGui::GetCurrentWindow();
    {
        const ImGuiStyle& st = ImGui::GetStyle();
        ImVec4 bg = st.Colors[ImGuiCol_WindowBg];
        bg.w = m.cfg->panelOpacity / 100.0f;
        ImDrawList* bdl = Hf > 0 ? ImGui::GetBackgroundDrawList() : nullptr;
        if (bdl) bdl->AddRectFilled(fMin, fMax, ImGui::ColorConvertFloat4ToU32(bg), st.WindowRounding);
        if (bdl) bdl->AddRect(fMin, fMax, ImGui::GetColorU32(ImGuiCol_Border), st.WindowRounding, 0, 1.0f);
    }

    // 录快捷键时手柄和键盘都不用来导航（按什么都是在录），下一帧起生效
    const bool capturing = g_cap.spec != nullptr;
    UpdateCapture(m);
    const ImGuiConfigFlags navFlags = ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard;
    if (g_cap.spec) ImGui::GetIO().ConfigFlags &= ~navFlags;
    else ImGui::GetIO().ConfigFlags |= navFlags;

    // B / Esc 返回（主页上就是关面板）。弹窗、输入框、录快捷键时不算。
    // 弹窗里按 B 是关弹窗：ImGui 在这一帧开头就已经把弹窗关掉了，所以还要看上一帧开没开着，
    // 不然同一下 B 又会被当成「返回上一页」
    const bool popup = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) || g_popupLastFrame;
    const bool typing = ImGui::GetIO().WantTextInput;
    const bool backKey = ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    // 拖过位置的标记留到松开那一帧（松开时 Row 会报「点了」，要靠它认出来不算）
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsMouseReleased(ImGuiMouseButton_Left)) g_dragMoved = false;
    if (!popup && !typing && !capturing && backKey) {
        if (Back(g_page) != g_page) Go(Back(g_page));
        else if (g_page != kHome) Go(kHome);
        else m.reqClose = true;
    }

    const bool sideNav = Sidebar(0, 0, sideW, H);

    // 焦点在侧栏时，内容区不参与十字键导航：上下只在侧栏里走，不会被右边离得近的一行抢走；
    // 回内容区由侧栏自己处理（按右 / 按 A 落到这一页的默认项）
    if (sideNav) ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    ImGui::SetCursorPos(ImVec2(sideW + pad - inPad.x, pad - inPad.y));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, inPad);
    const float footH = FooterH(g_page);
    ImGui::BeginChild("##content", ImVec2(W - sideW - pad * 2 + inPad.x * 2, hc - footH),
                      ImGuiChildFlags_NavFlattened | ImGuiChildFlags_AlwaysUseWindowPadding,
                      g_page == kQuests ? ImGuiWindowFlags_NoScrollbar : 0);
    ImGui::PopStyleVar();
    g_focusUsed = false;
    const Page drawn = g_page;
    switch (g_page) {
    case kHome: PageHome(m); break;
    case kQuests: PageQuests(m); break;
    case kSets: PageSets(m); break;
    case kSetEdit: PageSetEdit(m); break;
    case kFood: PageFood(m); break;
    case kFoodEdit: PageFoodEdit(m); break;
    case kSettings: PageSettings(m); break;
    }
    // 默认项这一帧没画出来（比如被搜索过滤掉了）就作废，免得之后抢焦点。
    // 但这一帧中途换了页的话，请求是给新页的，留到下一帧
    if (!g_focusUsed && g_page == drawn) g_focus = 0;
    g_contentH[drawn] = ImGui::GetCursorPosY() + inPad.y + footH;   // 这一页内容实际多高，下一帧按它收紧面板
    const bool scrolls = ImGui::GetScrollMaxY() > 0;
    ImGui::EndChild();
    if (footH > 0 && g_page == drawn) {
        const float x0 = sideW + pad, y0 = pad - inPad.y + hc - footH, fw = W - sideW - pad * 2;
        if (scrolls) panel->DrawList->AddLine(ImVec2(pos.x + x0, pos.y + y0), ImVec2(pos.x + x0 + fw, pos.y + y0), IM_COL32(201, 164, 92, 40), 1.0f);
        ImGui::SetCursorPos(ImVec2(x0, y0 + 12 * S));
        EditFooter(m, fw);
    }
    if (sideNav) ImGui::PopItemFlag();

    // 十字键往左、内容区里左边已经没有能去的控件：直接去侧栏当前页那一格。
    // 这一帧所有控件都已经参与过打分，结果是空的就取消这次移动，换成我们指定的落点。
    ImGuiContext& g = *GImGui;
    if (!sideNav && !popup && g_sideCurId && g.NavMoveSubmitted && g.NavMoveScoringItems && g.NavMoveDir == ImGuiDir_Left &&
        !g.NavMoveResultLocal.ID && !g.NavMoveResultLocalVisible.ID && !g.NavMoveResultOther.ID) {
        ImGui::NavMoveRequestCancel();
        ImGui::SetFocusID(g_sideCurId, ImGui::GetCurrentWindow());
        ImGui::SetNavCursorVisible(true);
    }
    m.capturing = g_cap.spec != nullptr;
    g_popupLastFrame = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);

    if (!m.status.empty()) {
        ImGui::SetCursorPos(ImVec2(sideW + pad, (pad - inPad.y) + hc + 6 * S));
        Text(fReg, szSmall, kMuted, m.status.c_str());
    }
    ImGui::End();

    // 外框在收放时，面板（连同里面的子窗口）这一帧画出来的东西裁到外框里。弹窗是独立的窗口，不受影响。
    if (Hf < H - 0.5f)
        for (ImGuiWindow* w : GImGui->Windows)
            if (w->RootWindow == panel && w->WasActive && w->DrawList)
                for (ImDrawCmd& c : w->DrawList->CmdBuffer) {
                    c.ClipRect.y = std::fmax(c.ClipRect.y, fMin.y);
                    c.ClipRect.w = std::fmin(c.ClipRect.w, fMax.y);
                }
}

} // namespace ui
