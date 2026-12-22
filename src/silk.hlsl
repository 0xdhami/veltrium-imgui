cbuffer Silk : register(b0)
{
    float4 primary;
    float4 secondary;
    float4 params;
};

Texture2D<float2> trailMap : register(t0);
SamplerState linearSampler : register(s0);

float3 illuminate(float3 base, float2 uv)
{
    // The glass blurs the light together with the underlying folds. The
    // exposed ribbons between cards stay bright and retain their full detail.
    [branch] if (params.z == 0.0) return base;
    const float2 edge = float2(0.5 / 208.0, 0.5 / 144.0);
    float2 light = trailMap.SampleLevel(linearSampler, clamp(uv, edge, 1.0-edge), 0);
    float peak = max(secondary.r, max(secondary.g,secondary.b));
    float3 dye = peak > 0.001 ? secondary.rgb / peak : float3(1,1,1);
    dye += 0.5*dye*dye*(1.0-dye);
    float3 emission = dye * light.x + (1.0-dye)*light.y;
    float chroma = 1.0 - min(dye.r, min(dye.g, dye.b));
    return base + (0.50 + 0.065*chroma)*(emission - light.x*base);
}

// A slow fold shapes the fabric while the narrow highlights travel across it.
float3 fabric(float2 p, float time)
{
    float axis = p.x + p.y;
    float bend = cos(dot(p, float2(3.0, 5.0)) + 0.5);
    float ripple = cos(20.0 * axis - 1.32 * time + 0.183);
    float wave = 0.5 + 0.5 * sin(5.0 * (axis + bend) + 0.066 * time + 1.756 + 1.5 * ripple);

    float3 dye = lerp(primary.rgb, secondary.rgb, saturate(axis * 0.5));
    float light = wave * wave;
    float3 body = dye * (0.064 + light * (0.693 + 0.34 * dye));
    float3 sheen = (0.325 + 0.052 * dye) * light * light * light;
    float3 color = body + sheen;
    return illuminate(min(color, 0.636 + 0.222 * color),float2(p.x,1.0-p.y));
}

float4 main(float4 pos : SV_POSITION, float2 uv : TEXCOORD0) : SV_Target
{
    float2 p = float2(uv.x, 1.0 - uv.y);
    float3 center = fabric(p, params.x);
    if (params.y <= 0.0)
        return float4(center, 1.0);

    // Most variation lies across the folds. Filter along that normal with
    // a 12 px Gaussian in the menu's logical coordinates.
    float2 stepUV = params.y * float2(6.3 / 832.0, 10.2 / 576.0);
    float3 blurred = center * 0.39905;
    blurred += (fabric(p + stepUV, params.x) + fabric(p - stepUV, params.x)) * 0.24204;
    blurred += (fabric(p + 2.0 * stepUV, params.x) + fabric(p - 2.0 * stepUV, params.x)) * 0.05401;
    blurred += (fabric(p + 3.0 * stepUV, params.x) + fabric(p - 3.0 * stepUV, params.x)) * 0.00443;
    return float4(blurred, 1.0);
}
