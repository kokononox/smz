# Alpha scope decision — 2026-12-14

The user chose to drop the dedicated power-loss protection work and continue toward delivery of Classroom Studio with the same 30 native firmware identities for original Raspberry Pi Pico. After a power outage the user can manually recalibrate the relevant position at a later convenient time. Do not spend further time designing or testing a dedicated power-cut guard as a delivery requirement.

This decision is not a guarantee of automatic detection, a forced calibration prompt, the number of affected positions, preservation of settings, or safe operation immediately after power returns. Existing sensor/uncertainty and output behavior during normal operation remain separate concerns; the user did not request their removal. Do not present an unvalidated build as production-ready or remove unrelated host-only build gates merely because the power-cut guard is out of scope. Beta is not to be modified.

Continue from `982e7941dbc11d12088186e9bc89c31ea209803e`. The joint-classifier/recovery build gate also protects against an unintegrated hybrid, independently of the discarded pre-arm power-loss design. Resolve the remaining product behavior and integration work without making that power-loss design a prerequisite.
