# Phase 1 decisions and open requirements

Status: Phase 1 record; Phase 2 choices and results are in [ADR 0002](0002-phase-2-decisions.md). `IDCP-specification.md` remains authoritative.

- The host build compiles the common core only. No JSON codec or SDK version is pinned until a measured ESP32 and ESP8266 build spike. Wire JSON parsing belongs to Phase 2.
- Manifest and channel validation is independent of JSON. IDs and names must be nonempty, channel IDs unique, enum options nonempty and unique, numeric limits finite and ordered, and steps positive. Numeric limits apply only to integer and float channels. String, enum, and color values have no numeric limits. A null value means unavailable for telemetry; actuator writes will reject null in Phase 4.
- The validator takes an explicit channel limit. Default is 16; lightweight callers use 8. This avoids silently applying a platform profile in the common core.
- Profile override semantics remain unresolved. Phase 1 keeps the specification's public config fields and does not resolve `Auto`; a profile factory or explicit optional overrides will be selected after the platform memory spike.
- TCP framing has a fixed four-byte header, a caller supplied maximum (8192 standard, 2048 lightweight), and incremental input. A zero or excessive length is a terminal protocol error; callers close that connection. The framing layer does not parse JSON. Partial writes use a bounded cursor and do not copy payloads.
- Authentication declarations are retained. Any implementation of `begin` with SharedSecret, Optional, or Required must return an unsupported result until challenge-response is implemented. `access_key` is only a public identifier.
- Concrete DeviceClient and HubServer network behavior, default ID generation, codec choice, lifecycle completion rules, and exact wire schemas remain Phase 2+ work. Header declarations do not imply working connectivity.
