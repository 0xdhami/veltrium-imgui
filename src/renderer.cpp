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
struct Trail {
    Target buffers[2][2];
    ComPtr<ID3D11PixelShader> shader;
    ComPtr<ID3D11SamplerState> sampler;
    ImVec2 raw{},first{},second{},tip{};
    float idle=0;
    int current=0;
    bool tracking=false,visible=false;
};
Trail trail;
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
    desc.Width=width/2;desc.Height=height/2;
    for (auto& pair:trail.buffers) {
        for (auto& target:pair) {
            desc.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;
            ComPtr<ID3D11Texture2D> image;
            if (FAILED(device->CreateTexture2D(&desc,nullptr,&image)) ||
                FAILED(device->CreateRenderTargetView(image.Get(),nullptr,&target.rtv)) ||
                FAILED(device->CreateShaderResourceView(image.Get(),nullptr,&target.srv))) return false;
        }
    }
    D3D11_SAMPLER_DESC sampler{};
    sampler.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D11_TEXTURE_ADDRESS_BORDER;
    sampler.ComparisonFunc=D3D11_COMPARISON_NEVER;
    sampler.MaxAnisotropy=1;
    if (FAILED(device->CreateSamplerState(&sampler,&trail.sampler))) return false;
    if (FAILED(D3DCompile(shader.data,shader.size,"wake",nullptr,nullptr,"advect","ps_4_0",
                          D3DCOMPILE_OPTIMIZATION_LEVEL3,0,ps.ReleaseAndGetAddressOf(),errors.ReleaseAndGetAddressOf()))) {
        if (errors) OutputDebugStringA(static_cast<const char*>(errors->GetBufferPointer()));
        return false;
    }
    if (FAILED(device->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&trail.shader))) return false;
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
    if (context) context->ClearState();
    for (auto& target:targets) target={};
    trail={};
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
        c->PSSetShaderResources(0,1,trail.buffers[trail.current][1].srv.GetAddressOf());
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
void pointerLight(ImVec2 pos,bool active,float elapsed,bool tapped) {
    auto& w=trail;
    if (!w.tracking && active) w.raw=w.first=w.second=w.tip=pos;
    const bool moved=active && (w.raw.x!=pos.x || w.raw.y!=pos.y);
    w.tracking=active;
    tapped=tapped && active;
    const auto start=w.tip;
    if (active) {
        // Smooth only the ink source. Integrate the input segment in small
        // time steps so a rapid sweep draws the same arc at 60 and 240 Hz.
        const int steps=std::clamp(int(std::ceil(elapsed*600)),1,40);
        const float gain=1-std::exp(-elapsed*65/steps);
        const auto lerp=[](ImVec2 a,ImVec2 b,float t) {
            return ImVec2{a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t};
        };
        for (int i=1;i<=steps;++i) {
            w.first=lerp(w.first,lerp(w.raw,pos,float(i)/steps),gain);
            w.second=lerp(w.second,w.first,gain);
            w.tip=lerp(w.tip,w.second,gain);
        }
        w.raw=pos;
    }
    const float dx=w.tip.x-start.x,dy=w.tip.y-start.y;
    const bool emit=tapped || dx*dx+dy*dy>144*elapsed*elapsed;
    if (!emit && !w.visible) return;
    w.idle=(moved || tapped)?0:w.idle+elapsed;
    if (w.idle>=1.03f) {
        w.visible=false;
        lastTime=-1;
        return;
    }
    auto* c=context.Get();
    auto& read=w.buffers[w.current];
    auto& write=w.buffers[1-w.current];
    if (!w.visible) {
        constexpr float zero[4]{};
        for (const auto& target:read) c->ClearRenderTargetView(target.rtv.Get(),zero);
    }
    const D3D11_VIEWPORT viewport{0,0,float(width/2),float(height/2),0,1};
    c->RSSetViewports(1,&viewport);
    c->IASetInputLayout(nullptr);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->VSSetShader(triangle.Get(),nullptr,0);
    c->PSSetShader(w.shader.Get(),nullptr,0);
    c->PSSetSamplers(0,1,w.sampler.GetAddressOf());
    const Constants input{{start.x,start.y,w.tip.x,w.tip.y},{active?pos.x:0,active?pos.y:0,
                           w.tip.x-w.first.x,w.tip.y-w.first.y},
                          {elapsed,tapped?1.f:0.f,w.idle,0}};
    c->UpdateSubresource(params.Get(),0,nullptr,&input,0,0);
    c->PSSetConstantBuffers(0,1,params.GetAddressOf());
    ID3D11ShaderResourceView* views[]{read[0].srv.Get(),read[1].srv.Get()};
    ID3D11RenderTargetView* outputs[]{write[0].rtv.Get(),write[1].rtv.Get()};
    c->PSSetShaderResources(1,2,views);
    c->OMSetRenderTargets(2,outputs,nullptr);
    c->Draw(3,0);
    c->OMSetRenderTargets(0,nullptr,nullptr);
    ID3D11ShaderResourceView* empty[2]{};
    c->PSSetShaderResources(1,2,empty);
    w.current=1-w.current;
    w.visible=true;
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
