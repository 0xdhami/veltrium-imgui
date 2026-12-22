#include "renderer.hpp"
#include <imgui_impl_dx11.h>
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>

namespace veltrium::gfx {
namespace {
using Microsoft::WRL::ComPtr;
struct Resource { BYTE* data=nullptr; DWORD size=0; };
struct Target {
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11ShaderResourceView> srv;
};
struct Constants { ImVec4 primary,secondary,params; };
struct Glyph { ImVec2 half,a,b; };
constexpr float density=4;
constexpr UINT width=832,height=576;
std::array<Glyph,std::size(symbolCodes)> glyphs{};
ComPtr<ID3D11PixelShader> textShader,silk;
ComPtr<ID3D11SamplerState> textSampler;
ComPtr<ID3D11VertexShader> triangle;
ComPtr<ID3D11Buffer> params;
ComPtr<ID3D11DeviceContext> context;
Target targets[2];
constexpr int fieldW=width/4,fieldH=height/4;
constexpr int decayHz=30;
constexpr float decayStep=1.f/decayHz;
constexpr float lightCutoff=.0035f;
// Store the peak of the overlapping fades at each future sample, rather
// than giving a texel to one stroke. Interpolate at the actual display rate.
template<int HoldMs,int FadeMs>
struct Envelope {
    // Reserve both endpoints around the current fractional frame.
    static constexpr int N=((HoldMs+FadeMs)*decayHz+999)/1000+2;
    std::array<float,N> levels{};

    void advance(int steps) {
        if (steps>=N) {levels.fill(0);return;}
        std::move(levels.begin()+steps,levels.end(),levels.begin());
        std::fill_n(levels.end()-steps,steps,0.f);
    }
    void add(float energy,float age) {
        constexpr float hold=HoldMs/1000.f,duration=FadeMs/1000.f;
        for (int k=0;k<N;++k) {
            const float u=std::clamp((age+k*decayStep-hold)/duration,0.f,1.f);
            const float weight=1-u*u*(3-2*u);
            levels[k]=std::max(levels[k],energy*weight);
        }
    }
    float value(float fraction) const {
        return levels[0]+fraction*(levels[1]-levels[0]);
    }
};
struct Trail {
    ImVec2 tip{};
    bool tracking=false,visible=false;
    float phase=0;
    struct Stroke {
        Envelope<160,740> color;
        Envelope<18,142> white;
    };
    std::array<Stroke,fieldW*fieldH> field{};
    struct Light {float color,white;bool active;};
    std::array<Light,fieldW*fieldH> light{};
    std::array<unsigned short,fieldW*fieldH> pixels{};
};
Trail trail;
ComPtr<ID3D11Texture2D> trailMap;
ComPtr<ID3D11ShaderResourceView> trailView;
ImU32 lastPrimary=0,lastSecondary=0;
float lastTime=-1;

constexpr char textSource[] = R"hlsl(
Texture2D image : register(t0);
SamplerState linearSampler : register(s0);

float4 main(float4 position : SV_POSITION, float4 color : COLOR0, float2 uv : TEXCOORD0) : SV_Target {
    uint w,h;
    image.GetDimensions(w,h);
    // Only the supersampled font atlas needs coverage integration.
    [branch] if (w!=2048) return color * image.SampleLevel(linearSampler,uv,0);
    float2 dx = ddx(uv);
    float2 dy = ddy(uv);
    // ImGui solid primitives share a white texel. Baked strokes use a single V row.
    float2 footprint = abs(dx) + abs(dy);
    [branch] if (footprint.y == 0) {
        if (footprint.x == 0)
            return color;
        return color * image.SampleLevel(linearSampler, uv, 0);
    }

    float4 total = 0;
    [unroll] for (int y = 0; y < 4; ++y) {
        [unroll] for (int x = 0; x < 4; ++x) {
            float2 p = uv + (x - 1.5) * (dx * 0.25) + (y - 1.5) * (dy * 0.25);
            total += image.SampleLevel(linearSampler, p, 0);
        }
    }
    float4 texel = total * (1.0 / 16.0);
    // Correct coverage only, leaving vertex opacity and RGB gradients intact.
    texel.a = pow(saturate(texel.a), 0.90);
    return texel * color;
}
)hlsl";

bool createTextShader(ID3D11Device* device) {
    ComPtr<ID3DBlob> code, errors;
    if (FAILED(D3DCompile(textSource, sizeof(textSource) - 1, "VELTRIUM text", nullptr, nullptr,
                          "main", "ps_4_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
        if (errors)
            OutputDebugStringA(static_cast<const char*>(errors->GetBufferPointer()));
        return false;
    }
    // stb packs glyph padding at the top and left. A transparent border also
    // protects glyphs at the rightmost and bottommost edges of the atlas.
    D3D11_SAMPLER_DESC sampler{};
    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
    sampler.BorderColor[0] = sampler.BorderColor[1] = sampler.BorderColor[2] = 1.f;
    sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sampler.MaxAnisotropy = 1;
    return SUCCEEDED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(),
                                                nullptr, &textShader)) &&
           SUCCEEDED(device->CreateSamplerState(&sampler, &textSampler));
}

void bindTextShader(const ImDrawList*, const ImDrawCmd*) {
    auto* state = static_cast<ImGui_ImplDX11_RenderState*>(ImGui::GetPlatformIO().Renderer_RenderState);
    state->DeviceContext->PSSetShader(textShader.Get(), nullptr, 0);
    state->DeviceContext->PSSetSamplers(0, 1, textSampler.GetAddressOf());
}

Resource resource(WORD id) {
    const HRSRC info = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
    if (!info)
        return {};
    const HGLOBAL handle = LoadResource(nullptr, info);
    if (!handle)
        return {};
    return {static_cast<BYTE*>(LockResource(handle)), SizeofResource(nullptr, info)};
}



constexpr char vertexSource[]=R"(
float4 main(uint id: SV_VertexID, out float2 uv: TEXCOORD0) : SV_Position {
    uv=float2((id<<1)&2,id&2);
    return float4(uv*float2(2,-2)+float2(-1,1),0,1);
})";

bool pipeline(ID3D11Device* device) {
    const auto shader=resource(103);
    ComPtr<ID3DBlob> vs,ps,errors;
    if (!shader.data || FAILED(D3DCompile(vertexSource,sizeof(vertexSource)-1,"triangle",nullptr,nullptr,
        "main","vs_4_0",0,0,&vs,nullptr))) return false;
    if (FAILED(D3DCompile(shader.data,shader.size,"silk",nullptr,nullptr,"main","ps_4_0",
                          D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&ps,&errors))) {
        if (errors) OutputDebugStringA(static_cast<const char*>(errors->GetBufferPointer()));
        return false;
    }
    D3D11_BUFFER_DESC cb{};
    cb.ByteWidth=sizeof(Constants);
    cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    if (FAILED(device->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&triangle)) ||
        FAILED(device->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&silk)) ||
        FAILED(device->CreateBuffer(&cb,nullptr,&params))) return false;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width=width; desc.Height=height;
    desc.ArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
    desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;
    for (auto& surface:targets) {
        if (&surface==&targets[1]) {desc.Width=width/3;desc.Height=height/3;}
        ComPtr<ID3D11Texture2D> image;
        if (FAILED(device->CreateTexture2D(&desc,nullptr,&image)) ||
            FAILED(device->CreateRenderTargetView(image.Get(),nullptr,&surface.rtv)) ||
            FAILED(device->CreateShaderResourceView(image.Get(),nullptr,&surface.srv))) return false;
    }
    desc.Width=fieldW;desc.Height=fieldH;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    desc.Format=DXGI_FORMAT_R8G8_UNORM;
    if (FAILED(device->CreateTexture2D(&desc,nullptr,&trailMap)) ||
        FAILED(device->CreateShaderResourceView(trailMap.Get(),nullptr,&trailView))) return false;
    device->GetImmediateContext(&context);
    return createTextShader(device);
}

bool fonts() {
    auto* atlas=ImGui::GetIO().Fonts;
    atlas->TexDesiredWidth=2048;
    atlas->TexGlyphPadding=10;
    auto add=[&](WORD id,const ImWchar* range) -> ImFont* {
        auto bytes=resource(id);
        if (!bytes.data || !bytes.size || bytes.size>INT_MAX) return nullptr;
        ImFontConfig cfg;
        cfg.OversampleH=cfg.OversampleV=1;
        cfg.FontDataOwnedByAtlas=false;
        cfg.RasterizerDensity=density;
        return atlas->AddFontFromMemoryTTF(bytes.data,static_cast<int>(bytes.size),16.f,&cfg,range);
    };
    static constexpr ImWchar range[]{symbolCodes[0],symbolCodes[std::size(symbolCodes)-1],0};
    ImFont* face=add(101,nullptr);
    ImFont* symbols=add(102,range);
    if (!face || !symbols || !atlas->Build()) return false;
    const float u=3*atlas->TexUvScale.x,v=3*atlas->TexUvScale.y;
    for (auto& g:face->Glyphs) {
        if (!g.Visible) continue;
        // Include transparent padding when integrating fractional glyph edges.
        g.X0-=3/density;g.X1+=3/density;g.Y0-=3/density;g.Y1+=3/density;
        g.U0-=u;g.U1+=u;g.V0-=v;g.V1+=v;
    }
    for (size_t i=0;i<glyphs.size();++i) {
        const auto* g=symbols->FindGlyphNoFallback(symbolCodes[i]);
        if (!g || !g->Visible) return false;
        const float w=g->X1-g->X0,h=g->Y1-g->Y0;
        const float f=.5f/std::max(w,h);
        glyphs[i]={{(w+6/density)*f,(h+6/density)*f},{g->U0-u,g->V0-v},{g->U1+u,g->V1+v}};
    }
    return true;
}
} // namespace

bool init(ID3D11Device* device) { return pipeline(device) && fonts(); }
void release() {
    lastTime=-1;
    trail.tracking=trail.visible=false;
    trail.phase=0;
    trail.field.fill({});
    trail.light.fill({});
    trail.pixels.fill(0);
    if (context) context->ClearState();
    for (auto& target:targets) target={};
    trailView.Reset();trailMap.Reset();
    silk.Reset();triangle.Reset();params.Reset();textShader.Reset();textSampler.Reset();context.Reset();
}

void renderSilk(ImU32 primary,ImU32 secondary,float time) {
    if (!trail.visible && time==lastTime && primary==lastPrimary && secondary==lastSecondary) return;
    lastPrimary=primary;lastSecondary=secondary;lastTime=time;
    auto* c=context.Get();
    D3D11_VIEWPORT viewport{0,0,float(width),float(height),0,1};
    c->IASetInputLayout(nullptr);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->VSSetShader(triangle.Get(),nullptr,0);
    c->PSSetShader(silk.Get(),nullptr,0);
    c->PSSetConstantBuffers(0,1,params.GetAddressOf());
    Constants data{ImGui::ColorConvertU32ToFloat4(primary),ImGui::ColorConvertU32ToFloat4(secondary),{time,0,0,0}};
    if (trail.visible) {
        data.params.z=1;
        c->PSSetSamplers(0,1,textSampler.GetAddressOf());
        c->PSSetShaderResources(0,1,trailView.GetAddressOf());
    }
    for (auto& surface:targets) {
        if (data.params.y>0) {viewport.Width=float(width/3);viewport.Height=float(height/3);}
        c->RSSetViewports(1,&viewport);
        c->UpdateSubresource(params.Get(),0,nullptr,&data,0,0);
        c->OMSetRenderTargets(1,surface.rtv.GetAddressOf(),nullptr);
        c->Draw(3,0);
        data.params.y=1;
    }
    c->OMSetRenderTargets(0,nullptr,nullptr);
    ID3D11ShaderResourceView* empty=nullptr;
    c->PSSetShaderResources(0,1,&empty);
}
ImTextureID texture(bool frosted) { return reinterpret_cast<ImTextureID>(targets[frosted].srv.Get()); }
void pointerLight(ImVec2 pos,bool active,float elapsed) {
    // Sweep the whole input segment, including between slow display frames.
    const ImVec2 b{pos.x*.25f,pos.y*.25f};
    const auto a=trail.tracking && active?trail.tip:b;
    trail.tip=b;
    trail.tracking=active;
    const float dx=b.x-a.x,dy=b.y-a.y,d2=dx*dx+dy*dy;
    const bool moved=active && d2>.001f;
    if (!moved && !trail.visible) return;
    const auto smooth=[](float t) {t=std::clamp(t,0.f,1.f);return t*t*(3-2*t);};
    trail.phase+=elapsed;
    const int steps=int(trail.phase/decayStep);
    trail.phase-=steps*decayStep;
    if (steps) {
        for (size_t i=0;i<trail.light.size();++i) {
            if (!trail.light[i].active) continue;
            trail.field[i].color.advance(steps);
            trail.field[i].white.advance(steps);
        }
    }
    if (moved) {
        constexpr float sigma=22.5f*.25f;
        constexpr int radius=19;
        const int x0=std::max(0,int(std::min(a.x,b.x))-radius);
        const int x1=std::min(fieldW,int(std::max(a.x,b.x))+radius+1);
        const int y0=std::max(0,int(std::min(a.y,b.y))-radius);
        const int y1=std::min(fieldH,int(std::max(a.y,b.y))+radius+1);
        const float strength=smooth(std::sqrt(d2)/std::max(.001f,elapsed*150));
        for (int y=y0;y<y1;++y) for (int x=x0;x<x1;++x) {
            const float px=x+.5f-a.x,py=y+.5f-a.y;
            const float t=std::clamp((px*dx+py*dy)/d2,0.f,1.f);
            const float ex=px-t*dx,ey=py-t*dy;
            const float squared=ex*ex+ey*ey;
            if (squared>radius*radius) continue;
            const float next=strength*std::exp(-squared/(2*sigma*sigma));
            if (next<lightCutoff) continue;
            const int index=y*fieldW+x;
            trail.light[index].active=true;
            auto& cell=trail.field[index];
            const float age=elapsed*(1-t)-trail.phase;
            cell.color.add(next,age);
            cell.white.add(next,age);
        }
    }
    // Filter brightness separately from hue so overlapping strokes do not blink.
    const float attack=1.f-std::exp(-elapsed*29.f);
    const float fraction=trail.phase/decayStep;
    bool visible=false;
    for (size_t i=0;i<trail.pixels.size();++i) {
        auto& light=trail.light[i];
        if (!light.active) continue;
        const auto& cell=trail.field[i];
        const float target=cell.color.value(fraction);
        if (target<lightCutoff) {
            trail.pixels[i]=0;
            light={};
            trail.field[i]={};
            continue;
        }
        visible=true;
        const float white=cell.white.value(fraction);
        light.color=std::min(target,light.color+(target-light.color)*attack);
        light.white=std::min(white,light.white+(white-light.white)*attack);
        const unsigned intensity=static_cast<unsigned>(light.color*255+.5f);
        const unsigned highlight=static_cast<unsigned>(light.white*255+.5f);
        trail.pixels[i]=static_cast<unsigned short>(intensity|(highlight<<8));
    }
    trail.visible=visible;
    if (visible) context->UpdateSubresource(trailMap.Get(),0,nullptr,trail.pixels.data(),fieldW*2,0);
    else lastTime=-1; // redraw the last clean frame when the silk is paused
}
void textPass(ImDrawList* draw,bool start) {
    draw->AddCallback(start?bindTextShader:ImDrawCallback_ResetRenderState,nullptr);
}
void symbol(ImDrawList* draw,Symbol id,ImVec2 center,float size,ImU32 ink) {
    const auto& g=glyphs[static_cast<unsigned>(id)];
    const float x=g.half.x*size,y=g.half.y*size;
    draw->PrimReserve(6,4);
    draw->PrimRectUV({center.x-x,center.y-y},{center.x+x,center.y+y},g.a,g.b,ink);
}
} // namespace veltrium::gfx
