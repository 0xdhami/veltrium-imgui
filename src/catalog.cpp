#include "ui.hpp"

namespace veltrium {
namespace {
Row check(const char* name,bool value=false,bool* link=nullptr) {
    Row row(Type::Check,name);row.checked=value;row.linked=link;return row;
}
Row slider(const char* name,float val,float min=0,float max=100,const char* fmt="%.0f%%",float step=1) {
    Row row(Type::Slider,name);row.value=val;row.lo=min;row.hi=max;row.format=fmt;row.step=step;return row;
}
Row damage() {
    auto row=slider("Damage range",35,0,100,"%.1f - %.1f HP",.5f);
    row.type=Type::Range;row.second=65;return row;
}
Row select(const char* name,std::vector<const char*> items,int index=0,bool multi=false) {
    Row row(multi?Type::Multi:Type::Select,name);row.choice=index;row.items=std::move(items);return row;
}
Row key() {return {Type::Key,"Keybind"};}
Row mode() {return select("Bind mode",{"Toggle","Hold","Always on"});}
Row input(const char* name,const char* hint) {
    Row row(Type::Input,name);row.format=hint;return row;
}
Row priority() {return select("Target Priority",{"Distance","Health","Angle","Threat","Crosshair","Cycle"});}
Row color(const char* name="Indicator Color") {return {Type::Color,name};}
Row axis() {return select("Direction mode",{"Static","Dynamic","Alternating"});}
Card bind(const char* name,const char* desc,bool on=false) {
    return {name,desc,on,false,{mode(),key()}};
}
}
void catalog() {
    menu.pages={
        {"Legitbot",{{
            bind("Aimbot","Main activation and hotkey for aim assistance.",true),
            {"Aim assistance","Smoothing and target selection for each weapon.",true,true,
             {check("Recoil control"),slider("Smoothing",2.6f,1,8,"%.1fx",.1f),priority(),input("Player filter","Player name...")}},
            {"Target filtering","Visibility checks and excluded player groups.",true,true,
             {check("Visible only",true),select("Ignore groups",{"Teammates","Friends","Bots","Spectators"},3,true)}},
            {"Recoil control","Independent compensation for weapon recoil.",false,false,
             {slider("Compensation",50),check("Standalone"),mode(),key()}},
            bind("Triggerbot","Activation and timing for trigger assistance.")
        },{
            bind("Silent aim","Silent targeting preferences and activation.",true),
            bind("Auto scope","Scope preferences for sniper rifles."),
            {"Hit selection","Choose hit regions and weapon preferences.",true,true,
             {damage(),select("Hit regions",{"Head","Body","Chest","Stomach","Arms","Legs","Feet","Neck"},1,true),
              select("Weapon group",{"Rifles","Pistols","Shotguns","Snipers","Heavy","SMGs"}),input("Weapon filter","Enter Name..."),color()}},
            {"Backtrack","History window for recorded target positions.",false,false,{slider("Delay",150,0,1000,"%.0fms")}},
            {"Hitbox priority","Preferred target regions and scan priority.",true,false,{priority(),mode(),key()}}
        }}},
        {"Ragebot",{{
            {"Rage assistance","Target priority and automatic aim preferences.",true,true,
             {select("Target selection",{"Distance","Health","Angle","Threat"}),slider("Minimum damage",50,0,100,"%.0f HP"),
              check("Automatic fire"),mode(),key()}},
            bind("Auto fire","Automatic firing and activation preferences."),
            bind("Auto revolver","Revolver preparation and timing."),
            {"Hit chance","Minimum hit probability.",false,false,{slider("Probability",65),mode(),key()}}
        },{
            {"Multipoint","Additional scan points for selected hitboxes.",false,true,
             {slider("Point scale",50),check("Adaptive"),mode(),key()}},
            bind("Auto stop","Movement stopping preferences before a shot.",true),
            bind("Quick switch","Weapon switching and activation hotkey."),
            bind("Body aim","Body targeting priority and preferences.")
        }}},
        {"Anti-aim",{{
            {"Pitch","Vertical view angle preferences.",true,true,{slider("Angle offset",0,-90,90,"%.0f deg"),axis(),mode(),key()}},
            bind("Jitter","Alternating yaw angle and timing.",true),
            bind("Freestanding","Direction selection relative to nearby cover."),
            bind("Lower body yaw","Lower body yaw timing and offsets."),
            bind("Fake duck","Duck movement activation and hotkey."),
            bind("Roll","Visual roll angle and activation.")
        },{
            {"Yaw","Base yaw direction and rotation preferences.",false,true,{slider("Angle offset",0,-180,180,"%.0f deg"),axis(),mode(),key()}},
            bind("Desync","Body yaw offset and activation preferences.",true),
            bind("Edge yaw","Angle adjustments near walls."),
            bind("Slow walk","Controlled walking speed and activation.",true),
            bind("Invert direction","Switch the selected yaw direction."),
            bind("Manual direction","Left, right and back direction hotkeys.")
        }}},
        {"Visuals",{{
            {"Player overlay","Player labels, boxes and colors.",true,true,{check("Names",true),check("Health bar",true),check("Bounding box"),color("Box color")}},
            bind("Off-screen markers","Direction indicators for distant players.")
        },{
            {"Crosshair","Crosshair style and size.",true,true,{select("Style",{"Cross","Dot","Circle"}),slider("Size",6,1,20,"%.0f px"),color()}},
            bind("Hit markers","Indicator feedback and timing.",true)
        }}},
        {"World",{{
            {"Environment","Sky and atmosphere preferences.",true,true,{slider("Brightness",72),check("Fog"),color("Sky tint")}}
        },{
            {"Map objects","Choose which objects to highlight.",true,true,{check("Items",true),check("Objectives",true),color("Highlight")}}
        }}},
        {"Misc",{{
            {"Movement","Movement options and activation.",true,true,{check("Auto jump"),check("Air strafe"),mode(),key()}}
        },{
            {"Notifications","Display preferences for events.",true,true,{slider("Duration",3,1,10,"%.0f sec"),check("Show timestamp",true),color("Event color")}}
        }}},
        {"Players",{{
            {"Player list","Filter and sort player entries.",true,true,{input("Search","Player name..."),select("Sort by",{"Name","Team","Distance"})}}
        },{
            {"Player labels","Choose the visible groups.",true,true,{check("Teammates",true),check("Friends",true),check("Spectators")}}
        }}},
        {"Keybinds",{{
            {"Activation","Input and key behavior.",true,true,{mode(),key(),check("Show active keys",true)}}
        },{
            {"Shortcuts","Insert toggles the menu. F11 changes fullscreen.",true,true,{check("Show labels",true),color("Key color")}}
        }}},
        {"Lineups",{{
            {"Map selection","Map and position filters.",true,true,{input("Map name","Enter map..."),select("Side",{"Both","Left","Right"})}}
        },{
            {"Markers","Lineup indicator appearance.",true,true,{slider("Opacity",90),color()}}
        }}},
        {"Activity",{{
            {"Timeline","Choose events for the activity view.",true,true,{check("Input",true),check("Interface",true),check("Session")}}
        },{
            {"History","Activity retention preferences.",true,true,{slider("Entries",40,10,200,"%.0f"),select("Order",{"Newest","Oldest"})}}
        }}},
        {"Configs",{{
            {"Profile","Session profile preferences.",true,true,{input("Name","Profile name..."),select("Mode",{"Default","Custom"})}}
        },{
            {"Appearance","Switch between silk color presets.",true,true,{{Type::Action,"Next palette"},{Type::Action,"Reset colors"}}}
        }}},
        {"Settings",{{
            {"Interface","Silk motion, blur and illuminated controls.",true,true,
             {check("Animated silk",true,&menu.animate),check("Glass blur",true,&menu.blur),check("Glow",true,&menu.glow)}}
        },{
            {"Display","Adjust the menu scale and palette.",true,true,
             {{Type::Action,"Zoom in"},{Type::Action,"Zoom out"},{Type::Action,"Original size"},{Type::Action,"Next palette"}}}
        }}}
    };
}
} // namespace veltrium
