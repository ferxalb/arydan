# Security

Experimental software. Use trusted file paths and isolate untrusted workloads. Read [the threat model](docs/security-model.md). No production security or formal verification guarantee is offered.

Privately contact the Enosis Labs repository maintainers with the revision, host, exact invocation, minimal input, expected behavior and impact. Use private repository vulnerability reporting when enabled. No dedicated address or response schedule is established here. Withhold sensitive reproducers from public issues. Redact user names, paths and host details from reports.

Built `erydan` binaries embed the compiler path chosen at configure time. Debug and sanitizer builds also embed local source paths, so distribute only inspected Release builds.
