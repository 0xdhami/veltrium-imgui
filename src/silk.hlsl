cbuffer Silk : register(b0)
{
    float4 primary;
    float4 secondary;
    float4 params;
};

Texture2D<float4> trailMap : register(t0);
SamplerState linearSampler : register(s0);

float3 illuminate(float3 base, float2 uv)
{
    // The glass blurs the light together with the underlying folds. The
    // exposed ribbons between cards stay bright and retain their full detail.
    [branch] if (params.z == 0.0) return base;
    const float2 edge = float2(0.5 / 416.0, 0.5 / 288.0);
    float2 light = trailMap.SampleLevel(linearSampler, clamp(uv, edge, 1.0-edge), 0).xy;
    light.y=min(light.x,.83*saturate((light.y-.055)*1.06));
    float peak = max(secondary.r, max(secondary.g,secondary.b));
    float3 dye = peak > 0.001 ? secondary.rgb / peak : float3(1,1,1);
    dye += 0.5*dye*dye*(1.0-dye);
    float3 emission = dye * light.x + (1.0-dye)*light.y;
    float chroma = 1.0 - min(dye.r, min(dye.g, dye.b));
    return base + (0.50 + 0.15*chroma)*(emission - light.x*base);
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

// Integrate on a half-resolution grid in logical menu coordinates. The
// two fields ping-pong so the wake can move after the pointer stops.
Texture2D<float4> previous : register(t1); // velocity, soft dye, filament
Texture2D<float4> highlight : register(t2);
struct Wake {
    float4 motion : SV_Target0;
    float4 light : SV_Target1;
};

Wake advect(float4 pos : SV_POSITION, float2 uv : TEXCOORD0)
{
    const float2 extent = float2(832,576);
    float dt = params.x;
    float2 velocity = previous.SampleLevel(linearSampler,uv,0).xy;
    // Backtrace through the midpoint. Diffusing velocity independently
    // keeps quick bends smooth while retaining the narrow dye boundary.
    float2 mid = uv - velocity * (.5*dt) / extent;
    float2 from = uv - previous.SampleLevel(linearSampler,mid,0).xy * dt / extent;
    float4 old = previous.SampleLevel(linearSampler,from,0);
    float4 light = highlight.SampleLevel(linearSampler,lerp(uv,from,.22),0);
    // A slower strand shears away from the main stroke around tight turns.
    float echo = light.z*exp(-1.6*dt);
    float2 spread = sqrt(760*dt)/extent;
    float2 v0 = previous.SampleLevel(linearSampler,mid+spread,0).xy;
    float2 v1 = previous.SampleLevel(linearSampler,mid-spread,0).xy;
    float2 v2 = previous.SampleLevel(linearSampler,mid+float2(spread.x,-spread.y),0).xy;
    float2 v3 = previous.SampleLevel(linearSampler,mid+float2(-spread.x,spread.y),0).xy;
    float2 flow = (.4*velocity+.15*(v0+v1+v2+v3))*exp(-2.45*dt);
    float2 dye = old.zw * exp(-float2(3.15,1.15)*dt);
    float head = light.y*exp(-13.4*dt);

    // Sweep from the previous filtered tip to the new one. The wake is
    // pushed forward in the middle and curls back along both sides.
    float2 delta=primary.zw-primary.xy;
    float len2=dot(delta,delta);
    float2 pixel=uv*extent;
    [branch] if (len2>0.000001) {
        float along=saturate(dot(pixel-primary.xy,delta)/len2);
        float2 offset=pixel-primary.xy-along*delta;
        float d2=dot(offset,offset);
        [branch] if (d2<12000) {
            float len=sqrt(len2);
            float speed=len/dt;
            float fast=smoothstep(80,1650,speed);
            float force=smoothstep(12,440,speed);
            float age=(1-along)*dt;
            float2 axis=delta/len;
            float2 normal=float2(-axis.y,axis.x);
            float2 r=offset/62;
            float bend=clamp(dot(secondary.zw,normal)/18,-1,1);
            float lateral=dot(r,normal);
            float2 impulse=axis*(1-lateral*lateral)+normal*lateral*dot(r,axis);
            float influence=exp(-0.5*dot(r,r))*(1-exp(-len/43));
            float crossFlow=fast*(352*bend-44*lateral);
            flow=lerp(flow,impulse*(39+212*fast)+normal*crossFlow,influence);

            float radius=lerp(18,23,fast);
            float plume=exp(-0.5*d2/(radius*radius));
            float filament=exp(-d2/16);
            float hot=exp(-d2/(5+6.5*fast));
            float2 deposit=force*float2(1.72*plume,filament)*exp(-float2(3.15,1.15)*age);
            // Overlapping plumes merge gradually without burning out the center.
            float mixWeight=1-exp(-len/80);
            dye=max(dye,deposit)+.22*mixWeight*min(dye,deposit);
            echo=max(echo,deposit.y*fast);
            float white=force*(1.53*hot+0.145*plume)*exp(-13.4*age);
            head=max(head,white);
        }
    }
    [branch] if (params.y>0) {
        float2 offset=pixel-secondary.xy;
        float d2=dot(offset,offset);
        float dotLight=exp(-d2/21);
        float halo=exp(-d2/440);
        head=max(head,1.55*dotLight+.24*halo);
        dye=max(dye,float2(.62*halo,.84*dotLight));
        flow+=offset*halo*4.8;
    }
    // Fade the last traces continuously before retiring an idle simulation.
    float retire=exp(-dt*30*smoothstep(.75,1.0,params.z));
    dye*=retire;
    echo*=retire;
    float energy=1.12*dye.x+1.12*dye.y+.61*echo;
    energy+=.26*sqrt(max(0,dye.y));
    float amount=energy*rsqrt(1+energy*energy);
    float whiteLevel=saturate((head-.055)*1.06);
    amount=max(amount,whiteLevel);
    Wake result;
    result.motion=float4(flow,dye);
    result.light=float4(amount,head,echo,0);
    return result;
}
