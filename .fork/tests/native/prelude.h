#pragma once
#include <QtCore/QString>
#include <algorithm>
#include <array>
#include <cstdint>
using uint8 = std::uint8_t;
using uint32 = std::uint32_t;
using uint64 = std::uint64_t;
inline QString operator""_q(const char16_t *text, std::size_t size) { return QString::fromUtf16(text, size); }
