#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace Resources {
bool validPackedGlyph(const std::vector<unsigned char>& bytes);
// Read a named entry through the game's mounted MIX search order.
std::vector<unsigned char> mountedBytes(const std::string& name,std::size_t limit);
std::vector<unsigned char> builtinBytes(int resource,std::size_t limit);
}
