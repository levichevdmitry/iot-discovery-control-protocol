#pragma once
#include "idcp/Types.hpp"
#include <cstddef>
#include <cstdint>
namespace idcp {
class ICrypto { public: virtual ~ICrypto() = default; virtual Result randomBytes(uint8_t* out, size_t size) = 0; };
}
