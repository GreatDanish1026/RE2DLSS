// Replaces non-finite (NaN / Inf) scene colour pixels before FSR 4.
// RE2 occasionally leaves +Inf or NaN pixels in the scene colour buffer; FSR 4's
// auto-exposure spreads even a single non-finite pixel across the whole frame.
cbuffer Params : register(b0) { uint2 Size; uint2 Pad; };
Texture2D<float4> Src : register(t0);
RWTexture2D<float4> Dst : register(u0);

[numthreads(8, 8, 1)]
void main(uint2 p : SV_DispatchThreadID) {
    if (any(p >= Size)) return;
    float4 c = Src[p];
    if (any((asuint(c.rgb) & 0x7fffffff) >= 0x7f800000)) c.rgb = 0;
    else c.rgb = max(c.rgb, 0);
    Dst[p] = c;
}
