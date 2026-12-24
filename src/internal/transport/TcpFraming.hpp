#pragma once
#include "idcp/Types.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
namespace idcp {
class TcpFrameDecoder {
public:
    explicit TcpFrameDecoder(uint32_t maxPayload = 8192);
    Result feed(const uint8_t* data, size_t size, const std::function<void(const std::string&)>& onFrame);
    Result finish() const;
    void reset();
private:
    uint32_t maxPayload_;
    std::array<uint8_t, 4> header_{};
    size_t headerUsed_ = 0;
    uint32_t expected_ = 0;
    std::string payload_;
    Result error_ = Result::Ok;
};
class TcpFrameWriter {
public:
    explicit TcpFrameWriter(uint32_t maxPayload = 8192);
    Result begin(const std::string& payload);
    const uint8_t* data() const;
    size_t remaining() const;
    Result advance(size_t bytes);
    bool complete() const;
private:
    uint32_t maxPayload_;
    std::string frame_;
    size_t offset_ = 0;
};
}
