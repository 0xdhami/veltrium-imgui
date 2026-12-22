#include "ui.hpp"
#include <cstdio>
#include <cstring>
#include <charconv>

namespace veltrium {
namespace {
void dot(float x,float y,float r,ImU32 ink) {
    ui.draw->AddCircleFilled(ui.at(x,y),ui.scale*r,ink,24);
}
void outline(Rect r,float radius,ImU32 ink) {
    ui.draw->AddRect(ui.at(r.x,r.y),ui.at(r.end(),r.bottom()),ink,ui.scale*radius,0,.85f*ui.scale);
}
void checkbox(Rect box,bool checked,bool hovered,bool compact) {
    // A single reversible timeline keeps rapid clicks continuous.
    auto& progress=*ImGui::GetStateStorage()->GetFloatRef(ImGui::GetID("checkFill"),checked?1.f:0.f);
    progress=sat(progress+dt()*(checked?1.f/.19f:-1.f/.155f));
    const float tint=ease(progress/.83f);
    const float tick=ease((progress-.18f)/.82f);
    const float x=box.x+box.w*.5f,y=box.y+box.h*.5f;
    const auto bg=compact?fade(black,.48f):fade(rgb(0x202024),hovered?.85f:.53f);
    ramp(box,blend(bg,menu.first,tint),blend(bg,menu.second,tint),3);
    if (!compact) glow(x,y,19,menu.first,.17f*tint);
    if (tick>0) symbol(Symbol::Check,x,y,(compact?8.f:9.f)*mix(.64f,1.f,tick),
                       fade(menu.first==IM_COL32_WHITE?black:white,tick));
}
void field(Rect r,bool hot) {
    fill(r,fade(black,hot?.22f:.11f),fieldRadius);
    outline(r,fieldRadius,fade(white,hot?.18f:.035f));
}
bool edit(const char* id,Rect box,const char* hint,char* buf,size_t len,bool hex=false) {
    if (menu.blocked) {
        clip(box);
        label(box.x+7,box.y+box.h*.5f,buf[0]?buf:hint,buf[0]?white:fade(grey,.48f),11.6f);
        unclip();
        return false;
    }
    ImGui::SetCursorScreenPos(ui.at(box.x,box.y));
    ImGui::SetNextItemWidth(box.w*ui.scale);
    ImGui::PushStyleColor(ImGuiCol_FrameBg,0u);
    ImGui::PushStyleColor(ImGuiCol_TextDisabled,fade(grey,.48f));
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg,fade(menu.first,.28f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{7*ui.scale,(box.h-11.6f)*ui.scale*.5f});
    ImGui::SetWindowFontScale(11.6f/16*ui.scale);
    const bool changed=ImGui::InputTextWithHint(id,hint,buf,len,ImGuiInputTextFlags_AutoSelectAll|
        (hex?ImGuiInputTextFlags_CharsHexadecimal|ImGuiInputTextFlags_CharsUppercase:0));
    ImGui::SetWindowFontScale(1);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(3);
    return changed;
}
void slider(Row& row,float x,float cy,float right) {
    const float y=cy+6,w=right-x;
    const bool range=row.type==Type::Range;
    auto frac=[&](float value){return (value-row.lo)/(row.hi-row.lo);};
    const Hit hit=button("slide",{x-3,cy-9,w+6,23},ImGuiMouseCursor_ResizeEW);
    auto* storage=ImGui::GetStateStorage();
    const auto which=ImGui::GetID("end");
    if (hit.held) {
        const float t=sat((ui.mouse.x-x)/w);
        if (ImGui::IsMouseClicked(0))
            storage->SetBool(which,range && t>(frac(row.value)+frac(row.second))*.5f);
        const float value=std::clamp(row.lo+std::round(t*(row.hi-row.lo)/row.step)*row.step,row.lo,row.hi);
        if (storage->GetBool(which)) row.second=std::max(value,row.value);
        else row.value=range?std::min(value,row.second):value;
    }
    const auto track=[&](const char* id,float target) {
        auto& shown=*storage->GetFloatRef(ImGui::GetID(id),target);
        shown=approach(shown,target,31);
        return shown;
    };
    const float low=track("low",frac(row.value)),high=range?track("high",frac(row.second)):low;
    char value[56];
    std::snprintf(value,sizeof(value),row.format,static_cast<double>(mix(row.lo,row.hi,low)),
                  static_cast<double>(mix(row.lo,row.hi,high)));
    label(right,cy-4,value,white,11.5f,1);
    const float lo=x+low*w,hi=x+high*w;
    const float start=range?lo:x;
    const float over=animate("dragging",hit.held||hit.over);
    fill({x,y-2,w,4},fade(rgb(0x29292b),.62f),2);
    if (menu.glow) fill({start,y-4,hi-start,8},fade(menu.first,.07f),3);
    ramp({start,y-2,hi-start,4},menu.first,menu.second,2);
    dot(lo,y,4+over*.5f,white);
    if (range) dot(hi,y,4+over*.5f,white);
}
void combo(Row& row,Rect r) {
    const bool multi=row.type==Type::Multi;
    const auto hit=button("pick",r);
    auto& p=menu.pop;
    const float t=animate("arrow",p.row==&row && p.active(),21);
    field(r,hit.over || t>.1f);
    std::string value;
    int count=0;
    for (int i=0;i<static_cast<int>(row.items.size());++i) {
        if (multi?(row.choice&(1<<i))!=0:i==row.choice) {
            if (count++) value+=", ";
            value+=row.items[i];
        }
    }
    if (count==0) value="None";
    if (count>1 && measure(value.c_str(),11.6f)>r.w-26) value=std::to_string(count)+" selected";
    label(r.x+7.5f,r.y+r.h*.5f,value.c_str(),white,11.6f);
    if (measure(value.c_str(),11.6f)<r.w-22)
        symbol(Symbol::Down,r.end()-11,r.y+r.h*.5f,7,blend(fade(grey,.72f),white,t),t*3.14159f);
    if (hit.click) {
        const float h=8+21.f*row.items.size();
        const float resume=p.row==&row?p.reveal:0;
        p={};p.kind=Pop::List;p.row=&row;p.reveal=resume;
        p.above=r.bottom()+h+4>H-6;
        p.rect={r.x,p.above?r.y-h-4:r.bottom()+4,r.w,h};
        menu.blocked=true;
    }
}
void list(Popup& p,Rect visible,float open) {
    auto& row=*p.row;
    const bool multi=row.type==Type::Multi;
    const auto r=p.rect;
    const float shift=(p.above?5.f:-5.f)*(1.f-open);
    clip(visible);
    for (int i=0;i<static_cast<int>(row.items.size());++i) {
        const float y=r.y+14.5f+21*i+shift;
        const float coverage=std::min(y-visible.y,visible.bottom()-y);
        if (coverage<=0) continue;
        ImGui::PushID(i);
        const int first=ui.draw->VtxBuffer.Size;
        const auto hit=coverage>=10.5f?button("item",{r.x+3,y-10.5f,r.w-6,21}):Hit{};
        const bool selected=multi?(row.choice&(1<<i))!=0:row.choice==i;
        const float hover=animate("hover",hit.over,24);
        fill({r.x+4,y-10,r.w-8,20},fade(white,mix(selected?.06f:0,.13f,hover)),3);
        if (multi) checkbox({r.x+9,y-6,12,12},selected,hit.over,true);
        label(r.x+(multi?28:10),y,row.items[i],white,11.6f);
        transform(first,r.x,y,1,ease(coverage/13.f));
        ImGui::PopID();
        if (hit.click) {
            if (multi) row.choice^=1<<i;
            else {row.choice=i;p.dismiss();}
        }
    }
    unclip();
}
unsigned hexOf(ImU32 c) {return ((c&255)<<16)|(c&65280)|((c>>16)&255);}
void syncHex(Popup& p) {
    std::snprintf(p.hex,sizeof(p.hex),"%06X",hexOf(*p.color));
}
void syncHSV(Popup& p) {
    const auto v=ImGui::ColorConvertU32ToFloat4(*p.color);
    ImGui::ColorConvertRGBtoHSV(v.x,v.y,v.z,p.h,p.s,p.v);
}
void editor(Popup& p) {
    const float x=p.rect.x+12,y=p.rect.y;
    const Rect sv{x,y+43,231,149},hue{x,y+206,231,15};
    label(x,y+20,"Color editor");
    const auto close=button("close",{x+214,y+8,24,24});
    symbol(Symbol::Close,x+226,y+20,8,close.over?white:grey);
    if (close.click) {p={};return;}
    const auto pad=button("sv",sv),strip=button("hue",hue);
    if (pad.held) {p.s=sat((ui.mouse.x-x)/sv.w);p.v=sat((sv.bottom()-ui.mouse.y)/sv.h);}
    if (strip.held) p.h=sat((ui.mouse.x-x)/hue.w);
    if (pad.held||strip.held) {
        *p.color=ImGui::ColorConvertFloat4ToU32(ImColor::HSV(p.h,p.s,p.v));syncHex(p);
    }
    const auto pure=[](float h){return ImGui::ColorConvertFloat4ToU32(ImColor::HSV(h,1,1));};
    ramp(sv,IM_COL32_WHITE,pure(p.h),6);
    ramp(sv,0,IM_COL32_BLACK,6,true);
    const auto center=ui.at(x+p.s*sv.w,sv.bottom()-p.v*sv.h);
    ui.draw->AddCircle(center,5*ui.scale,IM_COL32_BLACK,24,2.5f*ui.scale);
    ui.draw->AddCircle(center,5*ui.scale,white,24,1.25f*ui.scale);
    for (int i=0;i<6;++i)
        ramp({x+i*38.5f,hue.y,38.5f,15},pure(i/6.f),pure((i+1)/6.f));
    fill({x+hue.w*p.h-1.5f,hue.y-2,3,19},white,1);
    fill({x,y+238,34,27},*p.color,4);
    fill({x+44,y+238,34,27},p.original,4);
    label(x,y+278,"New",grey,11.5f);
    label(x+44,y+278,"Original",grey,11.5f);
    if (button("original",{x+44,y+238,34,27}).click) {*p.color=p.original;syncHSV(p);syncHex(p);}
    label(x+101,y+240,"HEX",grey,11.6f);
    label(x+101,y+263,"#",white,11.6f);
    if (edit("##hex",{x+102,y+251,126,24},"",p.hex,sizeof(p.hex),true) && std::strlen(p.hex)==6) {
        unsigned value=0;
        if (std::from_chars(p.hex,p.hex+6,value,16).ec==std::errc{}) {*p.color=rgb(value);syncHSV(p);}
    }
    constexpr const char* channels[]{"R","G","B"};
    for (int i=0;i<3;++i) {
        const float cx=x+79.5f*i;
        label(cx,y+300,channels[i],grey,11.5f);
        const unsigned shift=i*8;
        int channel=static_cast<int>((*p.color>>shift)&255);
        ImGui::SetCursorScreenPos(ui.at(cx+14,y+288));
        ImGui::SetNextItemWidth(54*ui.scale);
        ImGui::SetWindowFontScale(.73f*ui.scale);
        ImGui::PushStyleColor(ImGuiCol_FrameBg,fade(black,.24f));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{7*ui.scale,6*ui.scale});
        ImGui::PushID(i);
        if (ImGui::DragInt("##channel",&channel,1,0,255,"%d",ImGuiSliderFlags_AlwaysClamp)) {
            *p.color=(*p.color&~(255u<<shift))|(static_cast<unsigned>(channel)<<shift);
            syncHSV(p);syncHex(p);
        }
        ImGui::PopID();ImGui::PopStyleVar();ImGui::PopStyleColor();ImGui::SetWindowFontScale(1);
    }
}
} // namespace

void colorEditor(ImU32& color,float x,float y) {
    auto& p=menu.pop;
    p={};p.kind=Pop::Editor;p.color=&color;p.original=color;
    p.rect={std::clamp(x,6.f,W-261),std::clamp(y,6.f,H-338),255,332};
    syncHex(p);syncHSV(p);menu.blocked=true;
}
void animateSwitch(float x,float y,bool& enabled) {
    const Hit hit=button("##switch",{x-4,y-12,34,24});
    if (hit.click) enabled=!enabled;
    const float t=animate("toggle",enabled,17.3f);
    const float over=animate("press",hit.over);
    glow(x+9,y,22,menu.first,t*(.25f+.16f*over));
    glow(x+18,y,20,menu.second,t*.2f);
    const auto dark=fade(rgb(0x18181b),.62f);
    ramp({x,y-7.3f,25.5f,14.6f},blend(dark,menu.first,t),blend(dark,menu.second,t),7.3f);
    dot(x+7.3f+10.9f*t,y,4.65f+over*.3f,enabled?white:blend(fade(grey,.27f),white,t));
}
void renderRow(Row& row,float x,float cy,float right) {
    const Rect r{right-125,cy-13.5f,125,27};
    label(x,cy,row.name);
    switch(row.type) {
    case Type::Check: {
        bool& value=row.linked?*row.linked:row.checked;
        const auto hit=button("check",{x,cy-12,right-x,24});
        if (hit.click) value=!value;
        checkbox({right-15,cy-7.5f,15,15},value,hit.over,false);
        break;
    }
    case Type::Slider:case Type::Range:slider(row,r.x,cy,right);break;
    case Type::Multi:case Type::Select:combo(row,r);break;
    case Type::Input:
        field(r,!menu.blocked && r.contains(ui.mouse));
        edit("##entry",r,row.format,row.buffer,sizeof(row.buffer));
        break;
    case Type::Key: {
        const auto hit=button("key",r);
        if (hit.click) menu.binding=&row;
        field(r,hit.over);
        const char* name=row.key==ImGuiKey_None?"None":ImGui::GetKeyName(row.key);
        label(r.x+8,cy,menu.binding==&row?"Press a key...":name,menu.binding==&row?menu.first:white,11.6f);
        break;
    }
    case Type::Color: {
        char hex[8];std::snprintf(hex,sizeof(hex),"#%06X",hexOf(row.color));
        label(right-19,cy,hex,white,11.6f,1);
        dot(right-6.5f,cy,6.5f,row.color);
        if (button("color",r).click) colorEditor(row.color,right-255,cy+13);
        break;
    }
    case Type::Action: {
        const auto hit=button("action",{x,cy-13,right-x,26});
        symbol(Symbol::Right,right-7,cy,8,hit.over?white:grey);
        if (hit.click) {
            const std::string name=row.name;
            if (name=="Next palette") menu.palette(menu.preset+1);
            if (name=="Reset colors") menu.palette(0);
            if (name=="Zoom in") menu.zoom+=.1f;
            if (name=="Zoom out") menu.zoom-=.1f;
            if (name=="Original size") menu.zoom=1;
        }
        break;
    }
    }
}
void popup() {
    auto& p=menu.pop;
    if (p.kind==Pop::None) return;
    const bool dropdown=p.kind==Pop::List;
    auto r=p.rect;
    p.age+=dt();
    float open=1,enter=ease(p.age/.115f);
    if (dropdown) {
        // Reverse from the current position if the same field is reopened.
        p.reveal=sat(p.reveal+dt()*(p.closing?-1.f/.155f:1.f/.215f));
        if (p.reveal==0) {p={};return;}
        const float remaining=1-p.reveal;
        open=mix(1-remaining*remaining*remaining,ease(p.reveal),.38f);
        // Keep the field beneath the list from showing through its labels.
        enter=ease(p.reveal*3.f);
        r.h=mix(2*popupRadius,r.h,open);
        if (p.above) r.y=p.rect.bottom()-r.h;
    }
    ImGui::PushID("popup");
    if (dropdown) ImGui::PushID(p.row);
    menu.blocked=p.closing;
    const int first=ui.draw->VtxBuffer.Size;
    for (int i=1;i<=8;++i)
        ui.draw->AddRect(ui.at(r.x-i,r.y-i+3),ui.at(r.end()+i,r.bottom()+i+3),
            fade(IM_COL32_BLACK,.12f*(1-i/9.f)),(popupRadius+i)*ui.scale,0,ui.scale*1.6f);
    glass(r,.83f,popupRadius,rgb(0x131317));
    if (dropdown) outline(r,popupRadius,fade(white,.085f));
    if (p.kind==Pop::Editor) editor(p);
    else if (dropdown) {
        const int items=ui.draw->VtxBuffer.Size;
        list(p,r,open);
        transform(items,r.x,r.y,1,ease((p.reveal-.12f)*2.6f));
    }
    else {
        constexpr const char* names[]{"YouTube","Discord","Telegram"};
        label(r.x+13,r.y+17,names[p.social]);
        label(r.x+13,r.y+38,"No link configured",grey,11.6f);
    }
    transform(first,r.x+r.w/2,r.y,dropdown?1.f:.98f+.02f*enter,enter);
    if (dropdown) ImGui::PopID();
    ImGui::PopID();
}
} // namespace veltrium
