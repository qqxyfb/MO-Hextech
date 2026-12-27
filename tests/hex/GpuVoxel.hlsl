// Compact test scene. Higher packed depth is nearer. Equal depths use
// the palette index as a deterministic tie breaker across dispatch groups.
struct Voxel { float3 position; uint material; };
struct Unit { float2 anchor; float hull; float turret; float recoil; float3 pad; };
StructuredBuffer<Voxel> voxels : register(t0);
StructuredBuffer<Unit> units : register(t1);
RWTexture2D<uint> objects : register(u0);
RWTexture2D<uint> shadows : register(u1);

[numthreads(64,1,1)]
void project(uint3 id : SV_DispatchThreadID) {
    uint count, stride, w, h;
    voxels.GetDimensions(count,stride);
    if(id.x>=count) return;
    objects.GetDimensions(w,h);
    Voxel v=voxels[id.x];
    Unit u=units[id.y];
    uint part=v.material>>16;
    float3 p=v.position;
    if(part==2) p.x-=u.recoil;
    float s,c;
    sincos(part==0 ? u.hull : u.turret,s,c);
    float2 r=float2(c*p.x-s*p.y,s*p.x+c*p.y);
    float2 ground=u.anchor+float2(2*r.x,r.y);
    int2 q=int2(floor(ground-float2(0,1.7*p.z)));
    int2 sh=int2(floor(ground+float2(p.z*1.45,p.z*.48)));
    uint z=(uint)clamp(32768+ground.y*16+p.z*8,1,65534);
    uint shadeZ=(uint)clamp(32768+sh.y*16,1,65534);
    [unroll] for(int i=0;i<4;++i) {
        int2 offset=int2(i&1,i>>1);
        int2 a=q+offset,b=sh+offset;
        if(all(a>=0)&&all(a<int2(w,h)))
            InterlockedMax(objects[a],(z<<16)|(v.material&65535));
        if(all(b>=0)&&all(b<int2(w,h))) InterlockedMax(shadows[b],shadeZ);
    }
}

Texture2D<uint> terrain : register(t2);
Texture2D<uint> vehicle : register(t3);
Texture2D<uint> shadow : register(t4);
StructuredBuffer<float4> palette : register(t5);
float4 fullscreenVS(uint id:SV_VertexID):SV_Position {
    return float4(id==2?3:-1,id==1?3:-1,0,1);
}
float4 compose(float4 pos:SV_Position):SV_Target {
    int2 p=int2(pos.xy);
    uint base=terrain[p], obj=vehicle[p];
    if((obj>>16)>(base>>16)) return palette[obj&255];
    float4 color=palette[base&255];
    if(shadow[p]>(base>>16)) color.rgb*=.5;
    return color;
}
