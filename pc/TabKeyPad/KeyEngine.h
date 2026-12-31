#pragma once
#include "Layout.h"
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

// タブレットの押下と解放をキー入力へ変換する。時刻は呼び出し側がミリ秒で渡す
class KeyEngine
{
public:
    static constexpr int64_t PAIR_WAIT = 80;      // UP/DOWNの同時押しとみなす時間
    static constexpr int64_t LONG_PRESS = 500;    // 長押しの別機能が働く時間
    static constexpr int64_t REPEAT_DELAY = 400;
    static constexpr int64_t REPEAT_INTERVAL = 33;
    static constexpr int64_t TAP_LIMIT = 300;     // 修飾キーのタップとみなす時間

    using Sender = std::function<void(WORD vk, bool down)>;

    explicit KeyEngine(Sender sender);

    // buttonとclickは、releaseAllを呼ぶまで有効でなければならない
    void press(int touchId, const Button& button, const Binding* click, int64_t now);
    void release(int touchId, bool cancelled, int64_t now);
    void tick(int64_t now);
    void releaseAll();

    // falseにすると、修飾キーは押している間だけ効く。固定中のキーが残らないよう、先にreleaseAllを呼ぶ
    void setLatchEnabled(bool isEnabled);

    // ペンやマウスのクリックが終わったときに呼ぶ。次の1打として数える
    void pointerClicked();

    bool isTimerNeeded() const;
    bool hasActiveModifier() const;
    std::vector<WORD> latchedKeys() const;
    std::vector<WORD> lockedKeys() const;

private:
    enum class Latch
    {
        Off,
        Once,
        Locked
    };

    struct Modifier
    {
        int touches = 0;
        Latch latch = Latch::Off;
        Latch before = Latch::Off;
        bool isUsed = false;
    };

    struct Run
    {
        const Binding* binding = nullptr;
        std::vector<WORD> pressed;
        int64_t longPressAt = -1;
        int64_t repeatAt = -1;
        bool isFinished = false;
    };

    struct Touch
    {
        const Button* button = nullptr;
        int64_t startedAt = 0;
        int64_t pairLimit = -1; // 同時押しの待ち時間中だけ0以上
        std::shared_ptr<Run> run;
    };

    void begin(Touch& touch, int64_t now);
    void finish(Run& run, bool cancelled);
    void startRun(Run& run, int64_t now);
    void flushPairs(int exceptPair, int64_t now);
    void fireOnce(const std::vector<KeyStroke>& keys);
    std::vector<WORD> pressKeys(const std::vector<KeyStroke>& keys);
    void releaseKeys(const std::vector<WORD>& keys);
    void keyDown(WORD vk);
    void keyUp(WORD vk);
    void markModifiersUsed();
    void releaseLatched();
    std::vector<WORD> keysWithLatch(Latch latch) const;

    Sender sender_;
    bool isLatchEnabled_ = true;
    std::map<int, Touch> touches_;
    std::map<WORD, Modifier> modifiers_;
    std::vector<std::pair<WORD, int>> held_; // 押した順の仮想キーと押下数
};
