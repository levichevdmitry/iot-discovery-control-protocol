# IDCP

IDCP is a C++17 library for LAN discovery, lease-based registration, and future telemetry and control. [IDCP-specification.md](IDCP-specification.md) is the requirements source.

## Current implementation

Phase 1 models, validation, glob matching, and TCP framing remain available. Phase 2 adds `DeviceClient` and `HubServer`, ArduinoJson 7 wire encoding, UDP discovery, bounded hub candidates, nonblocking TCP, registration, in-memory registry, explicit lease renewal, session replacement, expiry, reconnect, and manual disconnect/unregister. ESP32 uses lwIP sockets, `esp_timer`, hardware randomness, and FreeRTOS background tasks. Host builds use BSD sockets. `poll()` dispatches application callbacks without holding the registry mutex.

Telemetry, control, registration policy enforcement, custom validators, and authentication are later phases. Nondefault policy and authentication configurations return `UnsupportedOperation` at `begin`; callback and resolver settings also make registration fail closed. Methods outside Phase 2 return `UnsupportedOperation` where their return type permits it. `access_key` is a public identifier, not a secret.

## Protocol flow

```mermaid
sequenceDiagram
    participant Device
    participant Hub
    Device-->>Hub: UDP discover
    Hub-->>Device: UDP discover_response
    Device->>Hub: TCP connect
    Device->>Hub: register + manifest + receive limit
    Hub->>Device: register_response + session + lease
    Device->>Hub: renew at half lease
    Hub->>Device: renew_response
```

```mermaid
stateDiagram-v2
    [*] --> Stopped
    Stopped --> WaitingForNetwork: begin
    WaitingForNetwork --> Discovering: network ready
    Discovering --> Connecting: hub selected
    Connecting --> Registering: TCP connected
    Registering --> Registered: accepted
    Registering --> Discovering: denied
    Registered --> Reconnecting: TCP lost
    Reconnecting --> Connecting: retry known hub
    Registered --> WaitingForNetwork: manual disconnect
```

Each registration gets a new session bound to one TCP connection. A reconnect replaces the old session without a remove/add event if the prior lease is active. The hub marks a lost connection disconnected and retains its registry entry until expiry. Only an explicit renew extends a lease. `disconnect()` and `unregisterDevice()` suppress automatic reconnect until the application calls `connect()` or `discover()`. The hub closes an obsolete connection; its messages cannot mutate the replacement session.

## Build and test

Host builds require CMake, a C++17 compiler, and ArduinoJson 7.4.3 headers. Loopback socket tests need permission to bind local sockets.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
```

If Apple Command Line Tools cannot find `<cstdint>`, use its SDK headers for this build:

```sh
cmake -S . -B build -DCMAKE_CXX_FLAGS="-isystem $(xcrun --show-sdk-path)/usr/include/c++/v1"
cmake --build build
ctest --test-dir build --output-on-failure
```

Arduino examples: [BasicDevice](examples/BasicDevice/BasicDevice.ino) and [BasicHub](examples/BasicHub/BasicHub.ino). Replace Wi-Fi placeholders, connect both boards to the same IPv4 broadcast domain, then compile with:

```sh
arduino-cli compile --fqbn esp32:esp32:esp32 --library . examples/BasicDevice
arduino-cli compile --fqbn esp32:esp32:esp32 --library . examples/BasicHub
arduino-cli compile --fqbn esp32:esp32:esp32s3 --library . examples/BasicDevice
```

Native ESP-IDF examples are under `examples-idf/`; set `IDF_PATH`, install the managed ArduinoJson dependency, add this repository as an extra component directory, and replace Wi-Fi placeholders. Native ESP-IDF compilation has not been verified in this workspace because `idf.py` is unavailable.

## Execution and limits

`ExecutionMode::Cooperative` advances networking and callbacks through `poll()`. `Auto` and `Background` use a background network task on ESP32; `poll()` still dispatches callbacks. Public calls are mutex protected, and callbacks may call ordinary API methods. Do not call `poll()` concurrently or recursively. `end()` stops the task and closes sockets. On host, `Auto` also starts a background worker.

The configured device, pending connection, candidate, message, send queue, and event queue limits are enforced in the relevant paths. Defaults are 16 devices, 16 channels per device, four pending connections/candidates, and 8192-byte messages. These are configuration limits, not measured heap guarantees. Lightweight profile currently limits device manifests to eight channels; full profile resolution and memory measurements remain open. See [Phase 2 decisions](doc/adr/0002-phase-2-decisions.md).

## Validation status and remaining work

Five host suites pass: Phase 1 core, loopback registration/rejection, lease/session, UDP discovery, and restart/recovery. Arduino ESP32 device and hub and ESP32-S3 device and hub compiled with Arduino core 3.3.7; these are compile results, not hardware validation. ESP8266 remains a future adapter. Native ESP-IDF is not yet verified. Pending Phase 2 hardening includes broader fault injection, duplicate-request and queue-overflow coverage, background execution stress tests, and hardware memory/reconnect measurement. Phase 3 adds registration policy. Later phases add telemetry, control, and authentication.
