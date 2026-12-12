# 3su-relay

A small relay for 3su online rooms. Consoles connect to it over TCP, create or
join a room by a six-character code, and the relay forwards their packets to
each other. The host console still runs the room (the same `core::net::Session`
as local wireless); the relay only forwards packets, keeps the list of public
rooms and tells the room when someone drops.

It is meant for one group of friends running their own copy. It has no
accounts, keeps nothing on disk, and never connects anywhere itself. 3su does
not talk to any other online service.

## Build

Needs a C++17 compiler and CMake on Linux (or another Unix with `poll()`).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target 3su-relay relay_tests
./build/relay_tests          # protocol, room rules, limits and a real localhost server
```

The binary is `build/3su-relay`. It has no dependencies beyond libc and
libstdc++.

## Run

```sh
./build/3su-relay --port 27461
```

| Flag | Default | Meaning |
|---|---|---|
| `--bind ADDRESS` | `0.0.0.0` | Address to listen on (`::` for IPv6) |
| `--port PORT` | `27461` | TCP port |
| `--max-clients N` | 512 | Connections at once |
| `--max-rooms N` | 128 | Rooms at once |
| `--quiet` | off | No log lines |

It logs one line a minute with the number of connections and rooms. It does
not log addresses, names or room codes. It stops cleanly on SIGINT or SIGTERM.

On each console: Multiplayer, Online, then enter the server as `host` or
`host:port` (it is saved as `relay_server` in `sdmc:/3ds/3su/settings.ini`;
START in the online lobby changes it).

## Limits built in

- Frames up to 4 KB; game packets up to 1400 bytes.
- 120 frames a second per connection (bursts of 240); a client that floods
  or sends a malformed frame is dropped.
- 256 KB of unsent data per connection, then it is dropped.
- A connection must say hello within 10 s and is dropped after 30 s of
  silence (consoles ping every 5 s). A dropped connection gets 5 s to take
  its last bytes, then it is closed anyway.
- 8 players a room, 20 rooms in the public list (newest first). Private rooms
  are only reachable by code.

## Protocol

Each frame is `[u16 little-endian length][u8 type][fields]`; see
`source/core/relay.hpp` for the types and `source/core/relay.cpp` for the
encoding. Strings are a length byte followed by UTF-8. The protocol has its
own version (`kRelayVersion`) in the hello, separate from the game packet
version.

## Deploying (not done)

Nothing has been deployed. Putting it on a server needs the owner's ok and:

1. **A free TCP port** next to whatever already runs there. 27461 is only the
   default; any free port works through `--port`. Only TCP is used.
2. **The firewall** opened for that port, TCP inbound (for example
   `ufw allow 27461/tcp`), and the hosting provider's firewall if it has one.
3. **A copy of the binary** built on (or for) the server, for example in
   `/opt/3su-relay/3su-relay`.
4. **A service** so it restarts with the machine, run as an unprivileged user:

   ```ini
   # /etc/systemd/system/3su-relay.service
   [Unit]
   Description=3su relay
   After=network-online.target
   Wants=network-online.target

   [Service]
   ExecStart=/opt/3su-relay/3su-relay --port 27461
   DynamicUser=yes
   Restart=on-failure
   NoNewPrivileges=yes
   ProtectSystem=strict
   ProtectHome=yes
   PrivateTmp=yes
   MemoryMax=128M

   [Install]
   WantedBy=multi-user.target
   ```

   then `systemctl daemon-reload && systemctl enable --now 3su-relay`.
5. **The address** (a host name or IP and the port) given to friends for their
   consoles. A port above 1024 needs no root.

It uses a few MB of memory and very little CPU: it only forwards small
packets about four times a second per player during a round.
