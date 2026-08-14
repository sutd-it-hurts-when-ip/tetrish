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


---

# Networking

Owns `libtetrissh` (secure session), `libhtttp` (protocol parser and serialiser), the TCP listener
inside `tetrisd`, and request dispatch.

## Section N1: Layers

Three layers sit above the kernel, and the upper two are ours:

```
HTTTP messages                                  libhtttp     pure parse/serialise, no I/O
      |
secure session: certificate auth,               libtetrissh  handshake + record layer
RSA-OAEP wrapped AES-256, length framed
      |
TCP via POSIX sockets                           common/net.c
```

`libhtttp` never touches a socket and `libtetrisbrain` never touches either, so the protocol and
the game rules can both be unit tested without a network.

## Section N2: Handshake

Four steps, every blob prefixed with a 4-byte big-endian length:

| # | Direction | Payload |
|---|-----------|---------|
| 1 | client → server | fresh 32-byte nonce |
| 2 | server → client | X.509 certificate, PEM |
| 3 | server → client | RSA-PSS signature over that nonce |
| 4 | client → server | RSA-OAEP wrapped 32-byte session key |

The server signs the **client's** nonce rather than anything it picks itself. That is what makes
the proof fresh: a signature recorded from an earlier session is worthless against a new nonce.

The client verifies in a deliberate order — certificate chain first, then the signature, and only
then does it generate and send a session key. Wrapping a key before either check would hand a
secret to an unauthenticated peer.

## Section N3: Record layer

Every post-handshake byte travels as:

```
[4-byte big-endian length][ IV (16) || AES-CBC ciphertext || HMAC-SHA256 (32) ]
```

The body is produced by PA2's `session_encrypt()` / `session_decrypt()`, used unmodified as the
assignment requires. `sh_seal` / `sh_open` in `session.c` are thin wrappers that bound the sizes
before anything is allocated and move between `common.c`'s heap buffers and the fixed buffers the
rest of `libtetrissh` uses.

Encrypt-then-MAC: the HMAC covers the IV as well as the ciphertext, and `session_decrypt` verifies
it with `CRYPTO_memcmp` and returns `NULL` **before** attempting any decryption, so forged input
never reaches the cipher and the comparison cannot be timed. A fresh random IV per record means
identical plaintexts never produce identical ciphertexts.

`common.c` is likewise used unmodified for certificate loading and chain verification, RSA-PSS
signing and verification, RSA-OAEP wrapping, and session key generation.

> **Cipher strength, worth knowing before the Q&A.** The handout describes a "32-byte AES-256
> session key". `common.c` does generate a 32-byte key, but splits it into a 16-byte HMAC key and a
> 16-byte AES key and calls `EVP_aes_128_cbc()` (`common.c:489` and `:570`) — so the cipher on the
> wire is **AES-128-CBC**, not AES-256. We use `common.c` as instructed rather than substituting
> our own cipher, so this is a property of the mandated primitive, not of the session design. The
> framing would support AES-256 unchanged if `common.c` were ever allowed to be modified.

## Section N4: HTTTP

Standard shape: `METHOD SP PATH SP "HTTTP/1.0" CRLF`, headers, blank line, body.

| Method | Path | Body |
|--------|------|------|
| JOIN / LEAVE / START | `/room/<id>` | — |
| MOVE | `/room/<id>/player/<pid>` | `LEFT` or `RIGHT` |
| ROTATE | `/room/<id>/player/<pid>` | `CW` or `CCW` |
| DROP | `/room/<id>/player/<pid>` | `SOFT` or `HARD` |
| HOLD | `/room/<id>/player/<pid>` | — (extension, see below) |
| STATE | `/room/<id>` | encoded snapshot, server originated |

`HOLD` is an extension beyond the required method set. `libtetrisbrain` implements a hold slot and
`tetrisu` already binds a key to it, so the protocol carries it rather than dropping a working
feature at the network boundary.

Because `libtetrissh` delivers whole frames, `libhtttp` never sees a partial message and needs no
streaming parser. Parsing is one-shot into fixed-size stack structs, no `malloc`.

`STATE` bodies encode `tb_snapshot_t` field by field in big-endian (`snapshot_codec.c`) rather than
copying the struct as a block, so the wire format does not depend on compiler padding or host byte
order.

## Section N5: Threat model

| Threat | Mitigation |
|---|---|
| Server impersonation / MITM | X.509 chain verification against the bundled CA |
| Replay of the server's identity proof | client-generated fresh nonce, signed with RSA-PSS |
| Eavesdropping | AES-256-CBC over every post-handshake byte |
| Tampering / bit-flipping | encrypt-then-MAC HMAC-SHA256, constant-time `CRYPTO_memcmp` |
| Memory exhaustion | 64 KiB frame ceiling enforced before any copy → `413` |
| Slowloris / handshake DoS | non-blocking master plus a 10s per-connection handshake deadline |
| Player spoofing via `Player-Id` | identity assigned by the server at JOIN and bound to the session; a mismatch is `403` |
| Command flooding | per-tick request allowance, excess answered `429` |
| Broken connections | `SIGPIPE` ignored, `MSG_NOSIGNAL` on send, `EPIPE` surfaced as an error |
| Control-plane starvation | `tetrisctl` uses separate IPC, and the listener can never block the master |

The `Player-Id` header is client-supplied and therefore untrusted. `dispatch.c` checks it against
the identity the server issued for that session, and also checks that the path addresses the same
player, so editing a header cannot drive someone else's board.

## Section N6: Concurrency and locking strategy

**There are no mutexes anywhere in the daemon, and none are needed.** Isolation is by process:

- `tetrisd` master — single-threaded `poll()` loop. Watches the signalfd, the listening socket, and
  every in-progress handshake. Owns a connection only until it learns which room the client wants.
- room worker — one forked process per room, single-threaded `poll()` loop over five sources:
  the master socketpair, signalfd, tick timerfd, garbage queue, and its one client socket. Owns its
  `tb_game_t` outright; no other process can reach it.
- `tetrislogd` — separate process, receives records over a POSIX message queue.

Because each `tb_game_t` lives in exactly one process and is touched by exactly one thread, there
is no shared mutable game state to protect.

The only shared memory is the lobby (`lobby_t` in `shm`), and it follows a **single-writer**
discipline: only the master ever writes it, room workers only read, and every field is `_Atomic`.
A mutex in shared memory was deliberately avoided — a worker crashing while holding one would
deadlock every other process.

Cross-process channels and their direction:

| Channel | Mechanism | Writer | Reader |
|---|---|---|---|
| log records | POSIX mq, `O_NONBLOCK` | any process | `tetrislogd` |
| room table | shared memory, `_Atomic` | master only | workers |
| client handoff | `SCM_RIGHTS` over socketpair | master | one worker |
| garbage | per-room POSIX mq, `O_NONBLOCK` | any worker | owning worker |

Every message queue is opened `O_NONBLOCK`, so **no game-critical path can block on IPC**; a full
queue drops the record and increments an observable drop counter instead.

Lock acquisition order: not applicable, as there are no locks.

## Section N7: Configuration

Read from the environment, which `.tetrishrc` populates:

| Variable | Default | Used by |
|---|---|---|
| `LISTEN_PORT` | `6767` | both — server binds it, client dials it |
| `CA_PATH` | `certs/ca.crt` | client, to verify the server |
| `CERT_PATH` / `KEY_PATH` | `certs/server.crt` / `.key` | server identity |
| `TETRISH_SERVER` | `127.0.0.1` | client, server address |
| `TETRISH_ROOM` | `1` | client, room to join |
| `TETRISH_OFFLINE` | unset | set to any value to play locally with no server |

Relative paths are resolved against the project directory, not the working directory, because the
daemons `chdir("/")` when they detach.

## Section N8: Running it

```bash
./scripts/gen_certs.sh          # once; add any LAN IPs as arguments
make all
bin/tetrislogd && bin/tetrisd   # or `tetris-up` inside the tetrish shell
TETRISH_ROOM=1 bin/tetrisu
```

For two machines, generate the certificates with the server's LAN address so it appears in the
certificate SANs, then copy `certs/ca.crt` to the client machine:

```bash
./scripts/gen_certs.sh 192.168.1.50
TETRISH_SERVER=192.168.1.50 TETRISH_ROOM=2 bin/tetrisu
```

`tetrisd` binds `0.0.0.0`, so it is reachable from the LAN as-is.

> **WSL2 note.** In its default NAT mode a server inside WSL2 is *not* reachable from another
> machine. Either add `networkingMode=mirrored` under `[wsl2]` in `%USERPROFILE%\.wslconfig` and
> run `wsl --shutdown`, or forward the port with `netsh interface portproxy`.

## Section N9: Verifying the traffic is encrypted

```bash
sudo tcpdump -i any -w cap.pcap tcp port 6767
```

Open `cap.pcap` in Wireshark. The certificate and the nonce are visible during the handshake, both
public by design. Everything after is opaque: no `HTTTP/1.0`, no method names, no `Player-Id`.

Capturing needs `CAP_NET_RAW`, which a stock WSL2 install does not grant. The same property can be
shown without privileges by relaying the connection through the wiretap tool in the scratch
harnesses, which records both directions and scans them for plaintext protocol markers.

## Section N10: Tests

`make unit` covers `libhtttp` with 33 cases: malformed requests, unknown methods, wrong protocol
version, `Content-Length` disagreement in both directions, oversize body and oversize frame both
mapping to `413`, overlong paths, header table overflow, request and response round trips,
snapshot codec round trip and byte order, and the input/command mapping.

Behaviour that needs real sockets is covered by harnesses rather than unit tests: handshake over a
real connection, tamper rejection on a live session, wrong trust anchor, spoofed `Player-Id`,
double join, and garbage delivery reaching a connected client's board.

## Section N11: Two libtetrisbrain bugs found during integration

Both were invisible locally and only showed up once a server drove the engine at a different rate.

**1. The opening bag was never seeded.** `tb_game_init` (`board.c`) `memset`s the game struct,
zeroing `bag[]` and `bag_pos`, but never filled the bag. `draw_from_bag` only refills once
`bag_pos` reaches `TB_BAG_SIZE`, so the first 14 draws returned the zeroed bag — `TB_PIECE_NONE` —
and no piece spawned. `tetrisu` hid this by ticking at frame rate and draining the dead bag in
about a quarter of a second.

*Fixed at source:* `refill_bag` is no longer `static` (it follows the same `extern`-at-use-site
pattern the module already uses for `get_piece_cells`, `lock_piece`, and friends), and
`tb_game_init` now calls it. After init the bag holds a properly shuffled 7-bag pair, so a piece
spawns on tick 1 and the struct is fully valid the moment init returns.

**2. `tb_tick` is a frame tick, not a gravity tick.** `gravity_period` (30) and `lock_delay_max`
(10) are counted in whole `tb_tick` calls, and the lock-delay comments say "every frame".
`tetrisu` drives it at ~60fps via `napms(16)`, so gravity works out at ~0.5s per row.

The room worker's tick interval was a placeholder 500ms, which stretched every one of those
counters by 30×: one row of gravity every **15 seconds**. `TICK_INTERVAL_MS` is now 16 to match the
engine's units, measured at 0.48s per row.

Because the game now advances 60 times a second, snapshot pushes are decoupled from it:
`STATE_INTERVAL_TICKS` sends state at roughly 30Hz, and the rate-limit allowance refills once per
~1s window rather than per tick.

If the tick rate is ever changed again, remember it scales gravity and lock delay with it — the
engine has no notion of wall-clock time.

