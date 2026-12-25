#pragma once
// ============================================================================
//  itemgate.h —— 重开时什么时候套道具套装
//
//  进任务时（场景切到 2）游戏把道具袋、弹药袋、道具箱存一份在任务状态机里（exe+1B6CE80）；用「返回据点」
//  离开任务时，场景 7 里再整份写回存档（exe+1B5B470），然后才切回场景 1。重开借的就是「返回据点」，
//  所以在旧任务里套上的道具会被写回的那一份盖掉，进新任务还是上一次出发前的道具。
//  装备不在那一份里，在旧任务里换没有影响。
//
//  现在按下重开只排队，等走到「接任务」那一步（旧任务已经退完）再套；游戏执行完套装命令之前先不接任务，
//  这样进新任务时存的那一份也是换好的。接任务之前重开就结束了（做不成、结算画面）的，不归这里管，照常马上套。
//
//  Arm / MayApply / Applied / Cancel 在插件线程里调，Hold 在游戏线程里调。
// ============================================================================

#include <atomic>
#include <cstdint>

class ItemGate {
public:
    static constexpr std::uint64_t kHoldMs = 1000;   // 最多拦这么久：套不上也要让任务接下去

    // 按了重开，有道具套装要套
    void Arm() { step_ = kWait; }
    void Cancel() { step_ = kIdle; }

    // 现在能不能套。restarting：重开流程还没走完
    bool MayApply(bool restarting) const { return !(step_ == kWait && restarting); }

    // 套过了。sent：命令已经发给游戏（空套装之类没发的是 false）
    void Applied(bool sent)
    {
        int go = kGo;
        if (sent && step_.compare_exchange_strong(go, kSent)) return;
        step_ = kIdle;
    }

    // 要接任务了：返回 true 就先别接。queued：套装命令还排着，游戏没执行
    bool Hold(std::uint64_t now, bool queued)
    {
        int s = step_;
        if (s == kIdle) return false;
        if (s == kWait) {
            since_ = now;
            step_.compare_exchange_strong(s, kGo);
            return true;
        }
        if (now - since_ < kHoldMs && (s == kGo || queued)) return true;
        step_ = kIdle;
        return false;
    }

private:
    enum { kIdle, kWait, kGo, kSent };   // 没事 / 等旧任务退完 / 可以套了 / 命令已发，等游戏执行
    std::atomic<int> step_{kIdle};
    std::uint64_t since_ = 0;            // 只在游戏线程里用
};
