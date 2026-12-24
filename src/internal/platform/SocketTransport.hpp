#pragma once
#include "ITransport.hpp"
#include "IClock.hpp"
#include "ICrypto.hpp"
#include <memory>
namespace idcp {
class SocketTransport : public ITransport {
public:
    SocketTransport();
    ~SocketTransport() override;
    bool networkReady() const override;
    std::string broadcastAddress() const override;
    Result sendDatagram(const std::string&, uint16_t, const uint8_t*, size_t) override;
    IoResult receiveDatagram(uint8_t*, size_t, std::string&, uint16_t&) override;
    Result connect(const std::string&, uint16_t) override;
    IByteStream* stream() override;
    Result bindDiscovery(uint16_t) override;
    Result listenTcp(uint16_t, uint16_t) override;
    std::unique_ptr<IByteStream> accept(std::string&) override;
    std::unique_ptr<IByteStream> takeConnectedStream() override;
    void close() override;
private:
    int udp_ = -1, listener_ = -1, connecting_ = -1;
    std::unique_ptr<IByteStream> client_;
};
class SystemClock final : public IClock { public: uint64_t monotonicMs() const override; };
class SystemCrypto final : public ICrypto { public: Result randomBytes(uint8_t*, size_t) override; };
std::string defaultPlatformId();
}
