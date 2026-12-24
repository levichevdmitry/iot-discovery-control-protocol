#if !defined(ARDUINO_ARCH_ESP8266)
#include "internal/platform/SocketTransport.hpp"
#include <cerrno>
#include <cstring>
#include <cstdio>
#include <sys/select.h>
#include <netinet/tcp.h>
#ifdef ESP_PLATFORM
#include <lwip/sockets.h>
#include <lwip/netif.h>
#include <esp_timer.h>
#include <esp_random.h>
#include <esp_mac.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <chrono>
#include <random>
#endif
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif
namespace idcp {
namespace {
void closeFd(int fd) { if (fd >= 0) ::close(fd); }
void nonblock(int fd) {
#ifdef ESP_PLATFORM
    int flags = ::fcntl(fd, F_GETFL, 0);
#else
    int flags = ::fcntl(fd, F_GETFL, 0);
#endif
    if (flags >= 0) ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}
bool pending() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS; }
class SocketStream final : public IByteStream {
public:
    explicit SocketStream(int fd) : fd_(fd) { nonblock(fd_); int yes=1;::setsockopt(fd_,IPPROTO_TCP,TCP_NODELAY,&yes,sizeof(yes)); }
    ~SocketStream() override { close(); }
    IoResult read(uint8_t* dst, size_t n) override {
        const auto r = ::recv(fd_, dst, n, 0);
        if (r > 0) return {Result::Ok, static_cast<size_t>(r)};
        if (r == 0) return {Result::NotConnected, 0};
        return {pending() ? Result::Busy : Result::NetworkError, 0};
    }
    IoResult write(const uint8_t* src, size_t n) override {
        const auto r = ::send(fd_, src, n, MSG_NOSIGNAL);
        if (r >= 0) return {Result::Ok, static_cast<size_t>(r)};
        return {pending() ? Result::Busy : Result::NetworkError, 0};
    }
    void close() override { if (fd_ >= 0) { closeFd(fd_); fd_ = -1; } }
private: int fd_;
};
}
SocketTransport::SocketTransport() = default;
SocketTransport::~SocketTransport() { close(); }
bool SocketTransport::networkReady() const {
#ifdef ESP_PLATFORM
    for (auto* n = netif_list; n; n = n->next)
        if (netif_is_up(n) && !ip4_addr_isany_val(*netif_ip4_addr(n))) return true;
    return false;
#else
    return true;
#endif
}
std::string SocketTransport::broadcastAddress() const {
#ifdef ESP_PLATFORM
    for (auto* n = netif_list; n; n = n->next) {
        if (!netif_is_up(n) || ip4_addr_isany_val(*netif_ip4_addr(n))) continue;
        ip4_addr_t broadcast;
        const uint32_t address = ip4_addr_get_u32(netif_ip4_addr(n));
        const uint32_t mask = ip4_addr_get_u32(netif_ip4_netmask(n));
        ip4_addr_set_u32(&broadcast, address | ~mask);
        char text[INET_ADDRSTRLEN]{};
        ip4addr_ntoa_r(&broadcast, text, sizeof(text));
        return text;
    }
#endif
    return "255.255.255.255";
}
Result SocketTransport::bindDiscovery(uint16_t port) {
    if (udp_ >= 0) return Result::AlreadyStarted;
    udp_ = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (udp_ < 0) return Result::NetworkError;
    int yes = 1; ::setsockopt(udp_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    ::setsockopt(udp_, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
    sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = INADDR_ANY;
    if (::bind(udp_, reinterpret_cast<sockaddr*>(&a), sizeof(a)) < 0) { closeFd(udp_); udp_ = -1; return Result::NetworkError; }
    nonblock(udp_); return Result::Ok;
}
Result SocketTransport::sendDatagram(const std::string& address, uint16_t port, const uint8_t* data, size_t n) {
    if (udp_ < 0) { auto r = bindDiscovery(0); if (r != Result::Ok) return r; }
    sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(port);
    if (::inet_pton(AF_INET, address.c_str(), &a.sin_addr) != 1) return Result::InvalidArgument;
    const auto written = ::sendto(udp_, data, n, 0, reinterpret_cast<sockaddr*>(&a), sizeof(a));
    return written == static_cast<decltype(written)>(n) ? Result::Ok : Result::NetworkError;
}
IoResult SocketTransport::receiveDatagram(uint8_t* data, size_t cap, std::string& address, uint16_t& port) {
    if (udp_ < 0) return {Result::NotStarted, 0};
    sockaddr_in a{}; socklen_t len = sizeof(a);
    const auto n = ::recvfrom(udp_, data, cap, 0, reinterpret_cast<sockaddr*>(&a), &len);
    if (n < 0) return {pending() ? Result::Busy : Result::NetworkError, 0};
    char text[INET_ADDRSTRLEN]{}; ::inet_ntop(AF_INET, &a.sin_addr, text, sizeof(text));
    address = text; port = ntohs(a.sin_port); return {Result::Ok, static_cast<size_t>(n)};
}
Result SocketTransport::connect(const std::string& address, uint16_t port) {
    if (client_) return Result::Ok;
    if (connecting_ < 0) {
        sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(port);
        if (::inet_pton(AF_INET, address.c_str(), &a.sin_addr) != 1) return Result::InvalidArgument;
        connecting_ = ::socket(AF_INET, SOCK_STREAM, 0);
        if (connecting_ < 0) return Result::NetworkError;
        nonblock(connecting_);
        if (::connect(connecting_, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0) {
            client_.reset(new SocketStream(connecting_)); connecting_ = -1; return Result::Ok;
        }
        if (!pending()) { closeFd(connecting_); connecting_ = -1; return Result::NetworkError; }
        return Result::Busy;
    }
    fd_set ready; FD_ZERO(&ready); FD_SET(connecting_, &ready);
    timeval noWait{};
    const auto selected = ::select(connecting_ + 1, nullptr, &ready, nullptr, &noWait);
    if (selected == 0) return Result::Busy;
    if (selected < 0) return Result::NetworkError;
    int err = 0; socklen_t len = sizeof(err);
    if (::getsockopt(connecting_, SOL_SOCKET, SO_ERROR, &err, &len) < 0) return Result::NetworkError;
    if (err == EINPROGRESS || err == EALREADY) return Result::Busy;
    if (err) { closeFd(connecting_); connecting_ = -1; return Result::NetworkError; }
    client_.reset(new SocketStream(connecting_)); connecting_ = -1; return Result::Ok;
}
IByteStream* SocketTransport::stream() { return client_.get(); }
std::unique_ptr<IByteStream> SocketTransport::takeConnectedStream() { return std::move(client_); }
Result SocketTransport::listenTcp(uint16_t port, uint16_t backlog) {
    if (listener_ >= 0) return Result::AlreadyStarted;
    listener_ = ::socket(AF_INET, SOCK_STREAM, 0); if (listener_ < 0) return Result::NetworkError;
    int yes = 1; ::setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = INADDR_ANY;
    if (::bind(listener_, reinterpret_cast<sockaddr*>(&a), sizeof(a)) < 0 || ::listen(listener_, backlog) < 0) {
        closeFd(listener_); listener_ = -1; return Result::NetworkError;
    }
    nonblock(listener_); return Result::Ok;
}
std::unique_ptr<IByteStream> SocketTransport::accept(std::string& address) {
    if (listener_ < 0) return {};
    sockaddr_in a{}; socklen_t len = sizeof(a); const int fd = ::accept(listener_, reinterpret_cast<sockaddr*>(&a), &len);
    if (fd < 0) return {};
    char text[INET_ADDRSTRLEN]{}; ::inet_ntop(AF_INET, &a.sin_addr, text, sizeof(text)); address = text;
    return std::unique_ptr<IByteStream>(new SocketStream(fd));
}
void SocketTransport::close() { client_.reset(); closeFd(connecting_); closeFd(listener_); closeFd(udp_); connecting_ = listener_ = udp_ = -1; }
uint64_t SystemClock::monotonicMs() const {
#ifdef ESP_PLATFORM
    return static_cast<uint64_t>(esp_timer_get_time()) / 1000;
#else
    using namespace std::chrono; return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
#endif
}
Result SystemCrypto::randomBytes(uint8_t* out, size_t size) {
    if (!out && size) return Result::InvalidArgument;
#ifdef ESP_PLATFORM
    esp_fill_random(out, size);
#else
    std::random_device rd; for (size_t i = 0; i < size; ++i) out[i] = static_cast<uint8_t>(rd());
#endif
    return Result::Ok;
}
std::string defaultPlatformId() {
#ifdef ESP_PLATFORM
    uint8_t mac[6]{};
    if (esp_efuse_mac_get_default(mac) == ESP_OK) {
        char text[13];
        std::snprintf(text, sizeof(text), "%02x%02x%02x%02x%02x%02x",
                      mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        return text;
    }
#endif
    return {};
}
}

#endif // !ARDUINO_ARCH_ESP8266
