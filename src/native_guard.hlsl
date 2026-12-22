// Pass 0 prepares scene-linear colour. Pass 1 checks native FSR against that same frame.
cbuffer Params : register(b0) { uint2 Size; uint CheckOutput; uint Reserved; };
Texture2D<float4> Image : register(t0);
Texture2D<float4> Scene : register(t1);
RWTexture2D<float4> Dest : register(u0);

bool invalid(float3 c) { return any((asuint(c) & 0x7fffffff) >= 0x7f800000); }
float peak(float3 c) { return max(c.r, max(c.g, c.b)); }
groupshared uint votes;

[numthreads(8,8,1)]
void main(uint2 p : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    if (!CheckOutput) {
        if (all(p < Size)) {
            float3 c = Image[p].rgb;
            Dest[p] = float4(invalid(c) ? 0 : clamp(c, 0, 65504), 1);
        }
        return;
    }

    // Sample the same 4x4 grid in every group. Require a uniform extreme and at least
    // four contradictory scene samples so a real fade or bright scene passes through.
    float3 reference = Image[Size / 8].rgb;
    if (lane == 0) votes = 0;
    GroupMemoryBarrierWithGroupSync();
    if (lane < 16) {
        uint2 q = (uint2(lane % 4, lane / 4) * 2 + 1) * Size / 8;
        float3 c = Image[q].rgb;
        float s = peak(Scene[q].rgb);
        bool dark = peak(c) <= 0.000001;
        bool bright = all(c >= 1);
        bool mismatch = (dark && s > 0.001) || (bright && s < 0.25);
        // Low byte counts matching extreme samples, high byte counts mismatches.
        uint match = (dark || bright) && all(c == reference);
        InterlockedAdd(votes, match + (mismatch ? 256 : 0));
    }
    GroupMemoryBarrierWithGroupSync();
    if (any(p >= Size)) return;
    float3 c = Image[p].rgb;
    bool collapsed = (votes & 255) == 16 && (votes >> 8) >= 4;
    if (invalid(c) || (collapsed && all(c == reference))) c = Scene[p].rgb;
    // Largest finite values in the game's R11G11B10_FLOAT target.
    Dest[p] = float4(clamp(c, 0, float3(65024, 65024, 64512)), 1);
}
