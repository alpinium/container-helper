---
name: feature
description: Implement one module of container-helper end to end with the agent team (architect → programmer + tester in parallel → reviewer). Use when the user types /feature followed by a SPEC section or requirement IDs, e.g. "/feature §4.5 read-only-root".
---

Run the agent pipeline for: **$ARGUMENTS**

Pick a short module name from the SPEC section (e.g. `rootfs`, `caps`, `memory`).

1. **architect** — call the `architect` agent with the SPEC section, requirement IDs and module
   name. Wait for it. Show the user its API summary and any open questions it added to SPEC §9.
2. **programmer + tester in parallel** — in ONE message, call the `programmer` agent
   (implement `src/<module>.c`, wire `src/main.c`) and the `tester` agent
   (`tests/test_<module>.c`, black-box). Wait for both.
3. **reviewer** — call the `reviewer` agent on the module. Wait for it.
4. If the verdict is CHANGES REQUESTED: send each blocker to the agent that owns the file
   (code → programmer, test → tester, API → architect), then run the reviewer again.
   At most 2 rounds; then stop and ask the user.
5. Finish with a table: role, model, files written, result. Do not commit unless the user asks.
