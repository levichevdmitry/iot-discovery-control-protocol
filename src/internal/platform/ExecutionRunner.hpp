#pragma once
#include <cstdint>
#include <functional>
#include <memory>
namespace idcp {
class ExecutionRunner {
public:
    ExecutionRunner();
    ~ExecutionRunner();
    bool start(std::function<void()> step, uint32_t stackSize, uint8_t priority);
    void stop();
private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};
}
