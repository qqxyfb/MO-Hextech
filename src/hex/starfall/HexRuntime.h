#pragma once

// R03-R06 adapter hooks. Called from Starfall entry hooks (see patches/0007, 0008).
// Engine headers stay out of this header so it can be included from Starfall.cpp.

namespace HexRuntime {
void onStartScenarioRequest(const char* fileName, bool briefing, int campaignIndex);
void onLoadGameRequest(const char* fileName);
void onSaveGameRequest(const char* fileName);
void onPause();
void onResume();
void onFrame();
void onMainLoop();
// R06: production price hook (0x711F46). Applies query(house, category).priceBP.
int adjustProductionPrice(int price, void* house, void* type);
// R06: factory build time hook (0x4C9FB0). Applies query(house, category).buildTimeBP.
int buildTimeFrames(void* factory);
// R07: card panel draw (0x4F4583) and HUD mouse hook (0x777627).
void drawPanel();
bool panelMouse(void* window, unsigned msg, unsigned key, long coordinates);
}
