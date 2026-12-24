#pragma once

// Preserve the original public structures and their Windows field widths.
#ifdef _WIN32
#include <windows.h>
#else
using BOOL = int;
inline constexpr BOOL TRUE = 1;
inline constexpr BOOL FALSE = 0;
#endif

inline constexpr int LegacyPathCapacity = 260;
