#pragma once
#include "internal/platform/ITransport.hpp"
#include "internal/transport/TcpFraming.hpp"
#include "internal/protocol/MessageCodec.hpp"
#include <deque>
#include <memory>
#include <vector>
namespace idcp {
class PeerIo {
public:
    PeerIo(std::unique_ptr<IByteStream> stream, uint32_t maxIncoming, uint32_t maxOutgoing, size_t queueLimit)
        : stream_(std::move(stream)), decoder_(maxIncoming), writer_(maxOutgoing), maxOutgoing_(maxOutgoing), queueLimit_(queueLimit) {}
    Result queue(std::string payload) {
        if (payload.empty() || payload.size() > maxOutgoing_) return Result::MessageTooLarge;
        if (out_.size() >= queueLimit_) return Result::QueueFull;
        out_.push_back(std::move(payload)); return Result::Ok;
    }
    Result pump(std::vector<Envelope>& incoming) {
        if (!stream_) return Result::NotConnected;
        if (!active_ && !out_.empty()) { auto r = writer_.begin(out_.front()); if (r != Result::Ok) return r; active_ = true; }
        if (active_) {
            auto r = stream_->write(writer_.data(), writer_.remaining());
            if (r.result != Result::Ok && r.result != Result::Busy) return r.result;
            if (r.result == Result::Ok) { if (writer_.advance(r.bytes) != Result::Ok) return Result::InternalError;
                if (writer_.complete()) { out_.pop_front(); active_ = false; } }
        }
        uint8_t data[1024];
        for (int reads = 0; reads < 4; ++reads) {
            auto r = stream_->read(data, sizeof(data));
            if (r.result == Result::Busy) return Result::Ok;
            if (r.result != Result::Ok) return r.result;
            Result decode = Result::Ok;
            auto framed = decoder_.feed(data, r.bytes, [&](const std::string& frame) {
                if (decode != Result::Ok) return;
                Envelope e; decode = decodeEnvelope(reinterpret_cast<const uint8_t*>(frame.data()), frame.size(), e);
                if (decode == Result::Ok) incoming.push_back(std::move(e));
            });
            if (framed != Result::Ok) return framed;
            if (decode != Result::Ok) return decode;
        }
        return Result::Ok;
    }
    void close() { if (stream_) stream_->close(); stream_.reset(); out_.clear(); }
    bool connected() const { return !!stream_; }
    bool pendingOutbound() const { return active_ || !out_.empty(); }
    void setOutgoingLimit(uint32_t max) { maxOutgoing_ = max; }
private:
    std::unique_ptr<IByteStream> stream_;
    TcpFrameDecoder decoder_;
    TcpFrameWriter writer_;
    uint32_t maxOutgoing_ = 8192;
    size_t queueLimit_;
    std::deque<std::string> out_;
    bool active_ = false;
};
}
