#pragma once

// R03 read-only adapter hooks. Called from Starfall entry hooks (see patches/0007).
// Engine headers stay out of this header so it can be included from Starfall.cpp.

namespace HexRuntime {
void onStartScenarioRequest(const char* fileName, bool briefing, int campaignIndex);
void onLoadGameRequest(const char* fileName);
void onSaveGameRequest(const char* fileName);
void onPause();
void onResume();
void onFrame();
void onMainLoop();
}
