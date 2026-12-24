# Phase 3 registration policy decisions

Status: implemented where described; limits and untested cases remain pre-release decisions. The specification remains authoritative.

- Declarative policy evaluation is independent of transport and registry code. Ordered first-match rules use a single allocation-free glob matcher. Discovery evaluates only fields actually present in the UDP request, so missing metadata cannot cause a definitive denial.
- A policy update increments a revision. Pending validation decisions are checked against the current revision before commit. A validator replacement increments the same revision.
- A validator runs only through `poll()`, outside the hub mutex. A registration waits for a bounded pending slot and a 5-second default timeout. Stale decisions are discarded by connection token and policy revision. A revision change triggers a fresh validation under the new policy/validator.
- A lease override is accepted only between 5 and 3600 seconds. Renewals re-evaluate policy and validator, and a valid override replaces the prior duration. Explicit revalidation never extends a lease.
- The implementation caps rules at 16, patterns and classification fields at 96 characters, and local diagnostic reasons at 128 characters. Pending validation is bounded by the connection and event queues. These are pre-release choices and can be revised after ESP32 memory measurements.
- `RegistrationResult` maps wire rejection codes to specific public results, including `RegistryFull`, `ResourceLimitExceeded`, and `Timeout`. Validator denial uses `REGISTRATION_DENIED`; callback reason stays local to the hub.
- Existing registrations are checked on every renew. Explicit `revalidateDevices()` returns `Ok` when work is accepted, queues validator callbacks, and never extends a lease. A denied device is removed with `PolicyChanged`. Policy changes alone leave existing sessions until renew or explicit revalidation.
- The pending connection limit counts only connections awaiting registration. Registered connections count toward `maxDevices`; the combined socket vector is bounded by `maxDevices + maxPendingConnections`.
