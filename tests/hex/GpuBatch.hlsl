// Offline slot-36 experiment. Depth and light must be frozen for this batch.
Buffer<uint> background : register(t0);
Buffer<uint> depth : register(t1);
Buffer<uint> light : register(t2);
Buffer<uint> atlas : register(t3);
Buffer<uint> shades : register(t4);
Buffer<uint> palette : register(t5);
Buffer<int4> commands : register(t6); // x, y, z, light level
Buffer<uint> offsets : register(t7);
Buffer<uint> indices : register(t8);
RWBuffer<uint> outputPairs : register(u0);
cbuffer Layout : register(b0) { uint width, height, spriteW, spriteH; };

uint drawPixel(uint2 p, uint tile) {
    if (p.x >= width) return 0;
    uint at = p.y * width + p.x;
    uint stop = offsets[tile];
    // Last visible nontransparent writer wins. Never reorder across a depth write.
    for (uint j = offsets[tile+1]; j > stop; --j) {
        uint id = indices[j-1];
        int4 cmd = commands[id];
        int2 q = int2(p) - cmd.xy;
        if (any(uint2(q) >= uint2(spriteW,spriteH)) || cmd.z >= int(depth[at])) continue;
        uint s = atlas[(id * spriteH + uint(q.y)) * spriteW + uint(q.x)];
        if (s != 0) {
            uint level = min(254, (261 * max(0, cmd.w)) >> 11);
            return palette[shades[level * 256 + light[at]] | s];
        }
    }
    return background[at];
}

[numthreads(8,16,1)]
void main(uint3 tid : SV_DispatchThreadID, uint3 group : SV_GroupID) {
    uint2 p = uint2(tid.x*2, tid.y);
    if (p.x >= width || p.y >= height) return;
    uint tile = group.y * ((width+15)/16) + group.x;
    outputPairs[p.y*((width+1)/2)+tid.x] =
        drawPixel(p,tile) | (drawPixel(p+uint2(1,0),tile)<<16);
}
