#include "internal/transport/TcpFraming.hpp"
namespace idcp {
TcpFrameDecoder::TcpFrameDecoder(uint32_t maxPayload) : maxPayload_(maxPayload) {}
Result TcpFrameDecoder::feed(const uint8_t* data, size_t size, const std::function<void(const std::string&)>& onFrame) {
    if (error_ != Result::Ok) return error_;
    if ((!data && size) || !onFrame) return Result::InvalidArgument;
    for (size_t i = 0; i < size; ++i) {
        if (headerUsed_ < 4) {
            header_[headerUsed_++] = data[i];
            if (headerUsed_ == 4) {
                expected_ = (uint32_t(header_[0]) << 24) | (uint32_t(header_[1]) << 16) |
                            (uint32_t(header_[2]) << 8) | uint32_t(header_[3]);
                if (!expected_ || expected_ > maxPayload_) return error_ = Result::MessageTooLarge;
                payload_.clear();
                payload_.reserve(expected_);
            }
        } else {
            payload_.push_back(static_cast<char>(data[i]));
            if (payload_.size() == expected_) {
                onFrame(payload_);
                payload_.clear(); expected_ = 0; headerUsed_ = 0;
            }
        }
    }
    return Result::Ok;
}
Result TcpFrameDecoder::finish() const { return error_ != Result::Ok ? error_ : (headerUsed_ ? Result::ProtocolError : Result::Ok); }
void TcpFrameDecoder::reset() { headerUsed_ = 0; expected_ = 0; payload_.clear(); error_ = Result::Ok; }
TcpFrameWriter::TcpFrameWriter(uint32_t maxPayload) : maxPayload_(maxPayload) {}
Result TcpFrameWriter::begin(const std::string& payload) {
    if (payload.empty() || payload.size() > maxPayload_) return Result::MessageTooLarge;
    const auto n = static_cast<uint32_t>(payload.size());
    frame_.clear(); frame_.reserve(4 + payload.size());
    frame_.push_back(static_cast<char>(n >> 24)); frame_.push_back(static_cast<char>(n >> 16));
    frame_.push_back(static_cast<char>(n >> 8)); frame_.push_back(static_cast<char>(n));
    frame_ += payload; offset_ = 0; return Result::Ok;
}
const uint8_t* TcpFrameWriter::data() const { return reinterpret_cast<const uint8_t*>(frame_.data() + offset_); }
size_t TcpFrameWriter::remaining() const { return frame_.size() - offset_; }
Result TcpFrameWriter::advance(size_t bytes) { if (bytes > remaining()) return Result::InvalidArgument; offset_ += bytes; return Result::Ok; }
bool TcpFrameWriter::complete() const { return !frame_.empty() && offset_ == frame_.size(); }
}
