#pragma once
#include "idcp/Types.hpp"
#include <functional>
namespace idcp {
class IExecutor { public: virtual ~IExecutor() = default; virtual Result post(std::function<void()> task) = 0; virtual void poll(uint32_t budgetMs) = 0; };
}
