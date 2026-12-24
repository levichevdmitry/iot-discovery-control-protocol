# Phase 2 networking and lifecycle decisions

Status: implemented where noted; unresolved items remain pre-release decisions.

- ArduinoJson 7.4.3 is the shared codec. Framing checks length before JSON allocation. JSON nesting is limited to 12. Host CMake locates ArduinoJson headers; ESP-IDF declares a managed dependency. Exact supported SDK/toolchain versions remain to be pinned after native IDF and hardware tests.
- The Phase 1 `ITransport` gained discovery binding, TCP listening/acceptance, stream ownership, and close methods. The new methods have default unsupported implementations, preserving existing fake transport implementations. The protocol classes take injected transport, monotonic clock, and random source for tests; default constructors own socket implementations.
- ESP32 discovery sends to the subnet-directed broadcast address calculated from a live IPv4 interface. Host tests route broadcast to loopback. A device discovers at configured intervals, retains at most the configured candidate count, and honors rejection cooldown. Manual mode requires explicit `connect` after discovery.
- Default IDs use the ESP32 factory MAC, normalized as lowercase hex without separators. Host defaults use random identifiers. Sessions use 16 random bytes encoded as 32 hex characters.
- Initial registration is bounded by each endpoint's pre-registration message limit. The hub returns the minimum advertised receive limit. Exact payload-size negotiation and very small limits need additional fault tests.
- A lost TCP connection marks the registry record disconnected; it does not extend the lease. A reconnect before expiry replaces the session and keeps one record. Old sessions fail renewal and cannot unregister the replacement. An explicit disconnect suppresses automatic retry. Unregister sends a framed request, suppresses retry immediately, and waits for server close or request timeout.
- Nondefault policy, validator, resolver, and authentication behavior are deferred and fail closed. No authentication feature is claimed. Registration policy settings cannot silently take effect without enforcement.
- Current event queues are bounded, but saturation and terminal-event reservation are not yet fully verified. Protocol callbacks are queued for `poll` and invoked outside the mutex. Background networking runs independently of application polling.
- The ESP8266 adapter is out of Phase 2. Platform-specific translation units are excluded from its Arduino build; public interface design retains the future client extension point.
