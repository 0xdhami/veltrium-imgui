#include "ui.hpp"
#include "host.hpp"

namespace veltrium {
Menu menu;
View ui;

void Menu::select(int index) {
    page=index;
    // Opening a gear mid-transition must not restart the cards below it.
    for (auto& column:pages[page].columns) {
        int order=0;
        for (auto& card:column) {
            card.entryOrder=order;
            card.detailsAge=-1;
            order+=1+(card.expanded?static_cast<int>(card.rows.size()):0);
        }
    }
    age=0;
    pop={};
    binding=nullptr;
    blocked=true;
}
void Menu::palette(int index) {
    preset=index%static_cast<int>(std::size(presets));
    colors[0]=presets[preset][0];
    colors[1]=presets[preset][1];
}

float animate(const char* id,bool target,float speed) {
    const auto key=ImGui::GetID(id);
    auto& value=*ImGui::GetStateStorage()->GetFloatRef(key,target?1.f:0.f);
    return value=approach(value,target?1.f:0.f,speed);
}
Hit button(const char* id,Rect r,ImGuiMouseCursor cursor) {
    if (menu.blocked) return {};
    ImGui::SetCursorScreenPos(ui.at(r.x,r.y));
    const auto clicked=ImGui::InvisibleButton(id,{r.w*ui.scale,r.h*ui.scale});
    const bool hover=ImGui::IsItemHovered(),held=ImGui::IsItemActive();
    if (hover || held) ImGui::SetMouseCursor(cursor);
    return {clicked,hover,held};
}
void fill(Rect r,ImU32 c,float radius,ImDrawFlags flags) {
    if (r.w>0 && r.h>0)
        ui.draw->AddRectFilled(ui.at(r.x,r.y),ui.at(r.end(),r.bottom()),c,radius*ui.scale,flags);
}
void glass(Rect r,float opacity,float radius,ImU32 tint,ImDrawFlags flags) {
    const float round=radius*ui.scale;
    ui.draw->AddImageRounded(gfx::texture(menu.blur),ui.at(r.x,r.y),ui.at(r.end(),r.bottom()),
        {r.x/W,r.y/H},{r.end()/W,r.bottom()/H},IM_COL32_WHITE,round,flags);
    fill(r,fade(tint,opacity),radius,flags);
}
void ramp(Rect r,ImU32 a,ImU32 b,float radius,bool vertical) {
    if (r.w<=0 || r.h<=0) return;
    const int start=ui.draw->VtxBuffer.Size;
    fill(r,IM_COL32_WHITE,radius);
    const auto pos=ui.at(r.x,r.y);
    for (int i=start;i<ui.draw->VtxBuffer.Size;++i) {
        auto& v=ui.draw->VtxBuffer[i];
        const float along=vertical?(v.pos.y-pos.y)/r.h:(v.pos.x-pos.x)/r.w;
        v.col=fade(blend(a,b,sat(along/ui.scale)),(v.col>>24)/255.f);
    }
}
void glow(float x,float y,float radius,ImU32 col,float opacity) {
    if (!menu.glow || opacity<.005f) return;
    const auto center=ui.at(x,y);
    const float extent=radius*ui.scale;
    constexpr int steps=24;
    ui.draw->PrimReserve(steps*3,steps+1);
    const auto base=static_cast<ImDrawIdx>(ui.draw->_VtxCurrentIdx);
    const auto uv=ImGui::GetFontTexUvWhitePixel();
    ui.draw->PrimWriteVtx(center,uv,fade(col,opacity*.68f));
    for (int i=0;i<steps;++i) {
        const float a=6.2831853f*i/steps;
        ui.draw->PrimWriteVtx({center.x+extent*std::cos(a),center.y+extent*std::sin(a)},uv,fade(col,0));
        ui.draw->PrimWriteIdx(base);
        ui.draw->PrimWriteIdx(static_cast<ImDrawIdx>(base+1+i));
        ui.draw->PrimWriteIdx(static_cast<ImDrawIdx>(base+1+(i+1)%steps));
    }
}
void symbol(Symbol id,float x,float y,float size,ImU32 color,float angle) {
    const auto p=ui.at(x,y);
    const int first=ui.draw->VtxBuffer.Size;
    gfx::symbol(ui.draw,id,p,size*ui.scale,color);
    if (angle==0) return;
    const float c=std::cos(angle),s=std::sin(angle);
    for (int i=first;i<ui.draw->VtxBuffer.Size;++i) {
        auto& q=ui.draw->VtxBuffer[i].pos;
        const float dx=q.x-p.x,dy=q.y-p.y;
        q={p.x+dx*c-dy*s,p.y+dx*s+dy*c};
    }
}
float measure(const char* str,float size) {
    return ImGui::GetFont()->CalcTextSizeA(size,FLT_MAX,0,str).x;
}
void label(float x,float cy,const char* str,ImU32 color,float size,float align) {
    if (align>0) x-=measure(str,size)*align;
    const auto p=ui.at(x,cy-size*.5f);
    const ImVec2 snap{std::round(p.x),std::round(p.y)};
    const int first=ui.draw->VtxBuffer.Size;
    ui.draw->AddText(ImGui::GetFont(),size*ui.scale,snap,color,str);
    // Move the line as one unit with the glass during fractional scrolling.
    for (int i=first;i<ui.draw->VtxBuffer.Size;++i) {
        auto& q=ui.draw->VtxBuffer[i].pos;
        q.x+=p.x-snap.x;q.y+=p.y-snap.y;
    }
}
void clip(Rect r) {ImGui::PushClipRect(ui.at(r.x,r.y),ui.at(r.end(),r.bottom()),true);}
void unclip() {ImGui::PopClipRect();}
void transform(int start,float x,float y,float scale,float alpha) {
    if (scale==1 && alpha==1) return;
    const auto p=ui.at(x,y);
    for (int i=start;i<ui.draw->VtxBuffer.Size;++i) {
        auto& v=ui.draw->VtxBuffer[i];
        v.pos={mix(p.x,v.pos.x,scale),mix(p.y,v.pos.y,scale)};
        v.col=fade(v.col,alpha);
    }
}
namespace {
void theme() {
    for (int i=0;i<2;++i) {
        auto& c=menu.live[i];
        const auto to=ImGui::ColorConvertU32ToFloat4(menu.colors[i]);
        c.x=approach(c.x,to.x,14);c.y=approach(c.y,to.y,14);c.z=approach(c.z,to.z,14);
    }
    menu.first=ImGui::ColorConvertFloat4ToU32(menu.live[0]);
    menu.second=ImGui::ColorConvertFloat4ToU32(menu.live[1]);
}

void header() {
    const auto drag=button("##drag",{106,0,682,42},ImGuiMouseCursor_Arrow);
    if (drag.held && !menu.dragging) {
        menu.dragging=true;menu.dragStart=ImGui::GetIO().MousePos;menu.initial=menu.delta;
    }
    glass({0,0,W,42},.70f,menuRadius,rgb(0x202023),ImDrawFlags_RoundCornersTop);
    for (int i=0;i<3;++i) {
        const float x=27.f+31.4f*i;
        ImGui::PushID(i);
        const Hit hit=button("##social",{x-13,7,26,28});
        const float t=animate("##socialFade",hit.over);
        symbol(static_cast<Symbol>(i),x,21,14.f+t,blend(fade(white,.65f),white,t));
        if (hit.click) {
            menu.pop={};menu.pop.kind=Pop::Social;
            menu.pop.rect={12,43,207,58};menu.pop.social=i;menu.blocked=true;
        }
        ImGui::PopID();
    }
    glow(390,20,22,menu.first,.23f);
    const ImVec2 mark[]{ui.at(380,12),ui.at(386,13.6f),ui.at(390,21.3f),
        ui.at(393,16),ui.at(400,12),ui.at(392,29.5f),ui.at(390,27.4f),ui.at(388.6f,29.5f)};
    const int begin=ui.draw->VtxBuffer.Size;
    ui.draw->AddConcavePolyFilled(mark,8,white);
    for (int i=begin;i<ui.draw->VtxBuffer.Size;++i) {
        auto& point=ui.draw->VtxBuffer[i];
        const float t=sat(((point.pos.x-ui.origin.x)/ui.scale-381.f)/18);
        point.col=fade(blend(menu.first,menu.second,t),(point.col>>24)/255.f);
    }
    label(407.5f,20.8f,"Veltrium",white,13.25f);
    const auto close=button("##close",{792,3,37,36});
    const float over=animate("##closing",close.over);
    symbol(Symbol::Close,813,21,7.4f+over,fade(white,.18f+over*.8f));
    if (close.click) menu.quit=true;
}

void rail() {
    glass({0,top,side,H-top},.70f,menuRadius,black,ImDrawFlags_RoundCornersBottomLeft);
    label(14,59,"FEATURES",fade(grey,.65f),11.2f);
    label(14,281,"WORKSPACE",fade(grey,.65f),11.2f);
    for (int i=0;i<12;++i) {
        ImGui::PushID(20+i);
        const bool highlight=menu.page==i;
        const float y=i<6?86+31.8f*i:308+31.8f*(i-6);
        const auto hit=button("##nav",{14,y-15.8f,122,31.6f});
        const float a=animate("##current",highlight,16);
        const float b=animate("##hot",hit.over,19);
        const Rect plate{14-b*2,y-15.8f,122+4*b,31.6f};
        fill(plate,fade(rgb(0x09090c),.38f*a+.19f*b),5);
        glow(32,y,17,menu.first,a*.2f);
        symbol(static_cast<Symbol>(int(Symbol::Legit)+i),32,y,14.35f+b*.65f,
               blend(blend(fade(white,.64f),white,b*.5f),menu.first,a));
        label(49,y,menu.pages[i].name,blend(rgb(0xbab9c0),white,std::max(a,b)),13.4f);
        if (a>.01f) symbol(Symbol::Right,119,y,5.4f,fade(grey,.55f*a));
        if (hit.click) menu.select(i);
        ImGui::PopID();
    }
    for (int i=0;i<2;++i) {
        ImGui::PushID(60+i);
        const float x=32.f+52*i;
        const Hit hit=button("##color",{x-15,533,30,31});
        const float t=animate("##lit",hit.over);
        const auto c=i?menu.second:menu.first;
        glow(x,549,20,c,.15f+.28f*t);
        ui.draw->AddCircleFilled(ui.at(x,549),(10.5f+t)*ui.scale,c,32);
        if (hit.click) colorEditor(menu.colors[i],i?55.f:18.f,236);
        ImGui::PopID();
    }
    const auto next=button("##cycle",{113,534,28,30});
    if (next.click) menu.palette(menu.preset+1);
    const float hover=animate("##next",next.over);
    symbol(Symbol::Reset,128.5f,549,14+hover,white,hover*.8f);
}

// The two column sequences advance independently, one beat per header or control.
constexpr float stagger=.12f;
float arrive(float elapsed) {
    const float t=sat(elapsed/.5f)-1;
    return 1+t*t*(1.4f+2.4f*t);
}
void card(Card& item,Rect r,float elapsed) {
    const int first=ui.draw->VtxBuffer.Size;
    const bool mouse=!menu.blocked && ui.mouse.y>top && r.contains(ui.mouse);
    const float hover=animate("##hover",mouse,10.7f);
    const float on=animate("##enabled",item.enabled);
    const float expanded=item.open;
    const bool blocked=menu.blocked;
    if (elapsed<.16f) menu.blocked=true;
    const float x=r.x+13.5f,y=r.y,end=r.end()-13.5f;
    glass(r,.70f+.035f*hover);
    const auto headerHit=button("##head",{x-10,y,r.w-79,56});
    const auto gear=button("##gear",{end-52,y+15,23,27});
    if (gear.click || headerHit.click) {
        item.expanded=!item.expanded;
        if (item.expanded && item.open<.1f) item.detailsAge=0;
        menu.binding=nullptr;
    }
    const float turn=animate("##gearLight",gear.over);
    const float gy=y+28.5f;
    label(x,y+21.1f,item.title,fade(white,.58f+.42f*on));
    label(x,y+37.2f,item.caption,fade(grey,.61f+.39f*on),11.95f);
    const float gx=end-41;
    glow(gx,gy,13,menu.first,.14f*expanded+.19f*turn);
    symbol(Symbol::Settings,gx,gy,10.4f+turn,blend(fade(grey,.72f),menu.first,std::max(expanded,turn)),turn*.75f);
    animateSwitch(end-25.5f,gy,item.enabled);

    if (expanded>.01f) {
        if (expanded<1) clip({r.x,r.y+56,r.w,r.h-56});
        const int start=ui.draw->VtxBuffer.Size;
        fill({r.x+1,y+56,r.w-2,.8f},fade(white,.065f));
        if (!item.expanded || expanded<.82f) menu.blocked=true;
        float cy=y+77+4*(1-expanded),age=item.detailsAge<0?elapsed:item.detailsAge+stagger;
        for (auto& row:item.rows) {
            age-=stagger;
            if (age<=0) break;
            const int rowStart=ui.draw->VtxBuffer.Size;
            ImGui::PushID(&row);
            const bool wasBlocked=menu.blocked;
            if (age<.16f) menu.blocked=true;
            renderRow(row,x,cy,end);
            menu.blocked=wasBlocked || menu.pop.active();
            ImGui::PopID();
            transform(rowStart,r.x+r.w*.5f,cy,arrive(age),ease(age/.17f));
            cy+=30;
        }
        transform(start,x,y,1,expanded*(.66f+.34f*on));
        if (expanded<1) unclip();
    }
    menu.blocked=blocked||menu.pop.active();
    // Keep the overshoot inside each half of the gutter even if both
    // columns are settling simultaneously. The inner rows have more room.
    const float rise=arrive(elapsed);
    const float size=rise<=1 ? rise*(1+.015f*hover)
        : 1+.015f*hover+.21f*(rise-1)*(1-hover);
    transform(first,r.x+r.w/2,r.y+r.h/2,size,ease(elapsed/.17f));
}
void columns() {
    Page& page=menu.pages[menu.page];
    ImGui::PushID(&page);
    clip({side,top,W-side,H-top});
    for (int col=0;col<2;++col) {
        auto& items=page.columns[col];
        auto& scroll=page.scroll[col];
        auto& target=page.target[col];
        const float x=side+margin+(cardWidth+gutter)*col;
        float total=margin;
        const auto height=[](const Card& c){
            return mix(56.f,69.f+30.f*c.rows.size(),c.open);
        };
        for (auto& item:items) {
            item.open=approach(item.open,item.expanded?1.f:0.f,16.3f);
            if (item.detailsAge>=0) item.detailsAge+=dt();
            total+=height(item)+6;
        }
        const float maxScroll=std::max(0.f,total-6+margin+top-H);
        const Rect column{x-4,top,cardWidth+8,H-top};
        if (column.contains(ui.mouse)&&!menu.blocked) target-=ImGui::GetIO().MouseWheel*64;
        target=std::clamp(target,0.f,maxScroll);
        scroll=approach(scroll,target,15.4f);
        float y=top+margin-scroll;
        for (auto& item:items) {
            const float h=height(item);
            const float elapsed=menu.age-stagger*item.entryOrder;
            if (elapsed>0 && y+h>top && y<H) {
                ImGui::PushID(&item);
                card(item,{x,y,cardWidth,h},elapsed);
                ImGui::PopID();
            }
            y+=h+6;
        }
    }
    unclip();
    ImGui::PopID();
}
void input() {
    const auto& io=ImGui::GetIO();
    if (menu.binding) {
        for (int i=ImGuiKey_NamedKey_BEGIN;i<ImGuiKey_NamedKey_END;++i) {
            const auto k=static_cast<ImGuiKey>(i);
            if (k==ImGuiKey_MouseWheelX || k==ImGuiKey_MouseWheelY || !ImGui::IsKeyPressed(k,false)) continue;
            menu.binding->key=k==ImGuiKey_Backspace?ImGuiKey_None:k;menu.binding=nullptr;
            break;
        }
    } else if (!io.WantTextInput) {
        if (ImGui::IsKeyPressed(ImGuiKey_Insert,false)) {menu.visible=!menu.visible;menu.pop={};}
        if (io.KeyCtrl) {
            if (ImGui::IsKeyPressed(ImGuiKey_Equal)) menu.zoom+=.1f;
            if (ImGui::IsKeyPressed(ImGuiKey_Minus)) menu.zoom-=.1f;
            if (ImGui::IsKeyPressed(ImGuiKey_0)) menu.zoom=1;
        }
    }
    const float fit=std::min(io.DisplaySize.x/(W+24),io.DisplaySize.y/(H+24));
    const float base=std::min(fit,std::max(1.25f,std::min(io.DisplaySize.x/1280,io.DisplaySize.y/720)));
    menu.zoom=std::clamp(menu.zoom,.65f,fit/base);
    menu.zoomLive=approach(menu.zoomLive,menu.zoom,22.f);
    ui.scale=std::min(base*menu.zoomLive,fit);
    if (menu.dragging && !ImGui::IsMouseDown(0)) menu.dragging=false;
    if (menu.dragging) {
        menu.delta={menu.initial.x+io.MousePos.x-menu.dragStart.x,menu.initial.y+io.MousePos.y-menu.dragStart.y};
    }
    const float x=(io.DisplaySize.x-W*ui.scale)*.5f,y=(io.DisplaySize.y-H*ui.scale)*.5f;
    menu.delta={std::clamp(menu.delta.x,-x,x),std::clamp(menu.delta.y,-y,y)};
    ui.origin={x+menu.delta.x,y+menu.delta.y};
    ui.mouse={(io.MousePos.x-ui.origin.x)/ui.scale,(io.MousePos.y-ui.origin.y)/ui.scale};
    menu.blocked=menu.pop.active();
    if (menu.blocked && ImGui::IsMouseClicked(0) && !menu.pop.rect.contains(ui.mouse))
        menu.pop.dismiss();
    menu.blocked|=!menu.visible;
}
} // namespace

bool initialize(ID3D11Device* device) {
    menu=Menu{};
    catalog();
    menu.select(0);
    return gfx::init(device);
}
bool escape() {
    if (menu.binding) {menu.binding=nullptr;return true;}
    if (menu.pop.active()) {menu.pop.dismiss();return true;}
    return false;
}
bool closeRequested() {return menu.quit;}
void frame() {
    const auto& io=ImGui::GetIO();
    if (io.DisplaySize.x<1 || io.DisplaySize.y<1) return;
    ImGui::GetBackgroundDrawList()->AddRectFilled({0,0},io.DisplaySize,rgb(0x0e0d11));
    ImGui::SetNextWindowPos({0,0});
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});
    ImGui::Begin("##Veltrium",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoBackground|
        ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoScrollWithMouse);
    ui.draw=ImGui::GetWindowDrawList();
    input();
    menu.show=approach(menu.show,menu.visible?1.f:0.f);
    const bool track=menu.visible && menu.glow && !menu.dragging && Rect{0,0,W,H}.contains(ui.mouse);
    gfx::pointerLight(ui.mouse,track,dt(),ImGui::IsMouseClicked(0));
    if (menu.show>0) {
        if (menu.animate) menu.time+=dt();
        menu.age+=dt();
        theme();
        gfx::renderSilk(menu.first,menu.second,menu.time);
        const int first=ui.draw->VtxBuffer.Size;
        for (int j=1;j<=16;++j)
            ui.draw->AddRect(ui.at(-float(j),5.f-j),ui.at(W+j,H+j+5),fade(IM_COL32_BLACK,.17f*(1-j/17.f)),
                             (menuRadius+j)*ui.scale,0,ui.scale*2);
        ui.draw->AddImageRounded(gfx::texture(false),ui.at(0,0),ui.at(W,H),{0,0},{1,1},IM_COL32_WHITE,menuRadius*ui.scale);
        gfx::textPass(ui.draw,true);
        header();
        rail();
        columns();
        popup();
        gfx::textPass(ui.draw,false);
        transform(first,0,0,1,menu.show);
    }
    ImGui::End();ImGui::PopStyleVar();
}
void shutdown() {gfx::release();}
} // namespace veltrium
