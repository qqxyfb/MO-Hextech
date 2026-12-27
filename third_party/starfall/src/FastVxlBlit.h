#pragma once

#include <Drawing.h>
#ifdef HEX_TEST_INPUT
#include "hex/starfall/BenchSupport.h"
#endif
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <emmintrin.h>
#include <intrin.h>
#include <vector>

// Exact-semantic acceleration for the untinted indexed-to-16bpp Blit_Copy used by
// ConvertClass Blitters[36] (gamemd.exe 0x494B60, vtable 0x7E56F0).
//
// Native body (verified by disassembling gamemd.exe 0x494B60..0x494C37):
//   this in ecx; stack args: [esp+4]=dst, [esp+8]=src, [esp+12]=n, [esp+16]=zval,
//   [esp+20]=zbuf, [esp+24]=abuf, [esp+28]=alvl, ret 0x20.
//   level = min(254, (261 * max(0, alvl)) >> 11) (32-bit wrap then sar 11);
//   lightRow = [this+8] + (level << 9); outTable = [this+4].
//   Per pixel k: reads zb = uint16(zbuf[k]); skips if zval >= zb (signed jge) or src[k] == 0;
//   else writes dst[k] = outTable[ lightRow[abuf[k]] | src[k] ].
//   zbuf/abuf advance by 2 bytes and wrap (subtract BufferSize) when, after increment,
//   pointer >= BufferTail (unsigned jb): ZBuffer::Instance ([0x887644])+0x1C/+0x20 and
//   ABuffer::Instance ([0x87E8A4])+0x1C/+0x20. Native writes ONLY dst.
//
// bodyBlitCore is equivalent ONLY for spans that never wrap in native; tryBlit enforces
// noWrapSpan against the live BufferTail pointers and delegates all other rows to native.
//
// Gating (all builds):
//   - Offline sessions default on. HEX_FAST_BLIT=0 forces the native path.
//   - Even with HEX_FAST_BLIT=1, activates only after runSelfTest passes against a private
//     copy of the native machine code (never re-entering Syringe's inline-hook trampoline).
//   - Any failure (env off, guard mismatch, self-test mismatch, optional live-verify mismatch)
//     keeps or restores full native blitting (s.active == false is checked on every row).
//   - HEX_PERF_SELFTEST=1 raises synthetic cases from 20,000 to 60,000.
//   - HEX_FAST_BLIT_VERIFY=1 additionally compares the first 100,000 eligible real rows
//     against native (native still draws every real destination row during verification).
//   - Display-local only; never touches simulation state or network determinism.
namespace VisualScale::FastBlit {
// No accelerated rows before session classification or after teardown.
inline bool sessionEnabled=false;
inline bool defaultOn(const char* name) {
    char value[8]{};
    SetLastError(ERROR_SUCCESS);
    const DWORD n=GetEnvironmentVariableA(name,value,sizeof(value));
    return n==0 ? GetLastError()==ERROR_ENVVAR_NOT_FOUND : n==1 && value[0]=='1';
}


inline uint16_t load16(const void* p) { uint16_t v; std::memcpy(&v, p, 2); return v; }
inline void store16(void* p, uint16_t v) { std::memcpy(p, &v, 2); }
inline uint32_t load32(const void* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
inline uint32_t load32(uint32_t addr) { return load32(reinterpret_cast<const void*>(uintptr_t(addr))); }

inline bool noWrapSpan(uintptr_t p, uintptr_t tail, int n) {
    if (n <= 0 || n > 65536 || p > tail) return false;
    return (tail - p) >= static_cast<uintptr_t>(n) * 2u;
}

inline void bodyBlitCore(uint32_t selfAddr, uint16_t* dst, const uint8_t* src, int n,
                         int zval, uint16_t* zbuf, uint16_t* abuf, int alvl) {
    const uint32_t al = static_cast<uint32_t>(alvl > 0 ? alvl : 0);
    int32_t level = static_cast<int32_t>(al * 261u) >> 11;
    if (level > 254) level = 254;
    const uint32_t rowAddr = load32(selfAddr + 8u) + (static_cast<uint32_t>(level) << 9);
    const uintptr_t lightRow = static_cast<uintptr_t>(rowAddr);
    const uintptr_t outTable = static_cast<uintptr_t>(load32(selfAddr + 4u));

    auto blitOne = [&](int k) {
        const uint32_t sbyte = src[k];
        if (!sbyte) return;
        const uint32_t zb = load16(zbuf + k);
        if (zval >= static_cast<int32_t>(zb)) return;
        const uint32_t lw = load16(reinterpret_cast<const void*>(lightRow + static_cast<uintptr_t>(load16(abuf + k)) * 2u));
        store16(dst + k, static_cast<uint16_t>(load16(reinterpret_cast<const void*>(outTable + ((lw | sbyte) * 2u)))));
    };

    const __m128i zero = _mm_setzero_si128();
    int i = 0;
    for (; i + 16 <= n; i += 16) {
        const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i));
        const unsigned zeroMask = static_cast<unsigned>(_mm_movemask_epi8(_mm_cmpeq_epi8(v, zero)));
        if (zeroMask == 0xFFFFu) continue;
        if (zeroMask == 0) {
            for (int j = 0; j < 16; ++j) blitOne(i + j);
            continue;
        }
        unsigned nz = zeroMask ^ 0xFFFFu;
        while (nz) {
            unsigned long bit = 0;
            _BitScanForward(&bit, nz);
            blitOne(i + static_cast<int>(bit));
            nz &= (nz - 1u);
        }
    }
    for (; i < n; ++i) blitOne(i);
}

using NativeBlitFn = void(__thiscall*)(void* self, void* dst, unsigned char* src, int n, int zval,
                                      WORD* zbuf, WORD* abuf, int alvl, int warp);

// Original first 5 bytes at 0x494B60: 8B 44 24 1C (mov eax,[esp+1C]) + 53 (push ebx),
// next instruction at 0x494B65 is 33 DB (xor ebx,ebx). Position-independent and bypasses
// Syringe's inline hook, so calling it never re-enters Syringe's shared trampoline stack.
inline uintptr_t nativeBody = 0x494B65u;
__declspec(naked) static void nativeEntry() {
    __asm {
        mov eax, [esp+1Ch]
        push ebx
        jmp dword ptr [nativeBody]
    }
}

inline NativeBlitFn makeNativeTrampoline() {
    // Syringe already replaced the 5-byte prologue when the hook runs.
    // Match the complete remaining body, including ret 20h, before use.
    const auto* p = reinterpret_cast<const unsigned char*>(0x494B60u);
    const unsigned char expected[5] = {0x8B, 0x44, 0x24, 0x1C, 0x53};
    if (p[0] != 0xE9 && std::memcmp(p, expected, 5) != 0) return nullptr;
    uint32_t fingerprint = 2166136261u;
    for (unsigned i=5; i<0xDA; ++i)
        fingerprint = (fingerprint ^ p[i]) * 16777619u;
    if (fingerprint != 0x6A891627u) return nullptr;
    return reinterpret_cast<NativeBlitFn>(&nativeEntry);
}

inline void writeLogLine(const char* msg) {
    if (std::FILE* f = std::fopen("HEXCore.log", "a")) {
        std::fprintf(f, "HEXCore: %s\n", msg);
        std::fclose(f);
    }
}

// Temporarily raises ZBuffer/ABuffer tails (native wrap compare is unsigned jb) so native
// oracle calls also take their linear no-wrap branch during synthetic buffer tests.
// Restores unconditionally via RAII.
struct RingTailGuard {
    ZBuffer* zb = nullptr;
    ABuffer* ab = nullptr;
    void* zTail = nullptr;
    void* aTail = nullptr;
    bool ok = false;
    RingTailGuard() {
        zb = ZBuffer::Instance;
        ab = ABuffer::Instance;
        if (!zb || !ab) return;
        zTail = zb->BufferTail;
        aTail = ab->BufferTail;
        void* big = reinterpret_cast<void*>(uintptr_t(0xFFFFFFFFu));
        zb->BufferTail = big;
        ab->BufferTail = big;
        ok = true;
    }
    ~RingTailGuard() {
        if (!ok) return;
        if (zb) zb->BufferTail = zTail;
        if (ab) ab->BufferTail = aTail;
    }
};

inline bool runSelfTest(int cases) {
    const auto nativeFn = makeNativeTrampoline();
    if (!nativeFn) { writeLogLine("FastBlit selftest FAIL reason=no-trampoline"); return false; }
    RingTailGuard guard;
    if (!guard.ok) { writeLogLine("FastBlit selftest FAIL reason=no-ring"); return false; }

    std::vector<unsigned char> lightBuf(320000);
    std::vector<unsigned short> outTable(65536);
    unsigned rng = 123456789u;
    auto nextRand = [&]() -> unsigned {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        return rng;
    };
    for (auto& b : lightBuf) b = static_cast<unsigned char>(nextRand() & 0xFF);
    for (auto& w : outTable) w = static_cast<unsigned short>(nextRand() & 0xFFFF);

    unsigned char fakeSelf[64]{};
    const uint32_t outPtr = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(outTable.data()));
    std::memcpy(fakeSelf + 4, &outPtr, 4);
    const uint32_t fakeSelfAddr = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(fakeSelf));

    const int edgeN[] = {1,2,3,15,16,17,31,32,33,47,48,49,63,64,65,127,128,129,255,256,257,511,512,513,1024};
    const int edgeAlvl[] = {-500,-1,0,1,2,63,127,254,255,256,500,1000,2000,3000,65536};
    const int edgeZval[] = {-100000,-65536,-1,0,1,10,500,2000,32767,32768,65535,65536,100000,2147483647,(-2147483647-1)};

    for (int tc = 0; tc < cases; ++tc) {
        const int n = tc < 4096 ? edgeN[tc % (sizeof(edgeN)/sizeof(edgeN[0]))] : 1 + static_cast<int>(nextRand() % 700u);
        const int alvl = tc < 8192 ? edgeAlvl[(tc / 25) % (sizeof(edgeAlvl)/sizeof(edgeAlvl[0]))]
                                   : static_cast<int>(nextRand() % 3001u);
        const int zval = (tc % 3 == 0) ? edgeZval[(tc / 3) % (sizeof(edgeZval)/sizeof(edgeZval[0]))]
                                       : static_cast<int>(nextRand() % 70000u) - 1000;
        const uint32_t baseC = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(lightBuf.data())) + (nextRand() % 16u);
        std::memcpy(fakeSelf + 8, &baseC, 4);

        std::vector<uint16_t> zin(n + 64), ain(n + 64);
        std::vector<uint16_t> d1(n + 64, 0xBEEFu), d2(n + 64, 0xBEEFu);
        std::vector<uint8_t> src(n + 64);
        for (int i = 0; i < n + 64; ++i) {
            zin[i] = static_cast<uint16_t>((tc & 1) ? (nextRand() % 2048u) : nextRand());
            ain[i] = static_cast<uint16_t>((tc & 2) ? (nextRand() % 256u) : nextRand());
        }
        const int pattern = tc % 6;
        for (int i = 0; i < n + 64; ++i) {
            unsigned char b = static_cast<unsigned char>(nextRand() & 0xFF);
            if (pattern == 0) b = 0;
            else if (pattern == 1) b = (nextRand() % 4u == 0) ? b : 0;
            else if (pattern == 2) b = (nextRand() % 10u == 0) ? 0 : b;
            else if (pattern == 3) b = static_cast<unsigned char>(nextRand() & 0xFF);
            else if (pattern == 4) b = ((i / (1 + int(nextRand() % 13u))) & 1) ? 0 : b;
            else b = ((i / 16) % 3 == 0) ? 0 : b;
            src[i] = b;
        }

        const int offA = 5 + int(nextRand() % 8u);
        const int offB = offA + 3;
        std::vector<uint16_t> zb1 = zin, zb2 = zin, ab1 = ain, ab2 = ain;

        nativeFn(fakeSelf, d1.data() + offA, src.data() + 7, n, zval,
                 zb1.data() + offA, ab1.data() + offB, alvl, 0);
        bodyBlitCore(fakeSelfAddr, d2.data() + offA, src.data() + 7, n, zval,
                     zb2.data() + offA, ab2.data() + offB, alvl);

        if (std::memcmp(d1.data(), d2.data(), (n + 64) * sizeof(uint16_t)) != 0 ||
            std::memcmp(zb1.data(), zb2.data(), (n + 64) * sizeof(uint16_t)) != 0 ||
            std::memcmp(zb1.data(), zin.data(), (n + 64) * sizeof(uint16_t)) != 0 ||
            std::memcmp(ab1.data(), ab2.data(), (n + 64) * sizeof(uint16_t)) != 0 ||
            std::memcmp(ab1.data(), ain.data(), (n + 64) * sizeof(uint16_t)) != 0) {
            writeLogLine("FastBlit selftest FAIL reason=pixel-mismatch");
            return false;
        }
    }
    return true;
}

struct State {
    volatile LONG initState = 0; // 0=uninit, 1=initializing, 2=done
    volatile bool active = false;
    bool envOn = false;
    int liveVerifyLeft = 0;
    int liveVerifyTotal = 0;
    NativeBlitFn nativeFn = nullptr;
};

inline State& state() {
    static State s;
    return s;
}

// Eligibility for the exact non-wrapping span handled by bodyBlitCore.
inline bool eligible(uint32_t selfAddr, uint16_t* dst, const uint8_t* src, int n,
                     uint16_t* zbuf, uint16_t* abuf, int alvl) {
    if (n <= 0 || !selfAddr || !dst || !src || !zbuf || !abuf) return false;
    if (alvl < -65536 || alvl > 8000000) return false;
    auto* zb = ZBuffer::Instance;
    auto* ab = ABuffer::Instance;
    if (!zb || !ab || !zb->BufferTail || !ab->BufferTail) return false;
    if (!noWrapSpan(reinterpret_cast<uintptr_t>(zbuf), reinterpret_cast<uintptr_t>(zb->BufferTail), n) ||
        !noWrapSpan(reinterpret_cast<uintptr_t>(abuf), reinterpret_cast<uintptr_t>(ab->BufferTail), n)) return false;
    if (!load32(selfAddr + 4u) || !load32(selfAddr + 8u)) return false;
    return true;
}

inline void ensureInit() {
    auto& s = state();
    if (s.initState == 2) return;
    if (InterlockedCompareExchange(&s.initState, 1, 0) != 0) return;

    s.envOn = defaultOn("HEX_FAST_BLIT");
    if (!s.envOn) {
        writeLogLine("FastBlit init enabled=0 active=0");
        InterlockedExchange(&s.initState, 2);
        return;
    }

    s.nativeFn = makeNativeTrampoline();
    int cases = 20000;
    char c[8]{};
    if (GetEnvironmentVariableA("HEX_PERF_SELFTEST", c, sizeof(c)) == 1 && c[0] == '1')
        cases = 60000;
    const unsigned long long t0 = GetTickCount64();
    if (!s.nativeFn) writeLogLine("FastBlit selftest FAIL reason=unsupported-entry-or-body");
    const bool ok = s.nativeFn && runSelfTest(cases);
    const unsigned long long stMs = GetTickCount64() - t0;
    s.active = ok;

    char buf[200];
    std::snprintf(buf, sizeof(buf), "FastBlit init self=%s cases=%d ms=%llu active=%d",
                  ok ? "PASS" : "FAIL", cases, stMs, s.active ? 1 : 0);
    writeLogLine(buf);

    if (s.active) {
        char lv[8]{};
        if (GetEnvironmentVariableA("HEX_FAST_BLIT_VERIFY", lv, sizeof(lv)) == 1 && lv[0] == '1') {
            s.liveVerifyLeft = s.liveVerifyTotal = 100000;
        }
    }
    InterlockedExchange(&s.initState, 2);
}

// Returns true when the row was drawn by the fast path and the caller must return
// directly to the ret 0x20 epilogue stub; false delegates to native unchanged.
#ifdef HEX_RUNTIME_GPU_BLIT
bool gpuDraw(uint32_t,uint16_t*,const uint8_t*,int,int,uint16_t*,uint16_t*,int);
#endif
inline bool tryBlit(uint32_t selfAddr, uint32_t dstAddr, uint32_t srcAddr, int n, int zval,
                    uint32_t zbufAddr, uint32_t abufAddr, int alvl) {
    if (!sessionEnabled) return false;
    auto& s = state();
    if (!s.active) {
        ensureInit();
        if (!s.active) return false;
    }

    uint16_t* dst = reinterpret_cast<uint16_t*>(uintptr_t(dstAddr));
    const uint8_t* src = reinterpret_cast<const uint8_t*>(uintptr_t(srcAddr));
    uint16_t* zbuf = reinterpret_cast<uint16_t*>(uintptr_t(zbufAddr));
    uint16_t* abuf = reinterpret_cast<uint16_t*>(uintptr_t(abufAddr));
    if (!eligible(selfAddr, dst, src, n, zbuf, abuf, alvl)) return false;

    bool verifyRow = s.liveVerifyLeft > 0;
#ifdef HEX_TEST_INPUT
    // Readback can outlast the initial 100k rows. Keep the native reference
    // available only during subsequent explicitly armed capture windows.
    verifyRow |= s.liveVerifyTotal > 0 && HexRuntime::bench::gpuRowsArmed;
#endif
    if (verifyRow && s.nativeFn) {
#ifdef HEX_TEST_INPUT
        // Preserve the verification budget until the benchmark units are visible.
        if (HexRuntime::bench::gpuRowsPending) return false;
#endif
        if (n <= 1024) {
            alignas(16) uint16_t b1[1040]{}, b2[1040]{};
            for (int g = 0; g < 16; ++g) { b1[g] = b2[g] = 0x5A5Au; b1[1024 + g] = b2[1024 + g] = 0xA5A5u; }
            std::memset(b1 + 8 + n, 0xA5, 16);
            std::memset(b2 + 8 + n, 0xA5, 16);
            std::memcpy(b1 + 8, dst, static_cast<size_t>(n) * 2);
            std::memcpy(b2 + 8, dst, static_cast<size_t>(n) * 2);
            s.nativeFn(reinterpret_cast<void*>(uintptr_t(selfAddr)), b1 + 8,
                       const_cast<uint8_t*>(src), n, zval, zbuf, abuf, alvl, 0);
            bodyBlitCore(selfAddr, b2 + 8, src, n, zval, zbuf, abuf, alvl);
            if (std::memcmp(b1, b2, sizeof(b1)) != 0) {
                s.active = false;
                s.liveVerifyLeft = 0;
                writeLogLine("FastBlit live-verify FAIL fast disabled (native fallback)");
                return false;
            }
#ifdef HEX_TEST_INPUT
            if (HexRuntime::bench::gpuRowsArmed)
                HexRuntime::bench::captureRow(reinterpret_cast<const uint16_t*>(load32(selfAddr+4)),
                    reinterpret_cast<const uint16_t*>(load32(selfAddr+8)),dst,src,n,zval,zbuf,abuf,alvl,b1+8);
#endif
            if (s.liveVerifyLeft > 0 && --s.liveVerifyLeft == 0) {
                char buf[128];
                std::snprintf(buf, sizeof(buf), "FastBlit live-verify PASS rows=%d", s.liveVerifyTotal);
                writeLogLine(buf);
            }
        }
        return false;
    }

#ifdef HEX_RUNTIME_GPU_BLIT
    if(gpuDraw(selfAddr,dst,src,n,zval,zbuf,abuf,alvl)) return true;
#endif
    bodyBlitCore(selfAddr, dst, src, n, zval, zbuf, abuf, alvl);
    return true;
}

} // namespace VisualScale::FastBlit
