#include "host.hpp"
#include "ui.hpp"
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <cstring>
#include <iostream>
#include <stdexcept>

namespace {
using namespace veltrium;
void require(bool b,const char* why) {if (!b) throw std::runtime_error(why);}
void frames(int count=1) {
    for (int i=0;i<count;++i) {
        ImGui::NewFrame();
        frame();
        ImGui::Render();
        require(ImGui::GetDrawData()->TotalVtxCount>0,"blank frame");
    }
}
void move(float x,float y) {
    const auto p=ui.at(x,y);
    ImGui::GetIO().AddMousePosEvent(p.x,p.y);
    frames();
}
void click(float x,float y) {
    move(x,y);
    ImGui::GetIO().AddMouseButtonEvent(0,true);frames();
    ImGui::GetIO().AddMouseButtonEvent(0,false);frames(2);
}
void key(ImGuiKey k) {
    ImGui::GetIO().AddKeyEvent(k,true);frames();
    ImGui::GetIO().AddKeyEvent(k,false);frames(2);
}
void checkTrail(ID3D11Device* device) {
    using Microsoft::WRL::ComPtr;
    ComPtr<ID3D11DeviceContext> context;
    device->GetImmediateContext(&context);
    auto* view=reinterpret_cast<ID3D11ShaderResourceView*>(gfx::texture(false));
    ComPtr<ID3D11Resource> silk;
    view->GetResource(&silk);
    D3D11_TEXTURE2D_DESC desc{};
    constexpr int patchSize=48,stride=patchSize*4,center=(patchSize/2)*stride+2*patchSize;
    desc.Width=desc.Height=patchSize;
    desc.ArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
    desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.Usage=D3D11_USAGE_STAGING;
    desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> patch;
    require(SUCCEEDED(device->CreateTexture2D(&desc,nullptr,&patch)),"trail readback");
    const auto sample=[&](size_t palette=1) {
        // Freeze the fabric at a dark fold. Only the pointer may change it.
        gfx::renderSilk(presets[palette][0],presets[palette][1],47.85f);
        const D3D11_BOX box{490-patchSize/2,134-patchSize/2,0,490+patchSize/2,134+patchSize/2,1};
        context->CopySubresourceRegion(patch.Get(),0,0,0,0,silk.Get(),0,&box);
        D3D11_MAPPED_SUBRESOURCE data{};
        require(SUCCEEDED(context->Map(patch.Get(),0,D3D11_MAP_READ,0,&data)),"sample trail");
        const auto* rgbBytes=static_cast<const unsigned char*>(data.pData);
        std::array<unsigned char,patchSize*stride> result{};
        for (int y=0;y<patchSize;++y)
            std::memcpy(result.data()+y*stride,rgbBytes+y*data.RowPitch,stride);
        context->Unmap(patch.Get(),0);
        return result;
    };
    const auto base=sample();
    for (int hz:{60,120,144,240,360}) {
        const float step=1.f/hz;
        gfx::pointerLight({390,134},true,step);
        const int steps=hz/30;
        for (int i=1;i<=steps;++i)
            gfx::pointerLight({390+200.f*i/steps,134},true,step);
        const auto rest=[&](int n) {
            for (int i=0;i<n;++i) gfx::pointerLight({590,134},true,step);
        };
        rest(hz/15);
        const auto tip=sample();
        require(tip[center]>base[center]+90 && tip[center+1]>base[center+1]+45,"white head between input events");
        const int flank=center+9*stride;
        require(tip[flank+1]<tip[center+1]-28 && tip[flank+2]>base[flank+2]+65,
                "narrow highlight with colored edges");
        rest(hz/6);
        const auto tail=sample();
        require(tail[center+2]>base[center+2]+90 && tail[center+1]<base[center+1]+25,"colored trail");
        rest(hz);
        require(sample()==base,"clean fade with paused silk");
        gfx::pointerLight({},false,step);
    }
    // A stationary click must leave a small highlight even without a drag.
    gfx::pointerLight({490,134},true,1.f/60);
    require(sample()==base,"stationary cursor created a mark");
    gfx::pointerLight({490,134},true,1.f/60,true);
    const auto tap=sample();
    require(tap[center+1]>base[center+1]+90 && tap[center+1]>tap[center+4*12+1]+55,"localized tap");
    for (int i=0;i<13;++i) gfx::pointerLight({490,134},true,1.f/60);
    const auto afterTap=sample();
    require(afterTap[center+2]>base[center+2]+30 && afterTap[center+1]<tap[center+1]-40,"tap transition");
    for (int i=0;i<60;++i) gfx::pointerLight({490,134},true,1.f/60);
    require(sample()==base,"tap failed to dissipate");
    // A slower fourth lap overlaps a brighter, older stroke. Adjacent points
    // must fade together even where the two passes have equal brightness.
    std::array<decltype(sample()),std::size(presets)> clean{};
    for (size_t i=0;i<clean.size();++i) clean[i]=sample(i);
    constexpr float step=1.f/120;
    gfx::pointerLight({490,134},true,step);
    for (int count:{24,24,24,48}) for (int i=1;i<=count;++i) {
        const float a=6.2831853f*i/count;
        gfx::pointerLight({464+26*std::cos(a),134+26*std::sin(a)},true,step);
    }
    for (int i=0;i<36;++i) gfx::pointerLight({490,134},true,step);
    for (size_t i=0;i<clean.size();++i) {
        const auto loop=sample(i);
        const auto delta=[&](int index){return loop[index]-clean[i][index];};
        require(std::max({delta(center),delta(center+1),delta(center+2)})>15,"circle faded too early");
        // Measure changes in slope across four pixels after subtracting the silk.
        for (int y=2;y<patchSize-2;++y) for (int x=2;x<patchSize-2;++x) {
            for (int channel=0;channel<3;++channel) {
                const int p=y*stride+4*x+channel;
                for (int d:{8,2*stride})
                    require(std::abs(delta(p-d)-2*delta(p)+delta(p+d))<=10,"jagged circular trail");
            }
        }
    }
    for (int i=0;i<120;++i) gfx::pointerLight({490,134},true,step);
    for (size_t i=0;i<clean.size();++i)
        require(sample(i)==clean[i],"circle left a persistent patch");
    gfx::pointerLight({},false,step);
}
void exercise() {
    auto& io=ImGui::GetIO();
    io.IniFilename=nullptr;
    io.DisplaySize={1920,1080};
    io.DeltaTime=1.f/60;
    frames(3);
    require(menu.time>.04f && ui.origin.x==336 && ui.origin.y==108,"large menu origin and silk time");
    menu.animate=false;
    frames(118);
    auto& p=menu.pages[0];auto& left=p.columns[0];auto& right=p.columns[1];
    click(462,83);require(!left[0].enabled,"switch");
    click(462,83);require(left[0].enabled,"switch on");
    click(466,195);require(left[1].rows[0].checked,"checkbox");
    click(466,195);require(!left[1].rows[0].checked,"checkbox reverse");
    click(466,195);require(left[1].rows[0].checked,"checkbox restart");
    click(448,231);require(std::abs(left[1].rows[1].value-6.6f)<.2f,"smoothing");
    click(406,255);
    require(menu.pop.active() && menu.pop.reveal>0 && menu.pop.reveal<.4f,"dropdown opening");
    const float opening=menu.pop.reveal;
    frames(8);
    require(menu.pop.kind==Pop::List && menu.pop.reveal>opening,"options");
    click(376,menu.pop.rect.y+55);require(left[1].rows[2].choice==2,"angle choice");
    require(!menu.pop.active() && menu.pop.closing && menu.pop.reveal>0,"dropdown closing");
    frames(10);
    require(menu.pop.kind==Pop::None,"dropdown finish");
    click(378,284);io.AddInputCharactersUTF8("sample");frames(3);
    require(std::string(left[1].rows[3].buffer)=="sample","filter text");
    click(702,289);frames(8);require(menu.pop.kind==Pop::List,"hit regions");
    click(705,menu.pop.rect.y+34);
    require(right[2].rows[1].choice==3 && escape(),"multiple choice");
    click(696,266);require(right[2].rows[0].value<20,"range slider");
    click(433,83);frames(38);
    click(410,491);frames(15);
    require(menu.pop.active() && menu.pop.above && menu.pop.rect.bottom()<478,"upward dropdown");
    require(escape(),"close upward dropdown");
    frames(2);
    click(410,491);
    require(menu.pop.active() && menu.pop.reveal>.55f,"reverse dropdown mid-close");
    frames(10);click(410,menu.pop.rect.y+56);
    require(left[2].rows[1].choice==7 && escape(),"upward option hit area");
    click(433,83);frames(38);
    click(433,479);frames(20);
    require(left[3].expanded && left[3].open>.99f,"recoil expansion");
    move(312,361);io.AddMouseWheelEvent(0,-4);frames(32);
    require(p.scroll[0]>100 && p.scroll[1]==0,"independent scroll");
    click(400,618-p.scroll[0]);
    require(menu.binding!=nullptr,"capture key");
    key(ImGuiKey_K);require(left[3].rows[3].key==ImGuiKey_K,"saved binding");
    click(128,549);frames(36);
    require(menu.first==presets[1][0] && menu.second==presets[1][1],"gradient preset");
    click(32,549);frames(10);
    require(menu.pop.kind==Pop::Editor,"color editor");
    const auto previous=menu.colors[0];
    click(151,450);click(201,333);
    require(menu.colors[0]!=previous,"live HSV change");
    click(86,487);require(menu.colors[0]==previous,"original color");
    require(escape(),"dismiss picker");
    click(85,549);require(menu.pop.color==&menu.colors[1] && escape(),"second picker");
    for (int i=1;i<12;++i) {
        click(66,i<6?86+31.8f*i:308+31.8f*(i-6));
        frames(48);
        require(menu.page==i,"navigation");
        for (auto& column:menu.pages[i].columns) for(auto& card:column) {
            require(measure(card.title,13.25f)<231 && measure(card.caption,11.95f)<294,"card label overflow");
        }
    }
    click(465,161);require(menu.blur==false,"glass switch");
    click(60,86);frames(120);
    for (int hz:{60,120,144,240,360}) {
        io.DeltaTime=1.f/hz;
        const auto initial=left[0].open;
        left[0].expanded=true;frames(hz/10);
        const float expected=1-(1-initial)*std::exp(-16.3f*(hz/10)/hz);
        require(std::abs(left[0].open-expected)<.001f,"expansion rate");
        frames(hz/3-hz/10);
        require(left[0].open>.99f,"expand timing");
        left[0].expanded=false;frames(hz/4);
        require(left[0].open<.02f,"collapse timing");
    }
    io.DeltaTime=1.f/60;
    for (auto size:{ImVec2{1280,720},ImVec2{800,500},ImVec2{2560,1440},ImVec2{3840,2160}}) {
        io.DisplaySize=size;frames(3);
        require(ui.origin.x>=0 && ui.origin.y>=0 && ui.at(W,H).x<=size.x && ui.at(W,H).y<=size.y,"bounds");
    }
    key(ImGuiKey_Insert);require(!menu.visible,"hide");
    key(ImGuiKey_Insert);require(menu.visible,"show");
    click(813,21);require(closeRequested(),"close button");
}
}
int main() {
    using Microsoft::WRL::ComPtr;
    ComPtr<ID3D11Device> device;
    ImGui::CreateContext();
    int result=0;
    try {
        require(SUCCEEDED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,
                D3D11_SDK_VERSION,&device,nullptr,nullptr)),"D3D device");
        require(veltrium::initialize(device.Get()),"renderer initialization");
        checkTrail(device.Get());
        exercise();
        std::cout<<"Veltrium checks passed\n";
    } catch (const std::exception& e) {
        std::cerr<<e.what()<<" at frame "<<ImGui::GetFrameCount()<<"\n";result=1;
    }
    veltrium::shutdown();
    ImGui::DestroyContext();
    return result;
}
