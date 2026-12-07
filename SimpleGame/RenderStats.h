#pragma once
#include <string>

// Lightweight, engine-wide per-frame rendering counters for profiling.
//
// Any code issuing a glDraw*/glDrawArraysInstanced call should call DrawCall()
// once per call: `category` is a short human-readable batch key (e.g.
// "Canvas/white", "Model/NPC_Batch_0") and `reason` says why THIS
// particular draw was cut off from the previous one, so the log can tell
// "many small batches because shapes keep alternating type" apart from
// "one huge batch, correctly merged, that just happened to hit the size cap".
//
// Game::Render() resets counters; Main records work/swap timing and then
// reports them, throttled to about once a second, at the end (LogFrame) so
// the console stays readable during play instead of scrolling at 60 lines/s.
namespace RenderStats
{
    struct Snapshot
    {
        bool ready = false;
        float fps = 0, averageDrawCalls = 0, averageInstancesPerDraw = 0;
        int lastDrawCalls = 0;
        float averageFrameMs = 0, averageCpuMs = 0, averageSwapMs = 0;
        float averageUpdateMs = 0, averageRenderMs = 0;
    };

    Snapshot Latest();

    // Presentation settings reported to the monitor: resolution, anti-aliasing, bloom buffer,
    // font and color grade. Written by Renderer/Canvas/Game on the render thread, read by the
    // snapshot builder on the same thread.
    struct Display
    {
        int outputWidth = 0, outputHeight = 0, sceneWidth = 0, sceneHeight = 0;
        int samples = 0, blurWidth = 0, blurHeight = 0;
        bool gameFont = false;
        float haze = 0;
        float exposure = 1, saturation = 1, tintR = 1, tintG = 1, tintB = 1;
    };

    Display& DisplayInfo();

    enum class FlushReason
    {
        MeshKindChanged, // this draw's shape (Quad/Disc/Triangle/...) differs from the previous one
        TextureChanged,  // same shape, but a different texture/atlas
        CapacityReached, // same shape+texture, just hit the instance buffer's size cap
        EndOfFrame,      // explicit flush at the end of a frame/pass, not a batch break
        Other
    };

    void Reset();
    void DrawCall(const std::string& category, int instanceCount, FlushReason reason);
    int DrawCallCount();
    void LogFrame();
    void RecordTiming(double frameMs, double cpuMs, double swapMs);
    void RecordWork(double updateMs, double renderMs);
    void RestartWindow();
} // namespace RenderStats
