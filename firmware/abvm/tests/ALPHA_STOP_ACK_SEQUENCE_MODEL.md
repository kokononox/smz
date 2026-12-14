# Stop acknowledgement and sequencing — pure host-only model, NOT firmware

Based on `4cbfad5a0118c54fee6f3483be79db27152e31ae`. No target files changed. The target build prohibition remains; do not flash.

Run:
```
python3 firmware/abvm/tests/test_alpha_stop_ack_sequence_model.py
python3 firmware/abvm/tests/test_alpha_stop_ack_sequence_mutations.py
```

The model illustrates (not implements) a stop-and-wait protocol: one move outstanding, session and message IDs, receiver-side duplicate rejection for the last accepted move, a receiver stop latch, repeated stop messages, and acknowledgement matching by kind, session, and ID. The sender refuses further moves while stopping or stopped and stays stopping if the stop or acknowledgement is lost. There is no resume path. Twelve model tests cover ordinary use, lost/delayed acknowledgements, duplicate and mismatched payloads, late commands after stop, session change, and a complete move arriving before stop. Three negative-control tests mutate the model to show tests catch duplicate execution, ignored stop-ack IDs, and the stop-latch bypass.

**Critical scope:** This code is an abstract message-level simulation. It does not import or change actual Pico/ARM code, build frames, model the marker byte, parse UART data, read FIFO state, send HID or release physical buttons. A model STOP_ACK only says that this toy receiver set a logical flag: it is not a hardware or physical-release confirmation. The code assumes a previously established unique session, an available receiver, exact decoded messages, bounded stop-and-wait, and an enabled sender/receiver; it does not implement boot-safe session establishment, persistent epochs, capability negotiation, authentication, reset, safe rearm, timeouts/fault indicators, out-of-order wire bytes, concurrent or blocking handlers, active USB reports, ACK integrity or power failures. The model receiver begins logically enabled; this is an initial condition for tests, not a boot safety proposal. Stop IDs must not be reused in a session. Do not integrate this code or remove build guardrails based on these results.

A command already accepted before STOP cannot be undone. A lost STOP leaves the receiver operating until a retry arrives (and prior already-in-flight output may still execute). A full engineering design needs to define precise confirmation semantics and inspect independent hardware inhibition if immediate stopping is required. Next, evaluate an adapter-level test using real sender and receiver parsing, full-duplex queues and dropped/delayed ACKs; preserve wake rules and all safety interlocks. Recovery after power loss, all output paths and on-board validation remain open.
