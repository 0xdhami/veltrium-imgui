#pragma once

struct ID3D11Device;

namespace veltrium {
bool initialize(ID3D11Device* device);
void frame();
bool escape();
bool closeRequested();
void shutdown();
}
