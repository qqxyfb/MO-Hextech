#pragma once
#include <cstdint>
#include <vector>

namespace hex { struct Intent; }

#ifdef HEX_TEST_INPUT
namespace HexRuntime::bench {
// Compiled only into HEX_TEST_INPUT diagnostic builds. Runtime activation also
// requires .hex-isolated and non-network session; official builds never compile this.
extern bool gpuRowsArmed, gpuRowsPending;
void captureRow(const uint16_t* palette,const uint16_t* shades,const uint16_t* dst,
                const uint8_t* src,int n,int z,const uint16_t* depth,const uint16_t* light,
                int level,const uint16_t* native);
void onScenarioStart();
void onLogicFrame(std::int64_t driverFrame);
void appendBenchIntents(std::int64_t driverFrame, std::vector<hex::Intent>& commands);

void probeVoxelStage(int stage,bool enter,void* blitter=nullptr);
void probeVxlEnter();
void probeVxlExit();
void probeVxlSegMark(int segIdx, bool skipAccum);
void probeUiDrawBegin();
void probeUiDrawEnd();
void probePresentExit();
void probeObjEnter(unsigned callerRet);
void probeObjExit();
void probeBlitEnter(void* blitter, unsigned callerRet);
void probeBlitExit();
void probeShadEnter();
void probeShadExit();
void probeShpEnter();
void probeShpExit();

}
#endif
