# In-flight work

Fetch `origin/main` before claiming or updating work. This file is the shared snapshot at that commit. Publish the claim before editing code, through the maintainer or an authorized fast-forward update. If Git rejects the push, refetch and recheck numbers and scope before retrying. Update the row when scope, status, or queue position changes; on landing, record the commit if another sprint depends on it, otherwise remove the row.

**Transition:** Unused sprints 522–539 are reserved for the `develop` agent until that crew has rebased onto the version with this registry and switched to claiming here. Keep its already-used sprint numbers; never reuse them. The maintainer coordinates claims out of band until the switch.

| Stream | Sprint | Owner | Scope | Base SHA | Status | Landing order |
| :--- | ---: | :--- | :--- | :--- | :--- | :--- | :--- |
| Scalar conversions | 493 | Sprint 493 lead | Float and complex to scalar conversions, including SROA | `1b5ccdb6` | In flight; revalidate against Sprint 521 before landing | After 495 |
| Compound assignment | 494 | Sprint 494 lead | Compound-assignment sibling fixes | `1b5ccdb6` | In flight; gates passed on Sprint 500; revalidate on the new base | After 493 |
| Developer workflow | 495 | Sprint 495 lead | Parallel-work rules and this list | `f191df81` | Landed with this snapshot | Before 493 and 494 |
| Develop | 520 | Develop lead | Complex-to-scalar conversion family | `1b5ccdb6` | Landed as `22e02666` | Landed |
| Develop | 521 | Develop lead | Complex long double layout and marshalling | `22e02666` | Landed as `f191df81` | Landed |
