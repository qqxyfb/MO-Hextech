#pragma once
// Session lifetime is owned by HexRuntime. All drawing remains on the game thread.
namespace VisualScale {
void beginGpuBlit(bool online);
void endGpuBlit();
void tickGpuBlit(bool online);
}
