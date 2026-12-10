#pragma once

#include <krakenwx/xproto/Properties.hpp>

#include <string>
#include <vector>

namespace LunaDash {

// Saves the size of an X11 window's _NET_WM_ICON best for a taskbar (the
// largest up to 128 pixels, else the smallest) as a PNG at `path`.
bool writeWindowIcon(const std::vector<kwx::xproto::Icon> &icons,
                     const std::string &path);

} // namespace LunaDash
