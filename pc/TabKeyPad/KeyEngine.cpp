#include "KeyEngine.h"
#include <algorithm>

KeyEngine::KeyEngine(Sender sender) : sender_(std::move(sender))
{
}

void KeyEngine::press(int touchId, const Button& button, const Binding* click, int64_t now)
{
    if (touches_.contains(touchId))
    {
        release(touchId, true, now);
    }
    flushPairs(button.pairIndex, now);

    Touch touch;
    touch.button = &button;
    touch.startedAt = now;
    if (button.kind == ButtonKind::Modifier)
    {
        const WORD vk = button.binding.keys[0].vk;
        Modifier& modifier = modifiers_[vk];
        if (modifier.touches == 0)
        {
            modifier.before = modifier.latch;
            modifier.isUsed = false;
            if (modifier.latch == Latch::Off)
            {
                keyDown(vk);
            }
        }
        ++modifier.touches;
        touches_[touchId] = std::move(touch);
        return;
    }
    if (button.kind != ButtonKind::Key)
    {
        return;
    }
    if (button.pairIndex >= 0)
    {
        for (auto& [id, other] : touches_)
        {
            if (other.pairLimit >= 0 && other.button->pairIndex == button.pairIndex && other.button != &button)
            {
                // 2つがそろったので、UPとDOWNは送らずクリックにする
                other.pairLimit = -1;
                other.run = std::make_shared<Run>();
                other.run->binding = click;
                touch.run = other.run;
                startRun(*touch.run, now);
                touches_[touchId] = std::move(touch);
                return;
            }
        }
        if (click != nullptr && (!click->keys.empty() || !click->alternate.empty()))
        {
            touch.pairLimit = now + PAIR_WAIT;
            touches_[touchId] = std::move(touch);
            return;
        }
    }
    begin(touch, now);
    touches_[touchId] = std::move(touch);
}

void KeyEngine::release(int touchId, bool cancelled, int64_t now)
{
    const auto found = touches_.find(touchId);
    if (found == touches_.end())
    {
        return;
    }
    if (found->second.pairLimit >= 0)
    {
        found->second.pairLimit = -1;
        if (!cancelled)
        {
            begin(found->second, now);
        }
    }
    const Touch touch = found->second;
    if (touch.button->kind == ButtonKind::Modifier)
    {
        // 待ち時間中のUP/DOWNにも、離す前の修飾キーを効かせる
        flushPairs(-1, now);
        touches_.erase(found);
        const WORD vk = touch.button->binding.keys[0].vk;
        Modifier& modifier = modifiers_[vk];
        if (--modifier.touches > 0)
        {
            return;
        }
        const bool isTap = isLatchEnabled_ && !cancelled && !modifier.isUsed && now - touch.startedAt <= TAP_LIMIT;
        if (!isTap || modifier.before == Latch::Locked)
        {
            modifier.latch = Latch::Off;
            keyUp(vk);
        }
        else
        {
            modifier.latch = modifier.before == Latch::Off ? Latch::Once : Latch::Locked;
        }
        return;
    }
    touches_.erase(found);
    if (touch.run && !touch.run->isFinished)
    {
        finish(*touch.run, cancelled);
    }
}

void KeyEngine::tick(int64_t now)
{
    for (auto& [id, touch] : touches_)
    {
        if (touch.pairLimit >= 0 && now >= touch.pairLimit)
        {
            touch.pairLimit = -1;
            begin(touch, now);
        }
        if (!touch.run || touch.run->isFinished)
        {
            continue;
        }
        Run& run = *touch.run;
        if (run.longPressAt >= 0 && now >= run.longPressAt)
        {
            run.longPressAt = -1;
            run.isFinished = true;
            fireOnce(run.binding->alternate);
        }
        if (run.repeatAt >= 0 && now >= run.repeatAt)
        {
            // 遅れた分をまとめて送らないよう、次回は現在時刻から数える
            run.repeatAt = now + REPEAT_INTERVAL;
            sender_(run.pressed.back(), true);
        }
    }
}

void KeyEngine::releaseAll()
{
    touches_.clear();
    modifiers_.clear();
    const auto held = std::move(held_);
    held_.clear();
    for (auto item = held.rbegin(); item != held.rend(); ++item)
    {
        sender_(item->first, false);
    }
}

void KeyEngine::setLatchEnabled(bool isEnabled)
{
    isLatchEnabled_ = isEnabled;
}

void KeyEngine::pointerClicked()
{
    markModifiersUsed();
    releaseLatched();
}

bool KeyEngine::isTimerNeeded() const
{
    return std::any_of(touches_.begin(), touches_.end(), [](const auto& item)
    {
        const Touch& touch = item.second;
        return touch.pairLimit >= 0 || (touch.run && !touch.run->isFinished && (touch.run->longPressAt >= 0 || touch.run->repeatAt >= 0));
    });
}

bool KeyEngine::hasActiveModifier() const
{
    return std::any_of(modifiers_.begin(), modifiers_.end(), [](const auto& item)
    {
        return item.second.touches > 0 || item.second.latch == Latch::Once;
    });
}

std::vector<WORD> KeyEngine::latchedKeys() const
{
    return keysWithLatch(Latch::Once);
}

std::vector<WORD> KeyEngine::lockedKeys() const
{
    return keysWithLatch(Latch::Locked);
}

void KeyEngine::begin(Touch& touch, int64_t now)
{
    touch.run = std::make_shared<Run>();
    touch.run->binding = &touch.button->binding;
    startRun(*touch.run, now);
}

void KeyEngine::startRun(Run& run, int64_t now)
{
    if (run.binding->longPress == LongPress::Alternate)
    {
        run.longPressAt = now + LONG_PRESS;
        return;
    }
    markModifiersUsed();
    run.pressed = pressKeys(run.binding->keys);
    if (run.binding->longPress == LongPress::Repeat && !run.pressed.empty())
    {
        run.repeatAt = now + REPEAT_DELAY;
    }
}

void KeyEngine::finish(Run& run, bool cancelled)
{
    run.isFinished = true;
    if (run.binding->longPress == LongPress::Alternate)
    {
        if (!cancelled)
        {
            fireOnce(run.binding->keys);
        }
        return;
    }
    releaseKeys(run.pressed);
    releaseLatched();
}

void KeyEngine::flushPairs(int exceptPair, int64_t now)
{
    for (auto& [id, touch] : touches_)
    {
        if (touch.pairLimit >= 0 && touch.button->pairIndex != exceptPair)
        {
            touch.pairLimit = -1;
            begin(touch, now);
        }
    }
}

void KeyEngine::fireOnce(const std::vector<KeyStroke>& keys)
{
    markModifiersUsed();
    releaseKeys(pressKeys(keys));
    releaseLatched();
}

std::vector<WORD> KeyEngine::pressKeys(const std::vector<KeyStroke>& keys)
{
    const std::vector<WORD> resolved = resolveKeys(keys);
    for (const WORD vk : resolved)
    {
        keyDown(vk);
    }
    return resolved;
}

void KeyEngine::releaseKeys(const std::vector<WORD>& keys)
{
    for (auto vk = keys.rbegin(); vk != keys.rend(); ++vk)
    {
        keyUp(*vk);
    }
}

void KeyEngine::keyDown(WORD vk)
{
    const auto found = std::find_if(held_.begin(), held_.end(), [vk](const auto& item) { return item.first == vk; });
    if (found != held_.end())
    {
        ++found->second;
        return;
    }
    held_.emplace_back(vk, 1);
    sender_(vk, true);
}

void KeyEngine::keyUp(WORD vk)
{
    const auto found = std::find_if(held_.begin(), held_.end(), [vk](const auto& item) { return item.first == vk; });
    if (found != held_.end() && --found->second == 0)
    {
        held_.erase(found);
        sender_(vk, false);
    }
}

void KeyEngine::markModifiersUsed()
{
    for (auto& [vk, modifier] : modifiers_)
    {
        if (modifier.touches > 0)
        {
            modifier.isUsed = true;
        }
    }
}

void KeyEngine::releaseLatched()
{
    for (auto& [vk, modifier] : modifiers_)
    {
        if (modifier.latch == Latch::Once && modifier.touches == 0)
        {
            modifier.latch = Latch::Off;
            keyUp(vk);
        }
    }
}

std::vector<WORD> KeyEngine::keysWithLatch(Latch latch) const
{
    std::vector<WORD> result;
    for (const auto& [vk, modifier] : modifiers_)
    {
        if (modifier.latch == latch)
        {
            result.push_back(vk);
        }
    }
    return result;
}
