#pragma once
#include "renderer.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace veltrium {
constexpr float W=832,H=576,top=42,side=152,margin=12,gutter=8;
constexpr float cardWidth=(W-side-2*margin-gutter)/2;
constexpr float menuRadius=11,cardRadius=8.5f,popupRadius=9,fieldRadius=6;
constexpr ImU32 white=IM_COL32(250,249,255,255),grey=IM_COL32(173,173,180,255);
constexpr ImU32 black=IM_COL32(16,16,20,255);
constexpr ImU32 rgb(unsigned value) {
    return IM_COL32(value>>16,(value>>8)&255,value&255,255);
}
constexpr ImU32 presets[][2]{
    {rgb(0xffffff),rgb(0x808080)},{rgb(0x2410ff),rgb(0xc51cff)},
    {rgb(0xff20cf),rgb(0xff1b75)},{rgb(0x006fff),rgb(0x00e5f6)},
    {rgb(0xff5e00),rgb(0xff1a10)},{rgb(0xff1b4c),rgb(0xff20ba)},
    {rgb(0x0056ff),rgb(0x00cfff)},{rgb(0xff5d00),rgb(0xffd800)},
    {rgb(0xab1bff),rgb(0x00b2ff)}
};
inline float sat(float n) {return std::clamp(n,0.f,1.f);}
inline float ease(float n) {n=sat(n);return n*n*(3-2*n);}
inline float mix(float a,float b,float t) {return a+(b-a)*t;}
inline float dt() {return std::min(ImGui::GetIO().DeltaTime,.065f);}
inline float approach(float a,float b,float speed=18.f) {
    const float r=mix(a,b,1-std::exp(-dt()*speed));
    return std::abs(r-b)<.0005f?b:r;
}
inline ImU32 fade(ImU32 c,float a) {return (c&0xffffff)|((ImU32)((c>>24)*sat(a)+.5f)<<24);}
inline ImU32 blend(ImU32 a,ImU32 b,float t) {
    auto x=ImGui::ColorConvertU32ToFloat4(a),y=ImGui::ColorConvertU32ToFloat4(b);
    return ImGui::ColorConvertFloat4ToU32({mix(x.x,y.x,t),mix(x.y,y.y,t),mix(x.z,y.z,t),mix(x.w,y.w,t)});
}
struct Rect {
    float x,y,w,h;
    float end() const {return x+w;}
    float bottom() const {return y+h;}
    bool contains(ImVec2 p) const {return p.x>=x && p.y>=y && p.x<end() && p.y<bottom();}
};

enum class Type { Check, Slider, Range, Select, Multi, Input, Color, Key, Action };
struct Row {
    Type type;
    const char* name;
    const char* format="";
    bool checked=false;
    float value=0,second=0,lo=0,hi=100,step=1;
    int choice=0;
    std::vector<const char*> items;
    char buffer[80]{};
    ImU32 color=IM_COL32_WHITE;
    ImGuiKey key=ImGuiKey_None;
    bool* linked=nullptr;
    Row(Type t,const char* title):type(t),name(title){}
};
struct Card {
    const char* title;
    const char* caption;
    bool enabled,expanded;
    std::vector<Row> rows;
    float open=expanded?1.f:0.f;
    float detailsAge=-1;
    int entryOrder=0;
};
struct Page {
    const char* name;
    std::vector<Card> columns[2];
    float scroll[2]{},target[2]{};
};
enum class Pop { None, List, Editor, Social };
struct Popup {
    Pop kind=Pop::None;
    Rect rect{};
    Row* row=nullptr;
    ImU32* color=nullptr;
    ImU32 original=0;
    float h=0,s=0,v=0,age=0;
    float reveal=0;
    bool above=false,closing=false;
    int social=0;
    char hex[8]{};
    bool active() const {return kind!=Pop::None && !closing;}
    void dismiss() {
        if (kind==Pop::List) closing=true;
        else *this={};
    }
};
struct Menu {
    std::vector<Page> pages;
    ImU32 colors[2]{presets[0][0],presets[0][1]};
    ImU32 first=colors[0],second=colors[1];
    ImVec4 live[2]{{1,1,1,1},{.502f,.502f,.502f,1}};
    int page=0,preset=0;
    float time=0,age=0,zoom=1,zoomLive=1,show=0;
    bool visible=true,glow=true,animate=true,blur=true,dragging=false,blocked=false,quit=false;
    ImVec2 delta{},dragStart{},initial{};
    Popup pop;
    Row* binding=nullptr;
    void select(int index);
    void palette(int index);
};
extern Menu menu;
struct View {
    ImDrawList* draw=nullptr;
    ImVec2 origin{},mouse{};
    float scale=1;
    ImVec2 at(float x,float y) const {return {origin.x+x*scale,origin.y+y*scale};}
};
extern View ui;
struct Hit {bool click=false,over=false,held=false;};
void catalog();
float animate(const char* id,bool target,float speed=18);
Hit button(const char* id,Rect rect,ImGuiMouseCursor cursor=ImGuiMouseCursor_Arrow);
void fill(Rect r,ImU32 c,float radius=0,ImDrawFlags flags=0);
void glass(Rect r,float opacity=.70f,float radius=cardRadius,ImU32 tint=black,ImDrawFlags flags=0);
void ramp(Rect r,ImU32 a,ImU32 b,float radius=0,bool vertical=false);
void glow(float x,float y,float radius,ImU32 col,float opacity);
void symbol(Symbol id,float x,float y,float size,ImU32 color,float angle=0);
void label(float x,float cy,const char* str,ImU32 color=white,float size=13.25f,float align=0);
float measure(const char* str,float size);
void clip(Rect r);
void unclip();
void transform(int start,float x,float y,float scale,float alpha);
void renderRow(Row& row,float x,float cy,float right);
void colorEditor(ImU32& color,float x,float y);
void popup();
void animateSwitch(float x,float y,bool& enabled);
} // namespace veltrium
