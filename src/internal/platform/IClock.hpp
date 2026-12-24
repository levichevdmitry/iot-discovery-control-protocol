#pragma once
#include <cstdint>
namespace idcp { class IClock { public: virtual ~IClock() = default; virtual uint64_t monotonicMs() const = 0; }; }
