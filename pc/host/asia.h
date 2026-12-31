// Single-language revision 0 cartridges with a non-US resource layout.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "resources.h"

namespace asia
{
struct Layout;
using resources::Overlay;
const Layout* Identify(const uint8_t* rom);
bool Relocate(const Layout& region, uint32_t kind, uint32_t& address);
void Prepare(const Layout& region, resources::Bytes& rom, const resources::Bytes& arm9,
             const resources::Program& program);
void Graphics(const Layout& region, const resources::Program& program, Overlay title,
              Overlay banners, Overlay pause, Overlay buttons);
}
