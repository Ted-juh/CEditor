#pragma once

#include <atomic>

namespace conspire::host
{
// A host control and a plug-in editor can hold the same parameter independently.
// The host publishes from the UI, the worker events and lane meet on the audio thread.
class AutomationTouch
{
public:
    void hostGesture (bool begin, double now) noexcept
    {
        if (! begin) hostEdit (now);
        hostHeld.store (begin, std::memory_order_release);
    }
    void hostEdit (double now) noexcept { hostUntil.store (now + releaseMs, std::memory_order_release); }
    void editorGesture (bool begin, double now) noexcept
    {
        editorHeld = begin;
        if (! begin) editorEdit (now);
    }
    void editorEdit (double now) noexcept { editorUntil = now + releaseMs; }
    bool suspended (double now) const noexcept
    {
        return editorHeld || now < editorUntil || hostHeld.load (std::memory_order_acquire)
            || now < hostUntil.load (std::memory_order_acquire);
    }
private:
    static constexpr double releaseMs = 250.0;
    std::atomic<bool> hostHeld { false };
    std::atomic<double> hostUntil { 0 };
    bool editorHeld = false;
    double editorUntil = 0;
};
}
