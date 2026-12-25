// Just enough of Arduino for cache.h to run on the host.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
struct FakeSerial { void println(const char *) {} };
inline FakeSerial Serial;
