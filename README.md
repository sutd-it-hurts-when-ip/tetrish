!!!Important : lines may not be fully accurate, I’ve been commenting on stuff. Please search by function name instead

temp temp temp temp

Section 1: Application-Side Architecture Summary
The application side of tetriSH is split into two parts - a logic engine (libtetrisbrain) and a terminal client (tetrisu). libtetrisbrain owns the rule computation and snapshot generation, which is then fed to the client, tetrisu. tetrisu owns the input collection, client runtime and the rendering in the terminal (ncurses)

Section 2: libtetrisbrain
The libtetrisbrain module is the “brains” of the Tetris game. It owns:
Piece generation
Movement and rotation
Gravity and ticks, lock delay
Line clearing and scoring
Hold function
Ghost blocks calculation
Snapshot generation and game state calculation (game over)
It uses a pseudo-random 7-bag random number generator, so assuming games start on the same seed, there should be the exact same incoming tetrominoes and if there are identical inputs, they should produce identical game snapshots at identical ticks.
The consumers should also be using the game snapshots generated instead of redoing any kind of gameplay logic.
Garbage hole generation uses above mentioned psuedo-random 7-bag random number generator for determinism, and ghost blocks, moving blocks and next queue are all snapshot owned (server authoritative).

Section 3: tetrisu
The tetrisu module is the “dumb client” of the Tetris game. It owns:
Key / input polling
Runtime (struct that stores game state, connection etc.) lifecycle
Snapshot (fed from libtetrisbrain) rendering
Shutdown behaviour
Connection boundaries
Importantly, the client renders from a client-held snapshot provided to it from libtetrisbrain instead of recomputing the game. The snapshot that is updated (currently by both local and libtetrisbrain?) is treated as the render source.

Section 4: Temporary Fallback Behaviour
– to be filled

Section 5: Integration Handoff (for teammates)
DON’T TOUCH : libtetrisbrain rules & state transitions (brain.c, board.c), renderer, client snapshot ownership model

Integration points: input forwarding phase, snapshot refresh phase and connection abstraction. When the remote-authoritative mode is enabled, the local fallback backend should no longer mutate authoritative gameplay state.



Scope:
Outbound: local player input (tetrisu) → serialized action → server (libtetrisbrain)
Inbound: authoritative server snapshot (libtetrisbrain) → serialized game state → client snapshot (tetrisu) → render (renderer.c, ui_markup.c…)

End-to-End loop idea:
Execution order in client loop (main.c) →
Poll local input (phase_poll_input) → forward non-empty inputs into function (phase_forward_input) which calls → tetrisu_conn_send_input
Refresh runtime.snapshot 
Render runtime.snapshot

Implementation:
conn.c ⇒ Add transport/session fields to conn.h (fields for TCP socket/file descriptor, secure session state from libtetrissh etc etc), implement TCP + secure session setup in conn.c (line 11, tetrisu_conn_open()), implement teardown after in conn.c (line 18, tetrisu_conn_close()), Serialize & send player actions in conn.c (line 29 (tetrisu_conn_send_input()) ← tetrisu_conn_send_input() is called at phase_poll_input (main.c, line 40), which is called after polling for input on the client (view main loop at line 151).
main.c ⇒ Implement remote state ingestion (refresh_snapshot_from_remote_backend). It should accept the state given by libtetrisbrain and update the local snapshot accordingly.

Connection layer: Implement open/close
TCP + secure session setup in tetrisu_conn_open() at source/tetrisu/conn.c : line 13
Teardown in tetrisu_conn_close() at source/tetrisu/conn.c : line 20

Outbound actions (inputs and stuff)
Implement serialization / write in tetrisu_conn_send_input at source/tetrisu/conn.c : line 31
Function called from phase_forward_input in source/tetrisu/main.c : line 41, then from the main loop at line 167

Inbound actions (authoritative game STATE)
Implement non-blocking (no sleep/wait) read game state in tetrisu_conn_poll_game_state at source/tetrisu/conn.c : line 40
Convention: if no complete server STATE ready, return 0 immediately. 
Consume from refresh_snapshot_from_remote_backend in source/tetrisu/main.c : line 78
conn.c should read available socket bytes in a non-blocking way, decode the completed STATE frames, write the decoded snapshot to conn.pending_game_state, set has_pending_game_state to 1. The next main loop should copy the snapshot to the client snapshot and set the flag back to 0 ← this has been implemented in line 47, which happens while polling, set snapshot_out (aka $runtime→snapshot) to conn.pending_game_state.



I haven’t done much tests (unit/integration yet, I’m just writing this out for you guys so this doesn’t become a bottleneck later.) → literally just one unit test (test_tetrisbrain.c) that verifies that given the same seed and inputs the gameplay is deterministic.

