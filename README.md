# IDCP

IDCP is a C++17 library for LAN discovery, lease-based registration, telemetry, and remote control. [IDCP-specification.md](IDCP-specification.md) is the requirements source.

## Current implementation

Phase 1 models, validation, glob matching, and TCP framing remain available. Phase 2 adds `DeviceClient` and `HubServer`, ArduinoJson 7 wire encoding, UDP discovery, bounded hub candidates, nonblocking TCP, registration, in-memory registry, explicit lease renewal, session replacement, expiry, reconnect, and manual disconnect/unregister. Phase 3 adds ordered registration rules, conservative discovery prefiltering, asynchronous custom validation, dynamic policy updates, renew and explicit revalidation, diagnostics, and registry filtering. Phase 4 adds lifecycle, telemetry, sleep preparation, and remote control. ESP32 uses lwIP sockets, `esp_timer`, hardware randomness, and FreeRTOS background tasks. Host builds use BSD sockets. `poll()` dispatches application callbacks without holding the registry mutex.

Phase 4 adds lifecycle metadata, lease policy, availability states, planned sleep, full and partial telemetry, confirmed publications, hub state caching, state requests, and bounded remote commands. Nondefault authentication configurations return `UnsupportedOperation`; a key resolver remains unsupported. Type and group names are application defined. `access_key` is a public identifier, not a secret or proof of identity.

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

## Registration policy

`DeviceManifest` has optional `type`, `group`, and `accessKey` strings; absent fields decode to empty strings. Rules match device ID, name, model, type, group, and access key identifier with all fields combined by AND. `*` matches zero or more characters; `?` matches one. Matching is case sensitive. Rules run in order, and the first match wins. With no match, `defaultAction` applies. The default policy allows all valid devices.

```cpp
HubConfig config;
config.registration.defaultAction = RegistrationAction::Deny;
RegistrationRule denyActuators;
denyActuators.action = RegistrationAction::Deny;
denyActuators.type = "actuator.*";
RegistrationRule allowRoom;
allowRoom.group = "room.alex";
config.registration.rules = {denyActuators, allowRoom};
hub.begin(config);
```

The hub checks discover metadata before replying. Missing fields make the prefilter conservative: it responds when the available fields cannot prove denial. Every TCP registration receives a full policy check, including if policy changed after discovery.

```mermaid
flowchart TD
    A[Register and validate manifest] --> B{Ordered policy allows?}
    B -- No --> R[Reject]
    B -- Yes --> C{Authentication disabled?}
    C -- No --> R
    C -- Yes --> D{Validator installed?}
    D -- No --> E[Commit session]
    D -- Yes --> F[Queue validation for poll]
    F --> G{Decision current and allowed?}
    G -- No --> R
    G -- Yes --> E
```

```mermaid
sequenceDiagram
    participant Device
    participant HubA as Hub: room.alex
    participant HubB as Hub: room.max
    Device-->>HubA: discover group room.alex
    Device-->>HubB: discover group room.alex
    HubA-->>Device: discover_response
    Device->>HubA: TCP register + full manifest
```

`setRegistrationValidator()` receives a validated manifest and a context with remote address, prior registration, existing device snapshot, and authentication status. Its lease override must fit `HubConfig::lease.minLeaseSec` through `maxLeaseSec`. The callback runs through `poll()` outside the hub mutex, so it may call ordinary hub APIs. In background mode the network task continues while the application callback runs; in cooperative mode a slow callback delays networking. Registration validation times out after `registrationTimeoutMs` (default 5 seconds), and a stale decision cannot commit after a disconnect or policy/validator replacement.

```mermaid
sequenceDiagram
    participant Network as Network task
    participant Poll as Application poll()
    Network->>Network: Validate manifest and policy
    Network->>Poll: Queue validator request
    Poll->>Poll: Invoke application validator
    Poll->>Network: Return decision with revision
    Network->>Network: Recheck session, time, and current policy
    Network-->>Poll: Queue registration event
```

`setRegistrationPolicy()` validates and atomically replaces the policy. Existing devices remain until renewal or `revalidateDevices()`. Renewal checks current policy and validator, then recalculates the lease; a denial removes the device with `PolicyChanged`. Explicit revalidation queues callbacks and does not extend leases. `Result::Ok` means the request was accepted; callback-based revalidation completes later through `poll()`. `getDevices(filter)` returns safe copies and uses the same glob matcher for all string fields plus exact optional `connected` and `authenticated` flags.

```mermaid
flowchart LR
    A[Policy update] --> B[New discovery and registration use revision]
    A --> C[Existing devices retained]
    C --> D[Next renew or revalidateDevices]
    D --> E{Current policy and validator allow?}
    E -- Yes --> F[Keep registration]
    E -- No --> G[Remove with PolicyChanged]
```

Examples: [GroupFilteredHub](examples/GroupFilteredHub/GroupFilteredHub.ino), [ClassifiedDevice](examples/ClassifiedDevice/ClassifiedDevice.ino), [CustomRegistrationHub](examples/CustomRegistrationHub/CustomRegistrationHub.ino), and the [two-hub setup](examples/MultiHubDemo.md).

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

## Lifecycle, telemetry, and control

`ManifestBuilder` defaults to `AlwaysOnline`. A periodic device sets `PeriodicWakeup`, an expected wakeup interval, and optionally a requested lease. `HubConfig::lease` selects the default and allowed range. Requested leases are clamped; a validator override outside the range is rejected. A periodic lease must cover its wakeup interval plus 30 seconds. `HubConfig::leaseSec` remains for older code. Stable device and hub IDs support recovery after a restart, but the hub registry remains in RAM.

```mermaid
sequenceDiagram
    participant Device
    participant Hub
    Device->>Hub: register with lifecycle and manifest
    Hub-->>Device: session and negotiated lease
    Device->>Hub: full state_report
    Device->>Hub: partial state_report for changes
    Device->>Hub: confirmed full state_report
    Hub-->>Device: state_report_response
    Device->>Hub: sleep_prepare
    Hub-->>Device: sleep_prepare_response
    Device->>Device: close TCP and notify onSleepReady
```

`Online` requires a usable connection. A planned disconnect becomes `Sleeping`, then `Overdue` after the expected wakeup plus 30 seconds. An unexpected disconnect is `Offline`. Reconnection creates a new session and reports `Online`. Call `connect()` or `discover()` to resume after prepared sleep if hardware sleep is cancelled. Local updates during preparation return `Busy`; the library never calls hardware sleep APIs.

The device starts each session with a full report, including `null` for unknown values. Dirty changes become partial reports. `publishState()` and `publishChanges()` default to best effort. `DeliveryMode::Confirmed` completes after the hub validates and caches the report, then acknowledges it. `requestState()` asks for a full report. Cached values survive temporary disconnect and sleep. `ChannelState::updatedAtMs` is hub reception time; `valid=false` means unknown. Neither reports nor state requests renew a lease.

`setValue()` and `setValues()` accept absolute output targets. `Ok` means queued. Write handlers run in channel ID order through device `poll()` without a library mutex. `onCommandCompleted()` reports actual values or failure through hub `poll()`. Hardware writes are not transactional: earlier successful handlers remain applied if a later handler fails. A timeout after transmission means the hardware outcome is unknown. Commands are not saved for sleeping devices or replayed after reconnect.

Phase 4 Arduino examples: [ContinuousSensor](examples/ContinuousSensor/ContinuousSensor.ino), [BatterySensor](examples/BatterySensor/BatterySensor.ino), [LedController](examples/LedController/LedController.ino), and [BasicControlHub](examples/BasicControlHub/BasicControlHub.ino).

## Execution and limits

`ExecutionMode::Cooperative` advances networking and callbacks through `poll()`. `Auto` and `Background` use a background network task on ESP32; `poll()` still dispatches callbacks. Public calls are mutex protected, and callbacks may call ordinary API methods. Do not call `poll()` concurrently or recursively. `end()` stops the task and closes sockets. On host, `Auto` also starts a background worker.

The configured device, pending connection, candidate, message, send queue, and event queue limits are enforced in the relevant paths. Defaults are 16 devices, 16 channels per device, four pending connections/candidates, and 8192-byte messages. Phase 3 caps policies at 16 rules, patterns at 96 characters, classification values at 96 characters, and local diagnostic reasons at 128 characters. Pending validator work is bounded by pending connections and the event queue. These are configuration limits, not measured heap guarantees. Lightweight profile currently limits device manifests to eight channels; full profile resolution and memory measurements remain open. See [Phase 2 decisions](doc/adr/0002-phase-2-decisions.md) and [Phase 3 decisions](doc/adr/0003-phase-3-decisions.md).

## Validation status and remaining work

Sixteen host suites pass, covering Phase 1–3 regressions and Phase 4 lifecycle, telemetry, sleep, and control paths. Arduino ESP32 and ESP32-S3 Phase 2–3 examples compiled with core 3.3.7. Phase 4 `LedController` and `BasicControlHub` compiled for ESP32; `BatterySensor` compiled for ESP32-S3 with the same core. These are compile results, not hardware validation. ESP8266 remains a future adapter. Native ESP-IDF is not verified because `idf.py` is unavailable. Remaining work includes broader failure and saturation tests, background execution stress, hardware memory/reconnect measurement, and future authentication.
