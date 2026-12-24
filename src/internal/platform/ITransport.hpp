#pragma once
#include "idcp/Types.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <memory>
namespace idcp {
struct IoResult { Result result = Result::Ok; size_t bytes = 0; };
class IByteStream {
public:
    virtual ~IByteStream() = default;
    virtual IoResult read(uint8_t* destination, size_t capacity) = 0;
    virtual IoResult write(const uint8_t* source, size_t size) = 0;
    virtual void close() = 0;
};
class ITransport {
public:
    virtual ~ITransport() = default;
    virtual bool networkReady() const = 0;
    virtual std::string broadcastAddress() const { return "255.255.255.255"; }
    virtual Result sendDatagram(const std::string& address, uint16_t port, const uint8_t* data, size_t size) = 0;
    virtual IoResult receiveDatagram(uint8_t* data, size_t capacity, std::string& address, uint16_t& port) = 0;
    virtual Result connect(const std::string& address, uint16_t port) = 0;
    virtual IByteStream* stream() = 0;
    // Phase 2 extensions. Implementations return Busy when a nonblocking operation is pending.
    virtual Result bindDiscovery(uint16_t) { return Result::UnsupportedOperation; }
    virtual Result listenTcp(uint16_t, uint16_t) { return Result::UnsupportedOperation; }
    virtual std::unique_ptr<IByteStream> accept(std::string&) { return {}; }
    virtual std::unique_ptr<IByteStream> takeConnectedStream() { return {}; }
    virtual void close() {}
};
}
