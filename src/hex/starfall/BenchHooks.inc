// Included at global scope at the end of HexRuntime.cpp under HEX_TEST_INPUT.
#include <Syringe.h>

// 0x706640 selects native cache replay or fresh voxel projection.
DEFINE_HOOK(0x70684E, HXProbe_VoxelHitBegin, 8) {
    HexRuntime::bench::probeVoxelStage(0,true);
    return 0;
}
DEFINE_HOOK(0x70686B, HXProbe_VoxelHitEnd, 7) {
    HexRuntime::bench::probeVoxelStage(0,false);
    return 0;
}
DEFINE_HOOK(0x706891, HXProbe_VoxelProjectBegin, 8) {
    HexRuntime::bench::probeVoxelStage(1,true);
    return 0;
}
DEFINE_HOOK(0x7068C0, HXProbe_VoxelProjectEnd, 8) {
    HexRuntime::bench::probeVoxelStage(1,false);
    return 0;
}
DEFINE_HOOK(0x437A10, HXProbe_VoxelCopyBegin, 7) {
    if(R->Stack<DWORD>(0)==0x70773B)
        HexRuntime::bench::probeVoxelStage(2,true,R->Stack<void*>(0x14));
    return 0;
}

DEFINE_HOOK(0x73B470, HXProbe_VxlEnter, 6) {
    HexRuntime::bench::probeVxlEnter();
    return 0;
}
DEFINE_HOOK(0x73C5DC, HXProbe_VxlExit, 10) {
    HexRuntime::bench::probeVxlExit();
    return 0;
}
DEFINE_HOOK(0x73B596, HXProbe_VxlSeg0, 6) {
    HexRuntime::bench::probeVxlSegMark(0, false);
    return 0;
}
DEFINE_HOOK(0x73B780, HXProbe_VxlSeg1, 6) {
    HexRuntime::bench::probeVxlSegMark(1, false);
    return 0;
}
DEFINE_HOOK(0x73B956, HXProbe_VxlSeg2, 6) {
    HexRuntime::bench::probeVxlSegMark(2, false);
    return 0;
}
DEFINE_HOOK(0x73BA26, HXProbe_VxlSeg3, 5) {
    HexRuntime::bench::probeVxlSegMark(3, false);
    return 0;
}
DEFINE_HOOK(0x73C15F, HXProbe_VxlPreObj, 7) {
    HexRuntime::bench::probeVxlSegMark(4, false);
    return 0;
}
DEFINE_HOOK(0x73C1AB, HXProbe_VxlPostObj, 5) {
    HexRuntime::bench::probeVxlSegMark(4, true);
    return 0;
}
DEFINE_HOOK(0x73B140, HXProbe_ObjEnter, 5) {
    HexRuntime::bench::probeObjEnter(R->Stack<DWORD>(0));
    return 0;
}
DEFINE_HOOK(0x73B3EA, HXProbe_ObjExitA, 7) {
    HexRuntime::bench::probeObjExit();
    return 0;
}
DEFINE_HOOK(0x73B44B, HXProbe_ObjExitB, 7) {
    HexRuntime::bench::probeObjExit();
    return 0;
}
DEFINE_HOOK(0x4F459D, HXProbe_PresentExit, 6) {
    HexRuntime::bench::probePresentExit();
    return 0;
}
DEFINE_HOOK(0x43746A, HXProbe_BlitExitA, 7) {
    HexRuntime::bench::probeBlitExit();
    return 0;
}
DEFINE_HOOK(0x437990, HXProbe_BlitExitB, 7) {
    HexRuntime::bench::probeBlitExit();
    return 0;
}
DEFINE_HOOK(0x706CC5, HXProbe_ShadExitA, 7) {
    HexRuntime::bench::probeShadExit();
    return 0;
}
DEFINE_HOOK(0x706CD7, HXProbe_ShadExitB, 7) {
    HexRuntime::bench::probeShadExit();
    return 0;
}
DEFINE_HOOK(0x706EC4, HXProbe_ShadExitC, 7) {
    HexRuntime::bench::probeShadExit();
    return 0;
}
DEFINE_HOOK(0x73C5F0, HXProbe_ShpEnter, 6) {
    HexRuntime::bench::probeShpEnter();
    return 0;
}
DEFINE_HOOK(0x73CE00, HXProbe_ShpExitA, 10) {
    HexRuntime::bench::probeShpExit();
    return 0;
}
DEFINE_HOOK(0x73CE64, HXProbe_ShpExitB, 10) {
    HexRuntime::bench::probeShpExit();
    return 0;
}
DEFINE_HOOK(0x73CEB3, HXProbe_ShpExitC, 10) {
    HexRuntime::bench::probeShpExit();
    return 0;
}
