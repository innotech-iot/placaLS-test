# Machine business rules

Run from the project root:

```sh
python3 test/machine/run_business.py
python3 test/machine/run_topics.py
```

`run_business.py` compiles the real machine persistence and worker code. Files
are stored in isolated temporary directories; current, dosing reports, MCP23017,
relays and the RTOS are simulated. It covers:

- A saved busy cycle waits for valid physical current. Active current allows
  recovery; idle current clears the previous cycle. Recovery also waits for an
  online dosing report before activating pumps.
- Completed pump entries remain completed across a reboot. Pending commands
  from a previous boot are discarded, including when the saved state is free.
- Requests are checked again before execution. Locked, busy, invalid-current,
  offline-dosing and error conditions cannot authorize a new cycle.
- Submitting stages and the request is protected by the same machine mutex.
  The pending flag remains set during startup and is cleared together with the
  transition to busy, preventing another request from changing those stages.
- Any machine error stops all seven pump outputs and both coin relays. Long
  pulses check faults between waits of at most 20 ms. This is a software polling
  interval, not a guaranteed electrical shutdown time.
- Losing current validity or dosing communication during dosing stops outputs
  before writing the error history. MCP write failures also enter error state.
- History replacement uses a temporary file and rename. Failed replacement
  preserves the previous file and enters error state in RAM.
- A missing or timed-out history mutex enters error state and blocks mutations;
  availability checks fail closed.

`run_topics.py` executes the production MQTT dispatcher. Only the exact action
topic reaches its handler, maintenance blocks commands, and simulation topics
cannot replace physical readings in production.

Action response additions: `-6` means locked; `-7` means the request could not be
stored. Existing `-3`, `-4`, `-9` and `-10` responses are preserved. A condition
that changes during parsing and is caught by the final submission check returns
`-3` without replacing the stages.

The history binary layout is unchanged. Recovery retains completed pump flags;
it does not persist elapsed milliseconds for a pump interrupted by a power loss.
An unfinished pump can therefore run its configured duration again after valid
busy recovery. Hardware validation is still required for current calibration,
ESP-NOW communication, electrical shutdown and complete machine cycles.
