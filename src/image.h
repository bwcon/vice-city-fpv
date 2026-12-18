// The game's own functions, by their place in the executable. Only for the one
// build they were read from. Script fiber only.
#pragma once

#include <windows.h>
#include <psapi.h>

#include <cstdint>
#include <cstring>

#include "shv.h"

namespace image {

constexpr uint32_t kSize = 0xB06D000;  // SizeOfImage of the build the places are from

// The function at `rva`, or null in another build or when it does not start
// with `bytes`.
template <size_t N>
uint8_t *at(uint32_t rva, const uint8_t (&bytes)[N]) {
    auto *const base = static_cast<uint8_t *>(getGameBase());
    MODULEINFO m{};
    if (!base || !GetModuleInformation(GetCurrentProcess(), reinterpret_cast<HMODULE>(base), &m, sizeof m) || m.SizeOfImage != kSize)
        return nullptr;
    return std::memcmp(base + rva, bytes, N) == 0 ? base + rva : nullptr;
}

}  // namespace image
