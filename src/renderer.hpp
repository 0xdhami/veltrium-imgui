#pragma once
#include "symbols.hpp"
#include <imgui.h>
struct ID3D11Device;
namespace veltrium::gfx {
bool init(ID3D11Device* device);
void release();
void renderSilk(ImU32 primary,ImU32 secondary,float time);
ImTextureID texture(bool frosted);
void pointerLight(ImVec2 local,bool active,float elapsed,bool tapped=false);
void textPass(ImDrawList* draw,bool start);
void symbol(ImDrawList* draw, Symbol id, ImVec2 center,float size,ImU32 ink);
}
