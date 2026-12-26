// 面板的手柄导航：模拟十字键 / A / B，看页面和焦点是不是按设计走。离屏渲染，不开窗口。
#include <windows.h>
#include <d3d11.h>
#include <cstdio>
#include <vector>
#include <xinput.h>

#include "../src/config.h"
#include "../src/gamedata.h"
#include "../src/input.h"
#include "../src/log.h"
#include "../src/ui.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "backends/imgui_impl_dx11.h"

static int g_fail = 0;
#define CHECK(cond, ...) do { if (cond) std::printf("  ok   " __VA_ARGS__); \
    else { std::printf("  FAIL " __VA_ARGS__); ++g_fail; } std::printf("\n"); } while (0)

static ID3D11Device* dev = nullptr;
static ID3D11DeviceContext* ctx = nullptr;
static ID3D11RenderTargetView* rtv = nullptr;
static ui::Model m;
static std::vector<int> g_sideTrace;   // 每帧焦点在侧栏第几格

static void Frame()
{
    ImGuiIO& io = ImGui::GetIO();
    io.DeltaTime = 1.0f / 60.0f;
    ImGui_ImplDX11_NewFrame();
    ImGui::NewFrame();
    ui::Draw(m, io.DisplaySize.x, io.DisplaySize.y);
    ImGui::Render();
    ctx->OMSetRenderTargets(1, &rtv, nullptr);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    g_sideTrace.push_back(ui::DebugSidebarFocusIndex());
}

static float PanelH() { return ui::DebugFrameHeight(); }

// 录键：手柄 / 键盘按住一组，再全部松开
static void Hold(unsigned pad, std::vector<int> keys = {})
{
    m.padHeld = pad;
    m.keysHeld = keys;
    for (int i = 0; i < 3; ++i) Frame();
}

static void Press(ImGuiKey k)
{
    ImGui::GetIO().AddKeyEvent(k, true);
    Frame();
    ImGui::GetIO().AddKeyEvent(k, false);
    Frame();
    Frame();
}

static int ActiveIndex(const Config& c)
{
    for (int i = 0; i < (int)c.sets.size(); ++i)
        if (c.sets[i].name == c.activeSet) return i;
    return -1;
}

static const char* PageName(int p)
{
    static const char* n[] = {"主页", "换任务", "套装", "套装编辑", "猫饭", "猫饭编辑", "设置"};
    return p >= 0 && p < 7 ? n[p] : "?";
}

int main()
{
    D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx);
    D3D11_TEXTURE2D_DESC td{};
    td.Width = 1920; td.Height = 1080; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1; td.BindFlags = D3D11_BIND_RENDER_TARGET;
    ID3D11Texture2D* rt = nullptr;
    dev->CreateTexture2D(&td, nullptr, &rt);
    dev->CreateRenderTargetView(rt, nullptr, &rtv);

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(1920, 1080);
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    ImGui_ImplDX11_Init(dev, ctx);
    ui::Init(1.0f);

    Config cfg;
    std::string err;
    LoadConfig(L"config\\BetterINQ.ini", cfg, err);
    m.cfg = &cfg;
    m.ready = true;

    Frame();
    ui::OnOpen(m);
    for (int i = 0; i < 4; ++i) Frame();
    CHECK(ui::DebugPage() == 0 && !ui::DebugSidebarFocused(), "打开面板：在主页，焦点在内容区（%s）", PageName(ui::DebugPage()));

    g_sideTrace.clear();
    Press(ImGuiKey_GamepadDpadLeft);
    CHECK(ui::DebugSidebarFocused() && ui::DebugPage() == 0, "按左：进侧栏，还停在「任务」这一格，没乱切页（%s）", PageName(ui::DebugPage()));
    {
        bool clean = true;
        for (int i : g_sideTrace) clean &= (i == -1 || i == 0);
        CHECK(clean, "按左的过程中焦点没在别的格上停过（之前会先闪到「猫饭」）");
    }

    Press(ImGuiKey_GamepadDpadDown);
    CHECK(ui::DebugPage() == 2 && ui::DebugSidebarFocused(), "按下：切到「套装」，焦点留在侧栏（%s）", PageName(ui::DebugPage()));

    Press(ImGuiKey_GamepadDpadDown);
    CHECK(ui::DebugPage() == 4, "再按下：切到「猫饭」（%s）", PageName(ui::DebugPage()));

    Press(ImGuiKey_GamepadDpadUp);
    CHECK(ui::DebugPage() == 2, "按上：回到「套装」（%s）", PageName(ui::DebugPage()));

    Press(ImGuiKey_GamepadDpadRight);
    CHECK(!ui::DebugSidebarFocused() && ui::DebugPage() == 2, "按右：回到内容区（%s）", PageName(ui::DebugPage()));

    Press(ImGuiKey_GamepadFaceDown);
    CHECK(ui::DebugPage() == 2, "按 A：就地换成这套，不进编辑页（%s）", PageName(ui::DebugPage()));
    Press(ImGuiKey_GamepadDpadRight);
    Press(ImGuiKey_GamepadFaceDown);
    CHECK(ui::DebugPage() == 3, "往右到铅笔、按 A：打开这套的编辑页（%s）", PageName(ui::DebugPage()));

    Press(ImGuiKey_GamepadFaceRight);
    CHECK(ui::DebugPage() == 2, "按 B：回到套装列表（%s）", PageName(ui::DebugPage()));

    Press(ImGuiKey_GamepadFaceRight);
    CHECK(ui::DebugPage() == 0 && !m.reqClose, "再按 B：回主页（%s）", PageName(ui::DebugPage()));

    Press(ImGuiKey_GamepadFaceRight);
    CHECK(m.reqClose, "主页按 B：请求关面板");
    m.reqClose = false;

    // 侧栏里按 A：切页并把焦点送进内容区
    ui::OnOpen(m);
    for (int i = 0; i < 4; ++i) Frame();
    Press(ImGuiKey_GamepadDpadLeft);
    Press(ImGuiKey_GamepadDpadDown);
    Press(ImGuiKey_GamepadDpadDown);
    Press(ImGuiKey_GamepadDpadDown);
    CHECK(ui::DebugPage() == 6, "侧栏里一路往下到「设置」（%s）", PageName(ui::DebugPage()));
    Press(ImGuiKey_GamepadFaceDown);
    CHECK(ui::DebugPage() == 6 && !ui::DebugSidebarFocused(), "侧栏里按 A：焦点进内容区（%s）", PageName(ui::DebugPage()));

    // 第 4 条 bug 的回归：主页换任务。「米拉」套装自己带着任务（66845），重开时套装的任务说了算，
    // 所以主页换任务要改套装里的那个，主页显示的也要跟着变
    {
        const int globalBefore = cfg.questId;
        ui::OnOpen(m);
        for (int i = 0; i < 4; ++i) Frame();
        Press(ImGuiKey_GamepadDpadDown);    // 重开 → 下面一排圆按钮（落在中间那个）
        Press(ImGuiKey_GamepadDpadLeft);    // → 换任务
        Press(ImGuiKey_GamepadFaceDown);
        CHECK(ui::DebugPage() == 1, "主页：下、左、A 进「换任务」（%s）", PageName(ui::DebugPage()));
        Press(ImGuiKey_GamepadDpadUp);      // 66845 上面一个是 66846
        Press(ImGuiKey_GamepadFaceDown);
        CHECK(ui::DebugPage() == 0, "选中后回到主页（%s）", PageName(ui::DebugPage()));
        CHECK(cfg.FindSet("米拉") && cfg.FindSet("米拉")->quest == 66846, "改的是「米拉」套装里的任务（现在 %d）",
              cfg.FindSet("米拉") ? cfg.FindSet("米拉")->quest : -1);
        CHECK(cfg.questId == globalBefore, "全局任务没被误改（%d）", cfg.questId);
        CHECK(m.reqSave, "提了存盘请求");
        m.reqSave = false;
    }

    // 主页「换猫饭」：套装里带了猫饭就直接换套装里的，没带才去猫饭页
    {
        const Config saved = cfg;
        const std::string on = cfg.activeSet;
        LoadoutSet* s = const_cast<LoadoutSet*>(cfg.FindSet(on));
        CHECK(s != nullptr, "测试配置里有正在用的套装");
        auto pressFood = [&] {
            ui::OnOpen(m);
            for (int i = 0; i < 4; ++i) Frame();
            Press(ImGuiKey_GamepadDpadDown);
            Press(ImGuiKey_GamepadDpadRight);
            Press(ImGuiKey_GamepadFaceDown);
        };
        if (s) {
            const int applied = cfg.food;
            s->food = kFoodCurrent;
            m.reqSave = m.reqEat = false;
            pressFood();
            CHECK(ui::DebugPage() == 0 && ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId), "套装带了猫饭：在主页直接弹出选项");
            Press(ImGuiKey_GamepadDpadDown);      // 当前猫饭 → 第一份猫饭
            Press(ImGuiKey_GamepadFaceDown);
            CHECK(s->food == cfg.FoodIds()[0] && cfg.EffectiveFood() == s->food && m.reqSave && !m.reqEat && cfg.food == applied &&
                      !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId),
                  "选一份：套装里的换成它，「应用」的那份不动（套装 %d，应用 %d）", s->food, cfg.food);
            m.reqSave = false;
            s->food = 0;
            pressFood();
            CHECK(ui::DebugPage() == 4 && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId), "套装没带猫饭：去猫饭页（%s）",
                  PageName(ui::DebugPage()));
        }
        cfg = saved;
        m.reqSave = false;
    }

    // 往左：内容区里左边还有控件就照常移动；没有了才进侧栏，而且落在当前页那一格
    ui::OnOpen(m);
    for (int i = 0; i < 4; ++i) Frame();
    Press(ImGuiKey_GamepadDpadDown);    // 重开 → 中间的「换套装」
    Press(ImGuiKey_GamepadDpadRight);   // → 「换猫饭」
    Press(ImGuiKey_GamepadDpadLeft);
    CHECK(!ui::DebugSidebarFocused(), "主页「换猫饭」往左：留在内容区（到「换套装」）");
    Press(ImGuiKey_GamepadDpadLeft);
    Press(ImGuiKey_GamepadDpadLeft);
    CHECK(ui::DebugSidebarFocused() && ui::DebugSidebarFocusIndex() == 0 && ui::DebugPage() == 0,
          "再往左两次：进侧栏「任务」（第 %d 格）", ui::DebugSidebarFocusIndex());
    ui::OnOpen(m);   // 先回到内容区（焦点不在侧栏），再去设置页：下面才是真的从设置页内容往左
    for (int i = 0; i < 4; ++i) Frame();
    ui::DebugGo(6, 0);
    for (int i = 0; i < 4; ++i) Frame();
    CHECK(!ui::DebugSidebarFocused() && ui::DebugPage() == 6, "去设置页：焦点在设置页内容里（%s）", PageName(ui::DebugPage()));
    for (int i = 0; i < 3; ++i) Press(ImGuiKey_GamepadDpadDown);
    g_sideTrace.clear();
    Press(ImGuiKey_GamepadDpadLeft);
    {
        bool clean = true;
        for (int i : g_sideTrace) clean &= (i == -1 || i == 3);
        CHECK(clean && ui::DebugSidebarFocusIndex() == 3 && ui::DebugPage() == 6,
              "设置页中间往左：直接到侧栏「设置」（第 %d 格，%s）", ui::DebugSidebarFocusIndex(), PageName(ui::DebugPage()));
    }
    // 焦点在侧栏「设置」时关掉面板，再打开：回到主页、焦点在内容（不是停在设置页的侧栏上）
    ui::OnOpen(m);
    for (int i = 0; i < 4; ++i) Frame();
    CHECK(ui::DebugPage() == 0 && !ui::DebugSidebarFocused(), "侧栏里关的面板再打开：回到主页内容（%s，侧栏 %d）",
          PageName(ui::DebugPage()), (int)ui::DebugSidebarFocused());

    // 换页时面板高度是渐变的
    {
        ui::OnOpen(m);
        for (int i = 0; i < 4; ++i) Frame();
        ui::DebugGo(6, 0);
        for (int i = 0; i < 40; ++i) Frame();
        const float tall = PanelH();
        ui::DebugGo(0, 0);
        Frame();
        const float h1 = PanelH();
        for (int i = 0; i < 40; ++i) Frame();
        const float shortH = PanelH();
        CHECK(tall > shortH + 50 && h1 < tall && h1 > shortH + 20,
              "设置 → 主页：高度 %.0f → %.0f（第一帧 %.0f，中间有过渡）", tall, shortH, h1);
    }

    // 录快捷键
    {
        Config& c = cfg;
        c.hkPanel = "View+Menu | Insert";
        ui::OnOpen(m);
        for (int i = 0; i < 4; ++i) Frame();
        ui::DebugStartCapture(m, 1, true);
        Hold(XINPUT_GAMEPAD_A);               // 按 A 开始录的那一下还按着：不算
        CHECK(m.capturing, "开始录手柄：主循环知道在录（%d）", (int)m.capturing);
        Hold(0);
        Hold(XINPUT_GAMEPAD_LEFT_SHOULDER);
        Hold(XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER);
        Hold(XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER | kPadLT);
        Hold(0);
        CHECK(c.hkPanel == "LB+RB+LT | Insert" && !m.capturing && m.reqSave,
              "按 LB、RB、LT 再松开：手柄那组换成 LB+RB+LT，键盘那组不动（%s）", c.hkPanel.c_str());
        m.reqSave = false;

        ui::DebugStartCapture(m, 1, true);
        Hold(0);
        Hold(XINPUT_GAMEPAD_Y);
        Hold(0);
        CHECK(m.capturing && c.hkPanel == "LB+RB+LT | Insert" && !ui::DebugCaptureWhy().empty(),
              "只按一个 Y：不收，说明原因、接着录（%s）", ui::DebugCaptureWhy().c_str());
        // 录手柄时按 B：是组合里的键，不能被当成「返回」
        ImGui::GetIO().AddKeyEvent(ImGuiKey_GamepadFaceRight, true);
        Hold(XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_Y);
        ImGui::GetIO().AddKeyEvent(ImGuiKey_GamepadFaceRight, false);
        Hold(0);
        CHECK(c.hkPanel == "B+Y | Insert" && ui::DebugPage() == 6, "B+Y 也能录，按 B 没把页面退回去（%s，%s）",
              c.hkPanel.c_str(), PageName(ui::DebugPage()));

        ui::DebugStartCapture(m, 1, false);
        Hold(0);
        Hold(0, {'R'});
        Hold(0);
        CHECK(m.capturing && c.hkPanel == "B+Y | Insert", "键盘单按 R：不收（%s）", ui::DebugCaptureWhy().c_str());
        Hold(0, {VK_CONTROL});
        Hold(0, {VK_CONTROL, 'R'});
        Hold(0);
        CHECK(c.hkPanel == "B+Y | Ctrl+R" && !m.capturing, "Ctrl+R：键盘那组换掉（%s）", c.hkPanel.c_str());

        // 清除：录键盘时单按 Delete，录手柄时单按 X；录手柄时按键盘 Delete 也算清除
        ui::DebugStartCapture(m, 1, false);
        Hold(0);
        Hold(0, {VK_DELETE});
        Hold(0);
        CHECK(c.hkPanel == "B+Y" && !m.capturing, "录键盘时单按 Delete：键盘那组清掉，不是把 Delete 设成快捷键（%s）",
              c.hkPanel.c_str());
        ui::DebugStartCapture(m, 1, true);
        Hold(0);
        Hold(XINPUT_GAMEPAD_X);
        Hold(0);
        CHECK(c.hkPanel.empty() && !m.capturing, "录手柄时单按 X：手柄那组清掉（「%s」）", c.hkPanel.c_str());
        c.hkPanel = "View+Menu | Insert";
        ui::DebugStartCapture(m, 1, true);
        Hold(0);
        Press(ImGuiKey_Delete);
        CHECK(c.hkPanel == "Insert" && !m.capturing, "录手柄时按键盘 Delete：手柄那组清掉（%s）", c.hkPanel.c_str());
        ui::DebugStartCapture(m, 1, false);
        Hold(0);
        Hold(0, {VK_CONTROL});
        Hold(0, {VK_CONTROL, VK_DELETE});
        Hold(0);
        CHECK(c.hkPanel == "Ctrl+Delete", "Ctrl+Delete 照样能录（%s）", c.hkPanel.c_str());
        c.hkPanel = "View+Menu | Insert";

        ui::DebugStartCapture(m, 0, false);
        Hold(0);
        const std::string before = c.hkRestart;
        Press(ImGuiKey_Escape);
        CHECK(!m.capturing && c.hkRestart == before && ui::DebugPage() == 6, "Esc：取消录制，快捷键不变、也没退页（%s）",
              PageName(ui::DebugPage()));
        Press(ImGuiKey_Escape);
        CHECK(ui::DebugPage() == 0, "不在录的时候 Esc 照常返回（%s）", PageName(ui::DebugPage()));
        m.reqSave = false;
    }

    // 套装：列表里点一下就换，编辑页「应用 / 取消应用」。猫饭：点进编辑页再「应用」
    {
        const std::string setBefore = cfg.activeSet;
        const int foodBefore = cfg.food;
        ui::OnOpen(m);
        for (int i = 0; i < 4; ++i) Frame();
        cfg.activeSet.clear();
        ui::DebugGo(2, 0);
        for (int i = 0; i < 4; ++i) Frame();
        Press(ImGuiKey_GamepadDpadUp);           // 焦点在第一套上，上面没有别的行了
        m.reqSave = false;
        Press(ImGuiKey_GamepadFaceDown);
        CHECK(ui::DebugPage() == 2 && cfg.activeSet == cfg.sets[0].name && m.reqSave, "套装列表点一下：换成这套并存盘，还在列表（%s，%s）",
              cfg.activeSet.c_str(), PageName(ui::DebugPage()));
        auto setButtons = [&](ImGuiKey side) {    // 装备 道具 联动 猫饭 任务 原地换上 删除 → 底部固定的一排
            for (int i = 0; i < 7; ++i) Press(ImGuiKey_GamepadDpadDown);
            Press(ImGuiKey_GamepadDpadRight);     // 往下会落在哪一边不一定，先到右边
            if (side == ImGuiKey_GamepadDpadLeft) Press(side);
            Press(ImGuiKey_GamepadFaceDown);
        };
        Press(ImGuiKey_GamepadDpadRight);
        Press(ImGuiKey_GamepadFaceDown);
        CHECK(ui::DebugPage() == 3, "往右到铅笔：进编辑页（%s）", PageName(ui::DebugPage()));
        m.reqSave = false;
        setButtons(ImGuiKey_GamepadDpadLeft);
        CHECK(ui::DebugPage() == 2 && cfg.activeSet == cfg.sets[0].name && m.reqSave, "编辑页「保存」：回列表，用哪套不变（%s，%s）",
              cfg.activeSet.c_str(), PageName(ui::DebugPage()));
        ui::DebugGo(3, 0);
        for (int i = 0; i < 4; ++i) Frame();
        setButtons(ImGuiKey_GamepadDpadRight);
        CHECK(ui::DebugPage() == 2 && cfg.activeSet.empty(), "正在用的那套，按钮是「取消应用」：不再用它（「%s」，%s）", cfg.activeSet.c_str(),
              PageName(ui::DebugPage()));
        ui::DebugGo(3, 0);
        for (int i = 0; i < 4; ++i) Frame();
        setButtons(ImGuiKey_GamepadDpadRight);
        CHECK(ui::DebugPage() == 2 && cfg.activeSet == cfg.sets[0].name && m.reqApplySet.empty() && !m.reqClose,
              "「应用」：用这套并回列表，不会马上换装（%s，%s）", cfg.activeSet.c_str(), PageName(ui::DebugPage()));

        cfg.food = 0;
        cfg.activeSet.clear();                   // 套装里的猫饭会盖过全局的，先不用套装
        ui::DebugGo(4, 0);
        for (int i = 0; i < 4; ++i) Frame();
        Press(ImGuiKey_GamepadDpadUp);
        Press(ImGuiKey_GamepadFaceDown);
        CHECK(ui::DebugPage() == 5 && cfg.food == 0, "猫饭列表第一行就是猫饭：点进编辑页，还没选它（%s）",
              PageName(ui::DebugPage()));
        auto toButtons = [&](ImGuiKey side) {     // 五排档位、三个技能、删除 → 底部固定的一排：左「保存」右「应用」
            for (int i = 0; i < 9; ++i) Press(ImGuiKey_GamepadDpadDown);
            Press(ImGuiKey_GamepadDpadRight);
            if (side == ImGuiKey_GamepadDpadLeft) Press(side);
        };
        cfg.foods[cfg.FoodIds()[0]].attack = 1;
        toButtons(ImGuiKey_GamepadDpadLeft);
        CHECK(!ui::DebugSidebarFocused(), "底下一排往左：停在「保存」，没跑进侧栏");
        m.reqSave = m.reqEat = false;
        Press(ImGuiKey_GamepadFaceDown);
        CHECK(ui::DebugPage() == 4 && cfg.food == 0 && m.reqSave && !m.reqEat, "「保存」：回列表，不应用（%d，%s）", cfg.food,
              PageName(ui::DebugPage()));
        Press(ImGuiKey_GamepadDpadUp);
        Press(ImGuiKey_GamepadFaceDown);
        toButtons(ImGuiKey_GamepadDpadRight);
        Press(ImGuiKey_GamepadFaceDown);
        CHECK(ui::DebugPage() == 4 && cfg.food == foodBefore && m.reqEat && m.reqSave, "「应用」：每次进任务都吃这份（%d，%s）", cfg.food,
              PageName(ui::DebugPage()));
        m.reqEat = false;
        ui::DebugGo(5, cfg.food);
        for (int i = 0; i < 4; ++i) Frame();
        toButtons(ImGuiKey_GamepadDpadRight);
        Press(ImGuiKey_GamepadFaceDown);
        CHECK(ui::DebugPage() == 4 && cfg.food == 0 && !m.reqEat && m.reqSave, "已应用的那份，按钮是「取消应用」：之后不再写（%d）", cfg.food);
        cfg.food = foodBefore;
        cfg.activeSet = setBefore;

        // 当前套装里绑了猫饭：在猫饭页应用另一份，只改平时进任务吃的，套装里的不能动（玩家反馈：套装里的被替换掉）
        {
            const Config saved = cfg;
            for (const int bound : {1, kFoodCurrent}) {
                cfg = saved;
                cfg.foods[2] = FoodPreset();
                cfg.foodOrder = {1, 2};
                for (auto& s : cfg.sets) if (s.name == cfg.activeSet) s.food = bound;
                cfg.sets.push_back(LoadoutSet());
                cfg.sets.back().name = "别的套装";
                cfg.sets.back().food = 1;
                m.reqSave = m.reqEat = false;
                ui::DebugGo(5, 2);               // 猫饭 2 的编辑页
                for (int i = 0; i < 4; ++i) Frame();
                toButtons(ImGuiKey_GamepadDpadRight);
                Press(ImGuiKey_GamepadFaceDown);
                CHECK(ui::DebugPage() == 4 && m.reqSave && m.reqEat && cfg.food == 2, "套装绑着猫饭（%d），猫饭页应用另一份：平时进任务吃新的（%d，%s）",
                      bound, cfg.food, PageName(ui::DebugPage()));
                CHECK(cfg.activeSet == setBefore && cfg.EffectiveFood() == bound && cfg.sets.back().food == 1,
                      "套装里的猫饭没被改掉，重开时还是吃它（%d）", cfg.EffectiveFood());
                for (int i = 0; i < 3; ++i) Frame();
            }
            m.reqEat = false;
            cfg = saved;
            m.reqSave = false;
        }

        // 套装编辑页的下拉第一项是「不更换」
        LoadoutSet* mila = const_cast<LoadoutSet*>(cfg.FindSet("米拉"));
        const std::string equipBefore = mila ? mila->equip : std::string();
        ui::DebugGo(3, 0);
        for (int i = 0; i < 4; ++i) Frame();
        Press(ImGuiKey_GamepadFaceDown);          // 打开装备套装下拉，焦点在当前项（测试里没有游戏套装，就是「不更换」）
        Press(ImGuiKey_GamepadFaceDown);
        CHECK(mila && mila->equip.empty() && ui::DebugPage() == 3, "装备套装下拉选「不更换」：清空（原来「%s」）", equipBefore.c_str());
        if (mila) mila->equip = equipBefore;
        m.reqSave = false;
    }

    // 下拉选项里按 B：只关下拉，不退页
    {
        ui::OnOpen(m);
        for (int i = 0; i < 4; ++i) Frame();
        ui::DebugGo(3, 0);
        for (int i = 0; i < 4; ++i) Frame();
        Press(ImGuiKey_GamepadFaceDown);          // 焦点默认在「装备套装」，A 打开下拉
        CHECK(ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId), "套装编辑页按 A：打开装备套装的下拉");
        Press(ImGuiKey_GamepadFaceRight);
        CHECK(!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) && ui::DebugPage() == 3,
              "下拉里按 B：关掉下拉，还在套装编辑页（%s）", PageName(ui::DebugPage()));
        Press(ImGuiKey_GamepadFaceRight);
        CHECK(ui::DebugPage() == 2, "再按 B：才回套装列表（%s）", PageName(ui::DebugPage()));
    }

    // 搜任务：拼音、首字母、混着打、多音字、ID 开头
    {
        const QuestInfo* q = gamedata::FindQuest(66845);   // 传说中的黑龙
        const QuestInfo* w = gamedata::FindQuest(66846);   // 最后的白骑士
        CHECK(q && w, "找到两个任务");
        if (q && w) {
            const char* yes[] = {"heilong", "hl", "HeiLong", "hlong", "heil", "chuanshuo", "cszdhl", "zhongdehei", "zhuanshuo",
                                 "chuan shuo", "668", "66845", "黑龙"};
            for (const char* n : yes) CHECK(gamedata::QuestMatches(*q, n), "「传说中的黑龙」能用「%s」搜到", n);
            const char* no[] = {"bailong", "hlz", "66846", "白", "xyz"};
            for (const char* n : no) CHECK(!gamedata::QuestMatches(*q, n), "「传说中的黑龙」用「%s」搜不到", n);
            CHECK(gamedata::QuestMatches(*w, "bqs") && gamedata::QuestMatches(*w, "zuihou"), "「最后的白骑士」：bqs、zuihou");
        }
    }

    // 任务选「原地换装」：全局列表「当前任务」下面一行；选了之后主页的大按钮就是原地套用
    {
        const int questBefore = cfg.questId;
        const std::string setBefore = cfg.activeSet;
        cfg.activeSet.clear();                    // 套装里的任务会盖过全局的，先不用套装
        cfg.questId = 0;                          // 焦点会落在「当前任务」上
        ui::OnOpen(m);
        for (int i = 0; i < 4; ++i) Frame();
        ui::DebugGo(1, 0);
        for (int i = 0; i < 4; ++i) Frame();
        Press(ImGuiKey_GamepadDpadDown);          // 当前任务 → 原地换装
        Press(ImGuiKey_GamepadFaceDown);
        CHECK(cfg.questId == kQuestNone && ui::DebugPage() == 0 && m.reqSave,
              "换任务里选「原地换装」：全局任务 = %d，回到主页（%s）", cfg.questId, PageName(ui::DebugPage()));
        CHECK(cfg.EffectiveQuest() == kQuestNone, "实际任务 =「无」");
        m.reqSave = false;
        Press(ImGuiKey_GamepadFaceDown);
        CHECK(m.reqRestart && m.reqClose, "主页按 A：照样发「重开」请求（选了「无」时主循环那边只原地套用）");
        m.reqRestart = m.reqClose = false;

        // 套装里也能选「无」，它会盖过全局的
        cfg.questId = 66845;
        cfg.activeSet = setBefore;
        LoadoutSet* mila = const_cast<LoadoutSet*>(cfg.FindSet(setBefore));
        if (mila) {
            const int setQuest = mila->quest;
            mila->quest = kQuestNone;
            CHECK(cfg.EffectiveQuest() == kQuestNone, "套装里的任务是「无」：实际任务也是「无」");
            mila->quest = setQuest;
        }
        cfg.questId = questBefore;
        cfg.activeSet = setBefore;
    }

    // 猫饭改名：名字框打字时要输入法，打完存进配置；清空就回到「猫饭 编号」
    {
        const int fid = cfg.foods.begin()->first;
        const std::string nameBefore = cfg.foods[fid].name;
        ui::OnOpen(m);
        for (int i = 0; i < 4; ++i) Frame();
        CHECK(!m.wantIme, "平时面板里不要输入法");
        ui::DebugGo(5, fid);
        for (int i = 0; i < 4; ++i) Frame();
        ui::DebugFocusName();
        Frame();
        Frame();
        CHECK(m.wantIme, "名字框在打字：要输入法（能打中文）");
        ImGui::GetIO().AddInputCharactersUTF8("黑龙;饭");
        Frame();
        Frame();
        CHECK(cfg.foods[fid].name == "黑龙饭" && m.reqSave, "打「黑龙;饭」：存成「%s」（分号是配置文件的注释符，不收）",
              cfg.foods[fid].name.c_str());
        CHECK(cfg.FoodName(fid) == "黑龙饭", "列表、主页、套装里显示的名字跟着变（%s）", cfg.FoodName(fid).c_str());
        Press(ImGuiKey_Enter);
        CHECK(!m.wantIme && ui::DebugPage() == 5, "回车：打完了，不再要输入法，还在猫饭编辑页（%s）", PageName(ui::DebugPage()));
        ui::DebugFocusName();
        Frame();
        Frame();
        for (int i = 0; i < 4; ++i) Press(ImGuiKey_Backspace);
        CHECK(cfg.foods[fid].name.empty() && cfg.FoodName(fid) == "猫饭 " + std::to_string(fid),
              "删光：回到默认名「%s」", cfg.FoodName(fid).c_str());
        Press(ImGuiKey_Enter);
        cfg.foods[fid].name = nameBefore;
        m.reqSave = false;
    }

    // 套装改名：打完才生效；正在用的那套改了名，「重开时套用」跟着改；空的、重名的不改
    {
        const int idx = ActiveIndex(cfg);
        CHECK(idx >= 0, "测试配置里有正在用的套装");
        if (idx >= 0) {
            const std::string oldName = cfg.sets[idx].name;
            LoadoutSet other;
            other.name = "别的套装";
            cfg.sets.push_back(other);
            ui::OnOpen(m);
            for (int i = 0; i < 4; ++i) Frame();
            ui::DebugGo(3, idx);
            for (int i = 0; i < 4; ++i) Frame();
            ui::DebugFocusName();
            Frame();
            Frame();
            CHECK(m.wantIme, "套装名字框在打字：要输入法");
            const std::string renamed = "新套装名";
            for (int i = 0; i < 12; ++i) Press(ImGuiKey_Backspace);   // 获得焦点时原名是全选的，删一下就空了，多删几下也没事
            ImGui::GetIO().AddInputCharactersUTF8(renamed.c_str());
            Frame();
            Frame();
            CHECK(cfg.sets[idx].name == oldName, "打字中：还没改名（%s）", cfg.sets[idx].name.c_str());
            Press(ImGuiKey_Enter);
            CHECK(cfg.sets[idx].name == renamed && cfg.activeSet == renamed && m.reqSave && !m.wantIme,
                  "回车：改成「%s」，重开时套用的也跟着改（%s）", cfg.sets[idx].name.c_str(), cfg.activeSet.c_str());
            m.reqSave = false;

            // 删光再回车：不能为空，不改，框里退回原名
            ui::DebugFocusName();
            Frame();
            Frame();
            for (int i = 0; i < 12; ++i) Press(ImGuiKey_Backspace);
            CHECK(ui::DebugNameWarn() == "名字不能为空", "删光：提示「%s」", ui::DebugNameWarn().c_str());
            Press(ImGuiKey_Enter);
            CHECK(cfg.sets[idx].name == renamed && !m.reqSave, "空着回车：不改，还叫「%s」", cfg.sets[idx].name.c_str());

            // 和别的套装重名：不改
            ui::DebugFocusName();
            Frame();
            Frame();
            for (int i = 0; i < 12; ++i) Press(ImGuiKey_Backspace);
            ImGui::GetIO().AddInputCharactersUTF8("别的套装");
            Frame();
            Frame();
            CHECK(ui::DebugNameWarn().find("别的套装") != std::string::npos, "打成别的套装的名字：提示「%s」",
                  ui::DebugNameWarn().c_str());
            Press(ImGuiKey_Enter);
            CHECK(cfg.sets[idx].name == renamed && cfg.sets.back().name == "别的套装" && cfg.activeSet == renamed,
                  "重名回车：两套都没动（%s / %s）", cfg.sets[idx].name.c_str(), cfg.sets.back().name.c_str());
            for (int i = 0; i < 3; ++i) Frame();
            CHECK(!ui::DebugNameWarn().empty(), "没改成：提示留着，说明为什么");
            ui::DebugGo(2, 0);
            Frame();
            CHECK(ui::DebugNameWarn().empty(), "离开这页：提示收起");

            cfg.sets.pop_back();
            cfg.sets[idx].name = oldName;
            cfg.activeSet = oldName;
            m.reqSave = false;
        }
    }

    // 套装编辑页「原地换上这套」：设成当前套装，请求原地换装并关面板
    {
        const int idx = ActiveIndex(cfg);
        const std::string before = cfg.activeSet;
        LoadoutSet other;
        other.name = "第二套";
        cfg.sets.push_back(other);
        ui::OnOpen(m);
        for (int i = 0; i < 4; ++i) Frame();
        ui::DebugGo(3, (int)cfg.sets.size() - 1);
        for (int i = 0; i < 4; ++i) Frame();
        // 焦点在「装备套装」，往下：道具套装、联动快捷栏、猫饭、任务、原地换上
        for (int i = 0; i < 5; ++i) Press(ImGuiKey_GamepadDpadDown);
        Press(ImGuiKey_GamepadFaceDown);
        CHECK(cfg.activeSet == "第二套" && m.reqApplySet == "第二套" && m.reqClose && m.reqSave,
              "按「原地换上这套」：设成当前套装、请求原地换装、关面板（active=%s, apply=%s）", cfg.activeSet.c_str(),
              m.reqApplySet.c_str());
        m.reqApplySet.clear();
        m.reqClose = m.reqSave = false;
        cfg.sets.pop_back();
        cfg.activeSet = before;
        (void)idx;
    }

    // 排序：手柄选中一行按 LB / RB 上下挪，焦点跟着它；键盘 Ctrl + 上下；鼠标按住拖
    {
        const std::vector<LoadoutSet> setsBefore = cfg.sets;
        const std::string activeBefore = cfg.activeSet;
        cfg.sets.clear();
        for (const char* n : {"甲", "乙", "丙"}) { LoadoutSet s; s.name = n; cfg.sets.push_back(s); }
        cfg.activeSet = "甲";
        ui::OnOpen(m);
        for (int i = 0; i < 4; ++i) Frame();
        ui::DebugGo(2, 0);
        for (int i = 0; i < 4; ++i) Frame();                 // 焦点在正在用的「甲」上
        Press(ImGuiKey_GamepadR1);
        Press(ImGuiKey_GamepadR1);
        CHECK(cfg.sets[0].name == "乙" && cfg.sets[1].name == "丙" && cfg.sets[2].name == "甲" && m.reqSave,
              "「甲」按两下 RB：乙 丙 甲（%s %s %s）", cfg.sets[0].name.c_str(), cfg.sets[1].name.c_str(),
              cfg.sets[2].name.c_str());
        Press(ImGuiKey_GamepadR1);
        CHECK(cfg.sets[2].name == "甲", "已经在最底下：再按 RB 不动");
        Press(ImGuiKey_GamepadL1);
        CHECK(cfg.sets[0].name == "乙" && cfg.sets[1].name == "甲" && cfg.sets[2].name == "丙",
              "焦点一直跟着「甲」：LB 把它往上挪一格（%s %s %s）", cfg.sets[0].name.c_str(), cfg.sets[1].name.c_str(),
              cfg.sets[2].name.c_str());
        cfg.activeSet = "丙";
        Press(ImGuiKey_GamepadFaceDown);
        CHECK(ui::DebugPage() == 2 && cfg.activeSet == "甲", "挪完按 A：照常换成它（%s，%s）", cfg.activeSet.c_str(), PageName(ui::DebugPage()));
        // 键盘 Ctrl + 下
        cfg.sets.clear();
        for (const char* n : {"甲", "乙", "丙"}) { LoadoutSet s; s.name = n; cfg.sets.push_back(s); }
        ui::DebugGo(2, 0);
        for (int i = 0; i < 4; ++i) Frame();
        ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
        Press(ImGuiKey_DownArrow);
        ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, false);
        Frame();
        CHECK(cfg.sets[0].name == "乙" && cfg.sets[1].name == "甲", "Ctrl+下：「甲」往下挪一格（%s %s %s）", cfg.sets[0].name.c_str(),
              cfg.sets[1].name.c_str(), cfg.sets[2].name.c_str());

        // 鼠标：按住第一行拖到第三行再松开 = 挪过去，松开不算点了它；单击一行照常换
        {
            cfg.sets.clear();
            for (const char* n : {"甲", "乙", "丙"}) { LoadoutSet s; s.name = n; cfg.sets.push_back(s); }
            ui::DebugGo(2, 0);
            for (int i = 0; i < 4; ++i) Frame();
            float x0, y0, x2, y2;
            const bool rows = ui::DebugRowCenter(0, x0, y0) && ui::DebugRowCenter(2, x2, y2);
            cfg.activeSet = "乙";
            CHECK(rows, "拿到列表各行的位置");
            ImGuiIO& io = ImGui::GetIO();
            io.AddMousePosEvent(x0, y0);
            Frame();
            io.AddMouseButtonEvent(0, true);
            Frame();
            for (int k = 1; k <= 12; ++k) {                // 慢慢往下拖到第三行
                io.AddMousePosEvent(x0, y0 + (y2 - y0) * k / 12.0f);
                Frame();
            }
            io.AddMouseButtonEvent(0, false);
            Frame();
            Frame();
            CHECK(cfg.sets[2].name == "甲" && ui::DebugPage() == 2 && cfg.activeSet == "乙", "鼠标把「甲」拖到最下面：%s %s %s，松开没换成它（%s）",
                  cfg.sets[0].name.c_str(), cfg.sets[1].name.c_str(), cfg.sets[2].name.c_str(), cfg.activeSet.c_str());
            // 按住往旁边拖（拖到铅笔上）：不挪
            ui::DebugRowCenter(1, x2, y2);
            io.AddMousePosEvent(x2, y2);
            Frame();
            io.AddMouseButtonEvent(0, true);
            Frame();
            for (int k = 1; k <= 8; ++k) { io.AddMousePosEvent(x2 + 40.0f * k, y2 - 2); Frame(); }
            io.AddMouseButtonEvent(0, false);
            Frame();
            Frame();
            CHECK(cfg.sets[1].name == "丙" && cfg.activeSet == "乙" && ui::DebugPage() == 2, "按住往旁边拖：顺序不变，也不换（%s %s %s）",
                  cfg.sets[0].name.c_str(), cfg.sets[1].name.c_str(), cfg.sets[2].name.c_str());
            float x1, y1;
            ui::DebugRowCenter(1, x1, y1);
            io.AddMousePosEvent(x1, y1);
            Frame();
            io.AddMouseButtonEvent(0, true);
            Frame();
            io.AddMouseButtonEvent(0, false);
            Frame();
            Frame();
            CHECK(ui::DebugPage() == 2 && cfg.activeSet == cfg.sets[1].name, "单击一行（没拖）：换成它（%s）", cfg.activeSet.c_str());
            io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
            Frame();
        }
        cfg.sets = setsBefore;
        cfg.activeSet = activeBefore;
        m.reqSave = false;

        // 猫饭：挪完记进顺序表
        const std::map<int, FoodPreset> foodsBefore = cfg.foods;
        const int foodBefore = cfg.food;
        cfg.foods.clear();
        cfg.foods[1].hp = 1;
        cfg.foods[2].hp = 2;
        cfg.foods[3].hp = 3;
        cfg.foodOrder.clear();
        cfg.food = 3;
        cfg.activeSet.clear();                               // 套装里的猫饭会盖过全局的
        ui::OnOpen(m);
        for (int i = 0; i < 4; ++i) Frame();
        ui::DebugGo(4, 0);
        for (int i = 0; i < 4; ++i) Frame();                 // 焦点在正在吃的 3 上
        Press(ImGuiKey_GamepadL1);
        Press(ImGuiKey_GamepadL1);
        CHECK(cfg.FoodIds() == std::vector<int>({3, 1, 2}) && m.reqSave, "猫饭 3 挪到最上面：顺序 3,1,2");
        cfg.foods = foodsBefore;
        cfg.food = foodBefore;
        cfg.activeSet = activeBefore;
        cfg.foodOrder.clear();
        m.reqSave = false;
    }

    // 删除确认卡片：焦点默认在「取消」，A 不会误删；B 只关卡片不退页；往右到「删除」按 A 才删
    {
        LoadoutSet extra;
        extra.name = "要删的";
        cfg.sets.push_back(extra);
        const int idx = (int)cfg.sets.size() - 1;
        ui::OnOpen(m);
        for (int i = 0; i < 4; ++i) Frame();
        ui::DebugGo(3, idx);
        for (int i = 0; i < 4; ++i) Frame();
        ui::DebugOpenDelete();
        for (int i = 0; i < 3; ++i) Frame();
        CHECK(ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId), "弹出删除确认");
        Press(ImGuiKey_GamepadFaceDown);
        CHECK(!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) && cfg.FindSet("要删的") && ui::DebugPage() == 3,
              "直接按 A：焦点在「取消」，关掉卡片，没删（%s）", PageName(ui::DebugPage()));
        ui::DebugOpenDelete();
        for (int i = 0; i < 3; ++i) Frame();
        Press(ImGuiKey_GamepadFaceRight);
        CHECK(!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) && cfg.FindSet("要删的") && ui::DebugPage() == 3,
              "按 B：只关卡片，没删，还在编辑页（%s）", PageName(ui::DebugPage()));
        Press(ImGuiKey_GamepadFaceRight);
        CHECK(ui::DebugPage() == 2, "卡片关了再按 B：才回套装列表（%s）", PageName(ui::DebugPage()));
        ui::DebugGo(3, idx);
        for (int i = 0; i < 4; ++i) Frame();
        ui::DebugOpenDelete();
        for (int i = 0; i < 3; ++i) Frame();
        Press(ImGuiKey_GamepadDpadRight);
        Press(ImGuiKey_GamepadFaceDown);
        CHECK(!cfg.FindSet("要删的") && ui::DebugPage() == 2 && m.reqSave, "往右到「删除」按 A：删掉，回套装列表（%s）",
              PageName(ui::DebugPage()));
        m.reqSave = false;

        // 删除确认开着时关了面板（不再画帧），再打开：弹窗要已经关了，B 键照常能用
        LoadoutSet extra2;
        extra2.name = "关面板时开着确认";
        cfg.sets.push_back(extra2);
        ui::DebugGo(3, (int)cfg.sets.size() - 1);
        for (int i = 0; i < 4; ++i) Frame();
        ui::DebugOpenDelete();
        for (int i = 0; i < 3; ++i) Frame();
        CHECK(ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId), "（又弹出删除确认）");
        ui::OnOpen(m);   // 面板关了又开：回主页
        for (int i = 0; i < 3; ++i) Frame();
        CHECK(!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) && ui::DebugPage() == 0, "重开面板：上次没关的确认卡片已经关掉");
        ui::DebugGo(2, 0);
        for (int i = 0; i < 3; ++i) Frame();
        Press(ImGuiKey_GamepadFaceRight);
        CHECK(ui::DebugPage() == 0, "B 键照常能用（套装列表按 B 回主页：%s）", PageName(ui::DebugPage()));
        cfg.sets.pop_back();
    }

    // 「只重置回据点」快捷键：设置页第三行，能录
    {
        ui::OnOpen(m);
        for (int i = 0; i < 4; ++i) Frame();
        const std::string before = cfg.hkResetOnly;
        ui::DebugStartCapture(m, 2, true);
        Hold(0);
        Hold(XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER | XINPUT_GAMEPAD_BACK);
        Hold(0);
        CHECK(cfg.hkResetOnly == "LB+RB+View" && !m.capturing, "录「只重置回据点」：%s", cfg.hkResetOnly.c_str());
        cfg.hkResetOnly = before;
        m.reqSave = false;
    }

    // 快捷键格子上的清除按钮：选中时直接按 X，鼠标点垃圾桶；打开面板的最后一个键不给清
    {
        ImGuiIO& io = ImGui::GetIO();
        const std::string r0 = cfg.hkRestart, p0 = cfg.hkPanel;
        const bool ps0 = cfg.psPad;
        cfg.hkRestart = "LB+RB+LT+RT | F9";
        cfg.hkPanel = "View+Menu";
        ui::OnOpen(m);
        for (int i = 0; i < 4; ++i) Frame();
        auto toChip = [&](int row) {              // 设置页：语言按钮 → 三个重开方式、出发位置、不透明度、手柄按键 → 快捷键
            ui::OnOpen(m);                        // 先回主页：设置页滚动的位置复位
            for (int i = 0; i < 4; ++i) Frame();
            ui::DebugGo(6, 0);
            for (int i = 0; i < 4; ++i) Frame();
            Press(ImGuiKey_GamepadDpadUp);
            for (int i = 0; i < 7 + row; ++i) Press(ImGuiKey_GamepadDpadDown);
        };
        float x, y;
        toChip(0);
        CHECK(ui::DebugClearCenter(x, y), "手柄选中「重开」那格：显示清除按钮");
        m.reqSave = false;
        Press(ImGuiKey_GamepadFaceLeft);
        CHECK(cfg.hkRestart == "F9" && m.reqSave && !m.capturing, "按 X：手柄那组清掉，键盘那组留着（%s）", cfg.hkRestart.c_str());
        CHECK(!ui::DebugClearCenter(x, y), "清掉之后：没有清除按钮");
        toChip(2);
        CHECK(!ui::DebugClearCenter(x, y), "打开面板只剩一个键：不显示清除按钮");
        Press(ImGuiKey_GamepadFaceLeft);
        CHECK(cfg.hkPanel == "View+Menu", "按 X 也清不掉（%s）", cfg.hkPanel.c_str());

        cfg.hkRestart = "LB+RB+LT+RT | F9";
        toChip(0);
        const bool got = ui::DebugClearCenter(x, y);
        io.AddMousePosEvent(x, y);
        Frame();
        Frame();
        const bool still = ui::DebugClearCenter(x, y);   // 鼠标一动就不带键名了，按钮变窄
        io.AddMousePosEvent(x, y);
        Frame();
        io.AddMouseButtonEvent(0, true);
        Frame();
        io.AddMouseButtonEvent(0, false);
        Frame();
        Frame();
        CHECK(got && still && cfg.hkRestart == "F9" && !m.capturing, "鼠标点垃圾桶：清掉，没有变成录键（%s）", cfg.hkRestart.c_str());
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        Frame();
        cfg.hkRestart = r0;
        cfg.hkPanel = p0;
        cfg.psPad = ps0;
        m.reqSave = false;
    }

    // 界面语言
    {
        const QuestInfo* q = gamedata::FindQuest(66845);   // 传说中的黑龙 / Fade to Black / 伝説の黒龍
        const std::string en = q->en, ja = q->ja;
        SetLang(Lang::En);
        std::string upper = en;
        for (char& ch : upper) ch = (char)std::toupper((unsigned char)ch);
        CHECK(gamedata::QuestMatches(*q, en) && gamedata::QuestMatches(*q, upper) && gamedata::QuestMatches(*q, en.substr(2, 5)),
              "英文界面：用英文名搜，不分大小写（%s）", en.c_str());
        CHECK(!gamedata::QuestMatches(*q, "heilong") && gamedata::QuestMatches(*q, "黑龙") && gamedata::QuestMatches(*q, "668"),
              "英文界面：不认拼音，中文名和 ID 照样能搜");
        SetLang(Lang::Ja);
        CHECK(gamedata::QuestMatches(*q, ja) && !gamedata::QuestMatches(*q, "黑龙") && gamedata::QuestMatches(*q, "668"),
              "日文界面：用日文名和 ID 搜（%s）", ja.c_str());
        CHECK(std::string(gamedata::FoodSkillNameOf(32)) == "ネコのド根性", "技能名跟着变（%s）", gamedata::FoodSkillNameOf(32));

        // 面板底部显示最近一条提示：三种语言都去掉前面的插件名
        for (Lang l : {Lang::En, Lang::Ja, Lang::Zh}) {
            SetLang(l);
            Say(Str::ChatApplied, "米拉");
            CHECK(LastChat(60000) == TF(Str::ChatApplied, "米拉"), "%s：面板底部的提示（%s）", LangCode(l), LastChat(60000).c_str());
        }

        // 三种语言来回切，每一页都画几帧；切语言不能丢焦点、不能换页
        for (Lang l : {Lang::En, Lang::Ja, Lang::Zh, Lang::Ja, Lang::Zh}) {
            SetLang(l);
            for (int pg : {0, 1, 2, 4, 6}) {
                ui::DebugGo(pg, 0);
                for (int i = 0; i < 4; ++i) Frame();
                if (ui::DebugPage() != pg || !ImGui::GetIO().Fonts->Fonts.Size) { CHECK(false, "%s：第 %d 页", LangCode(l), pg); }
            }
            CHECK(ImGui::GetIO().Fonts->Fonts.Size <= 5, "%s：各页都画得出来，字体没有重复加载（%d 个）", LangCode(l), ImGui::GetIO().Fonts->Fonts.Size);
        }
        // 设置页标题右边的语言按钮：进页往上就到，A 打开列表
        const bool resetBefore = cfg.reset, acceptBefore = cfg.acceptOnly;
        cfg.reset = cfg.acceptOnly = false;
        auto toLang = [&] {
            ui::DebugGo(6, 0);
            for (int i = 0; i < 4; ++i) Frame();
            Press(ImGuiKey_GamepadDpadUp);
            Press(ImGuiKey_GamepadFaceDown);
        };
        const char* const want[] = {"en", "ja", "zh"};
        for (int k = 0; k < 3; ++k) {
            const std::string before = cfg.language;
            m.reqSave = false;
            toLang();
            const bool opened = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
            for (int i = 0; i < (k < 2 ? 1 : 2); ++i) Press(k < 2 ? ImGuiKey_GamepadDpadDown : ImGuiKey_GamepadDpadUp);
            Press(ImGuiKey_GamepadFaceDown);
            CHECK(opened && cfg.language == want[k] && m.reqSave && cfg.language == LangCode(CurLang()) && ui::DebugPage() == 6 &&
                      !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId),
                  "设置页往上、A、选一种：马上生效并存盘，还在设置页（%s → %s）", before.c_str(), cfg.language.c_str());
        }
        m.reqSave = false;
        toLang();
        Press(ImGuiKey_GamepadFaceRight);
        CHECK(!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) && ui::DebugPage() == 6 && cfg.language == "zh" && !m.reqSave,
              "语言列表里按 B：只关列表，不换语言、不退页");
        Press(ImGuiKey_GamepadDpadDown);
        Press(ImGuiKey_GamepadDpadDown);
        Press(ImGuiKey_GamepadFaceDown);
        CHECK(cfg.reset && !cfg.acceptOnly, "从语言按钮往下：回到「重开方式」，一行一行走（第二行）");
        cfg.reset = resetBefore;
        cfg.acceptOnly = acceptBefore;
        SetLang(Lang::Zh);
        cfg.language = "zh";
        m.reqSave = false;

        // 出发位置：三个重开方式下面一行，左「营地」右「翼龙」
        const bool wyvernBefore = cfg.wyvern;
        cfg.wyvern = false;
        ui::DebugGo(6, 0);
        for (int i = 0; i < 4; ++i) Frame();
        Press(ImGuiKey_GamepadDpadUp);
        for (int i = 0; i < 4; ++i) Press(ImGuiKey_GamepadDpadDown);
        Press(ImGuiKey_GamepadDpadRight);
        Press(ImGuiKey_GamepadFaceDown);
        const bool toWyvern = cfg.wyvern && m.reqSave;
        Press(ImGuiKey_GamepadDpadLeft);
        Press(ImGuiKey_GamepadFaceDown);
        CHECK(toWyvern && !cfg.wyvern && !ui::DebugSidebarFocused(), "出发位置：右边「翼龙」、左边「营地」，各按一下 A 就换");
        cfg.wyvern = wyvernBefore;
        m.reqSave = false;

        // 手柄按键的叫法：三个重开方式、出发位置、不透明度，下一行就是它
        ui::DebugGo(6, 0);
        for (int i = 0; i < 4; ++i) Frame();
        Press(ImGuiKey_GamepadDpadUp);
        for (int i = 0; i < 6; ++i) Press(ImGuiKey_GamepadDpadDown);
        const std::string hk = cfg.hkRestart;
        Press(ImGuiKey_GamepadDpadRight);
        Press(ImGuiKey_GamepadFaceDown);
        CHECK(cfg.psPad && m.reqSave && ui::DebugPage() == 6 && cfg.hkRestart == hk, "手柄按键选 PlayStation：只换显示，快捷键没变（%s）", cfg.hkRestart.c_str());
        for (int pg : {0, 1, 2, 4, 6}) {
            ui::DebugGo(pg, 0);
            for (int i = 0; i < 4; ++i) Frame();
        }
        ui::DebugStartCapture(m, 1, true);
        Hold(0);
        Hold(XINPUT_GAMEPAD_BACK | XINPUT_GAMEPAD_A);
        Hold(0);
        CHECK(cfg.hkPanel.find("A+View") == 0, "按 PlayStation 显示时录键：存的还是 Xbox 的写法（%s）", cfg.hkPanel.c_str());
        cfg.hkPanel = "View+Menu | Insert";
        cfg.psPad = false;
        m.reqSave = false;
    }

    // 设置最下面的「更新到最新版」
    {
        using updater::State;
        auto pressUpdate = [&](State st) {
            m.update.state = st;
            m.reqUpdate = false;
            ui::DebugGo(6, 0);
            for (int i = 0; i < 4; ++i) Frame();
            for (int i = 0; i < 20; ++i) Press(ImGuiKey_GamepadDpadDown);   // 一路按到底，最后一个就是它
            Press(ImGuiKey_GamepadFaceDown);
            return m.reqUpdate;
        };
        CHECK(pressUpdate(State::Idle) && ui::DebugPage() == 6, "手柄按到底、按 A：请求更新");
        CHECK(pressUpdate(State::Latest) && pressUpdate(State::Failed), "已是最新版、上次失败：可以再点");
        CHECK(!pressUpdate(State::Checking) && !pressUpdate(State::Downloading) && !pressUpdate(State::Done), "正在更新、已经更新好：再点没反应");
        m.update = updater::Status();
        m.reqUpdate = false;
    }

    // 点版本号出来的小彩蛋：只画图，不碰别的
    {
        ImGuiIO& io = ImGui::GetIO();
        auto click = [&](float x, float y) {
            io.AddMousePosEvent(x, y); Frame();
            io.AddMouseButtonEvent(0, true); Frame();
            io.AddMouseButtonEvent(0, false); Frame();
        };
        const Lang keep = CurLang();
        for (Lang l : {Lang::En, Lang::Ja, Lang::Zh}) {
            SetLang(l);
            {
                #include "../src/pixelfont.inc"
                std::string miss;
                for (const char* c = T(Str::EggFollow); *c;) {
                    int n = 1;
                    while ((c[n] & 0xC0) == 0x80) ++n;
                    const std::string one(c, n);
                    if (std::none_of(std::begin(kPixelFont), std::end(kPixelFont), [&](const PixelGlyph& g) { return one == g.ch; })) miss += one;
                    c += n;
                }
                CHECK(miss.empty(), "%s：彩蛋那句话的字都画了%s", LangCode(l), miss.c_str());
            }
            ui::OnOpen(m);
            ui::DebugGo(6, 0);
            for (int i = 0; i < 4; ++i) Frame();
            io.AddMousePosEvent(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f);
            for (int i = 0; i < 40; ++i) { io.AddMouseWheelEvent(0, -3); Frame(); }
            float x = 0, y = 0, gl = 0, gr = 0;
            const bool have = ui::DebugVersionCenter(x, y);
            m.reqSave = m.reqUpdate = m.reqClose = m.reqRestart = false;
            CHECK(have && !ui::DebugEgg(), "%s：没点版本号时什么都没有", LangCode(l));
            click(x + 260, y);
            CHECK(!ui::DebugEgg(), "点版本号旁边的空白：没反应");
            const float h = PanelH();
            click(x, y);
            CHECK(ui::DebugEgg(), "点版本号：彩蛋出来");
            for (int i = 0; i < 90; ++i) Frame();
            const bool on = ui::DebugEgg(&gl, &gr);
            CHECK(on && gl >= 0 && gr >= 0, "那行字不超出左边、不压住版本号（余 %.0f、%.0f 像素）", gl, gr);
            click(x, y);
            for (int i = 0; i < 180; ++i) Frame();
            CHECK(ui::DebugEgg() && PanelH() == h, "再点一下：多待一会儿，面板高度不变");
            for (int i = 0; i < 200; ++i) Frame();
            CHECK(!ui::DebugEgg(), "过几秒自己收走");
            CHECK(ui::DebugPage() == 6 && !m.reqSave && !m.reqUpdate && !m.reqClose && !m.reqRestart, "没有存盘、更新、关面板、重开这些请求");
            click(x, y);
            ui::OnOpen(m);
            Frame();
            CHECK(!ui::DebugEgg(), "关掉面板再打开：不会接着放");
            io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
            Frame();
        }
        SetLang(keep);
    }

    // 主页的「重开」按 A
    ui::OnOpen(m);
    for (int i = 0; i < 4; ++i) Frame();
    Press(ImGuiKey_GamepadFaceDown);
    CHECK(m.reqRestart && m.reqClose, "主页直接按 A：重开并关面板");

    ImGui_ImplDX11_Shutdown();
    ImGui::DestroyContext();
    std::printf("\n%s（%d 项失败）\n", g_fail ? "有失败" : "全部通过", g_fail);
    return g_fail ? 1 : 0;
}
