# Talking to the K4 (2026-11-30)

The firmware supports two transports. `k4link.c` chooses one from the port number.

## Port 9200: plain CAT (the default)
- Raw `;`-terminated CAT text over TCP. There is no login and no framing.
- After connecting, the firmware sends `K41;` (K4 command dialect), `AI4;` (immediate reports of
  changes made by other clients or the front panel) and `ID;`. It then sends seed queries and enables
  auto-reports (`SMH1;` for the S-meter, `TM1;` for the TX meters).
- Keepalive: `ID;` every second. The reply is used to measure round-trip time.
- Measured on the user's network, with the CTR2 at -82 dBm: **7-15 ms round-trip**.

## Port 9205: K4 remote server, unencrypted
- Login: send the lowercase hex SHA-384 of the server password, raw and unframed, immediately after
  the TCP connect. The first framed packet back means the login succeeded. A wrong password shows up
  as the radio closing the socket.
- Everything after that is framed: `FE FD FC FB | u32 BE length | payload | FB FC FD FE`. `payload[0]`
  is the type: 0 = CAT (ASCII starts at offset 3, and outbound CAT is `00 00 00 <text>`), 1 = audio
  (Opus), 2 = panadapter, 3 = mini-pan.
- Init: `RDY;` (full state dump), `K41;`, `ER1;`. Keepalive: `PING;` every second, answered with
  `PONG`. The radio drops a client that is silent for about 10 s.
- The radio streams audio (about 25 frames/s) and panadapter data (**about 130 frames/s**) to every
  client. No command was found to turn these off.
- Measured on the same network: **400-670 ms round-trip**, with visible tuning lag. That's why 9200
  is the default.
- It's still the only route to panadapter data, if a spectrum view is wanted later.

Neither port is encrypted (9205 only hashes the password). Keep both on the LAN, and use a VPN for
remote operation. Port 9204 (TLS-PSK) is not implemented.

References: K4remote (github.com/dc0sk/K4remote) docs/references/external-references.md; VFO-Knob
docs/k4.md (github.com/Guru-RF/VFO-Knob, PR 22); QK4 resources/k4_cat_commands.json.
