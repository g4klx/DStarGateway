# DTG D-Star TalkGroup link, protocol version 1

**Status:** draft for review
**Designed by:** Giacomo IU7MNA, HamThings network
**Scope:** a network link type for DStarGateway, alongside DExtra, DCS and DPlus, that connects a
repeater or hotspot module to a talk-group network server with password authentication.
**Openness:** DTG was designed for the HamThings network, but it is an open protocol: nothing in
it is specific to HamThings, and any talk-group network may run a DTG server and let gateways link
to it.


## 1. Purpose and scope

DStarGateway can link each of its repeater modules to a reflector (DExtra, DCS, DPlus). None of
these link types authenticates the station: a server only sees a source address and a callsign
that anybody can type. Networks that want to know who is really transmitting have had to add
their own software on every hotspot.

DTG adds one more link type to DStarGateway. While a module is linked to a DTG network:

- the module logs in with a password, using a challenge–response exchange;
- the server receives the complete D-Star header, including the original YOUR call and flags,
  so that it can route the transmission itself (for example to a talk group or a station);
- voice and slow data travel unchanged in both directions;
- the server can send short status texts to the repeater display.

DTG is meant for **repeaters and hotspots served by DStarGateway**: homebrew repeaters and
hotspots (MMDVM-Host, DStarRepeater, via DSRP) and Icom repeaters (RP2C controller). It is not
a client protocol for applications.

**Why DTG.** D-Star was born with a powerful idea: the YOUR field of the header tells the network
where the call should go, and the network routes it (Icom G2, RP2C). Over the years that idea was
set aside in favour of reflectors, with their rooms and modules, and D-Star ended up as an island,
separate from DMR and C4FM.

DTG brings that original idea back. There are no reflectors, no rooms and no modules to choose: the
user puts a talk group number in YOUR and transmits, exactly as a DMR or C4FM user selects a talk
group.

**Even within D-Star alone, this changes everything.** Today, to reach someone you must move your
repeater to their reflector and module, and you take every listener of that repeater with you. With
DTG the repeater never moves: each transmission carries its own destination. One user can call a
talk group, the next can call another, and any station can talk with any other, whichever server of
the network its repeater is linked to. Nobody has to relink anything, and nobody else is dragged
along.

**And beyond D-Star:** on the same talk group, D-Star stations talk with DMR, C4FM and the other
modes of the network in one conversation. For the first time, D-Star users are not confined to
D-Star.

Behind this, the network knows who is transmitting (password login), keeps static talk groups per
repeater, and reaches stations behind NAT, which a reflector link cannot do.

All of this costs the gateway very little: one more link type next to DExtra, DCS and DPlus, with
the header passed through unchanged. With it, every existing D-Star repeater (MMDVM or Icom) can
join this new way of working, with no new hardware and no extra software on the hotspot. DTG is
meant to give D-Star new momentum and new life.

The HamThings masters were designed from the start to work this way, but there is nothing
exclusive about it: any network can adopt this new way of using D-Star by running a DTG server.

A DTG network is **not a reflector**. It is declared in the gateway configuration (section 10),
not in the reflector host files, and the remote module letter has no meaning.

## 2. Terms

| Term | Meaning |
|---|---|
| gateway | DStarGateway, the DTG client |
| server | the network side that accepts DTG connections |
| module | one repeater module of the gateway (A, B, C, D) |
| module callsign | the repeater callsign padded with spaces to 7 characters, followed by the module letter, 8 bytes in total (e.g. `N0CALL B`) |
| network name | the name of a DTG network in the gateway configuration, up to 7 characters |

## 3. Transport

- UDP. Default server port **30071**. Every network can use another port (section 10).
- **One connection per module.** Each module linked to a DTG network has its own login, its own
  keepalive and its own source port. The gateway may use any local port; nothing has to be opened
  on the gateway's router.
- The server identifies a connection by the **source IP address and port** it was authenticated
  from. This works behind carrier-grade NAT.
- All multi-byte integers are big-endian (network byte order).

## 4. Packet format

Every packet starts with a 12-byte common header:

| Offset | Size | Field |
|---|---|---|
| 0 | 3 | magic `DTG` (0x44 0x54 0x47) |
| 3 | 1 | packet type |
| 4 | 8 | module callsign |

The module callsign is present in every packet, so that every packet can be attributed to a
module in logs and captures without any state.

### 4.1 Packet types

| Type | Name | Direction | Payload after the common header | Total size |
|---|---|---|---|---|
| `0x01` | CONNECT | gateway → server | protocol version (1) + software name (16, space padded) | 29 |
| `0x02` | CHALLENGE | server → gateway | nonce (16 random bytes) | 28 |
| `0x03` | AUTH | gateway → server | HMAC (32), see section 5 | 44 |
| `0x04` | ACK | server → gateway |  | 12 |
| `0x05` | NAK | server → gateway | reason (1) | 13 |
| `0x06` | POLL | both |  | 12 |
| `0x07` | DISCONNECT | both |  | 12 |
| `0x08` | DISCONNECT ACK | both |  | 12 |
| `0x09` | INFO | gateway → server | station data, see section 4.4 | 244 |
| `0x10` | VOICE | both | stream id (2) + sequence (1) + D-Star header (41) + voice frame (12) | 68 |
| `0x20` | TEXT | server → gateway | text (20, space padded) | 32 |
| `0x30` | reserved |  | reserved for high-speed data (DD) in a future version |  |

Unknown packet types are ignored by both sides.

### 4.2 NAK reasons

| Value | Meaning | Gateway behaviour |
|---|---|---|
| `0x01` | module callsign not registered on this server | link refused, no automatic retry |
| `0x02` | wrong password | link refused, no automatic retry |
| `0x03` | not logged in (session unknown or expired, server restarted) | log in again at once |
| `0x04` | protocol version not supported | link refused, no automatic retry |
| `0x05` | server full or in maintenance | retry with back-off |

### 4.3 VOICE packet

| Offset | Size | Field |
|---|---|---|
| 12 | 2 | stream id |
| 14 | 1 | sequence number 0–20; bit 6 (0x40) set on the last frame of the transmission |
| 15 | 41 | D-Star header: flag 1, flag 2, flag 3 (3), RPT2 (8), RPT1 (8), YOUR (8), MY (8), MY suffix (4), CRC (2) |
| 56 | 12 | voice frame: AMBE (9) + slow data (3) |

The header field order and the CRC are those of the D-Star radio header. The sender fills the
CRC as defined by the D-Star standard; the receiver may ignore it.

### 4.4 INFO packet

The station data the gateway already publishes elsewhere, with the same content: its version and
the QTH, QRG and watchdog of the module as sent to ircDDB, and the station type as sent in the DCS
login. The watchdog text is the poll text of the repeater: `mmdvm-<version>` from MMDVM-Host,
`icom_rp2c` for an Icom repeater. All fields are ASCII, padded with spaces; numbers always use a dot
as the decimal separator.

| Offset | Size | Field | Example | Where the gateway already sends it |
|---|---|---|---|---|
| 12 | 12 | station type | `HOTSPOT`, `REPEATER`, `DONGLE` | DCS login |
| 24 | 32 | gateway version | `linux_DStarGateway-20260323` | ircDDB login |
| 56 | 32 | watchdog text | `mmdvm-20261207`, `icom_rp2c` | ircDDB watchdog |
| 88 | 11 | TX frequency, MHz | `00434.48750` | ircDDB QRG |
| 99 | 10 | duplex shift, MHz | `-001.60000` | ircDDB QRG |
| 109 | 6 | range, km | `020.00` | ircDDB QRG (in miles there) |
| 115 | 6 | antenna height above ground, m | `0015.0` | ircDDB QRG |
| 121 | 9 | latitude, degrees | `+41.12340` | ircDDB QTH |
| 130 | 10 | longitude, degrees | `+016.56780` | ircDDB QTH |
| 140 | 20 | description 1 | | ircDDB QTH |
| 160 | 20 | description 2 | | ircDDB QTH |
| 180 | 64 | URL | | ircDDB QTH |

The gateway sends INFO right after the ACK and again whenever the content changes (the watchdog
text, for instance, is only known after the first poll from the repeater). The server keeps the
last one received for the session; it never answers INFO. A server that does not use these data
ignores the packet.

## 5. Authentication

```
HMAC-SHA256( key = password,
             message = nonce (16) || module callsign (8) || "DTG1" )
```

- The password is the one registered for the station on the server. It never travels on the
  network in any form other than the HMAC above.
- The nonce is generated by the server with a cryptographically secure random generator, for
  every CONNECT, and is valid for **one** AUTH only. After a wrong AUTH the gateway must start
  again with a new CONNECT.
- Including the module callsign and the protocol tag binds the answer to that station and to
  this protocol.
- HMAC-SHA256 only needs SHA-256. The gateway uses the SHA-256 code of DMRGateway
  (BaseCommon/SHA256.cpp); no new library is required.

## 6. Connection life cycle

### 6.1 Gateway

1. Send **CONNECT**. Without an answer, repeat with back-off: 1, 2, 4 … up to 60 seconds.
2. On **CHALLENGE**, send **AUTH** computed with the nonce just received.
3. On **ACK**, the module is linked. Status "linked to <network name>" (section 9).
4. On **NAK** `0x01`, `0x02` or `0x04`: link refused, no automatic retry, status text with the
   reason. On `0x03`: go back to step 1 at once. On `0x05`: retry with back-off.
5. While linked, send **POLL** every **5 seconds**, and **INFO** after the ACK and whenever the
   station data change (section 4.4).
6. If nothing is received from the server for **30 seconds**, the link is lost: go back to
   step 1 (with a new nonce).
7. To unlink (user command, link to a reflector, shutdown), send **DISCONNECT** and wait for
   **DISCONNECT ACK**, repeating DISCONNECT up to 3 times at 1-second intervals.

### 6.2 Server

1. On **CONNECT**, create a pending session for the source IP and port, generate a new nonce and
   answer **CHALLENGE**. A CONNECT whose protocol version is not supported gets NAK `0x04`.
2. On **AUTH**, compute the expected HMAC with the password registered for the module callsign
   and compare in constant time. Match: the source IP and port are authenticated for that
   module, answer **ACK**. No match: answer NAK `0x02` and discard the pending session.
   Unknown callsign: NAK `0x01`.
3. Answer every **POLL** from an authenticated session with a POLL.
4. A session expires after **30 seconds** without packets.
5. If the same module callsign authenticates from another IP or port, the older session is
   closed: the latest one wins (router restart, new public address).
6. The server may send **DISCONNECT** at any time (for example when the station is disabled);
   the gateway answers DISCONNECT ACK and shows "not linked".

### 6.3 Server protections

- After **5 wrong AUTH** for the same module callsign within 10 minutes, the server ignores that
  callsign for 15 minutes.
- VOICE or POLL from a source that is not authenticated gets NAK `0x03` at most once per second
  per source, then silence.
- At most one CONNECT per second per source is processed; the others are ignored.

## 7. Header, YOUR call and flags

### 7.1 Gateway to server

While a module is linked to a DTG network, the gateway handles **only its own native commands**
in the YOUR field of an RF header:

| YOUR | Handled by |
|---|---|
| `XXXXXXML` (link to a reflector, e.g. `XLX123BL`) | gateway, as today; the module leaves the DTG network |
| `<network name>L` (link to a DTG network) | gateway |
| `       U` (unlink) | gateway; the module leaves the DTG network |
| `       E`, `       I`, `       V` (echo, information, version) | gateway, as today |
| **anything else** (`CQCQCQ`, numbers, callsigns, IDs) | **server**, forwarded unchanged |

For that module, G2 callsign routing is not used: every YOUR value that is not a native command
goes to the server, which decides what it means.

The header is forwarded **unchanged**: YOUR is not replaced with CQCQCQ and the three flags are
not cleared. The gateway keeps its native handling of headers whose flag 1 carries a control code
(for example the busy reply), as today.

### 7.2 Server to gateway

The server sets YOUR, MY, the MY suffix and the flags of the streams it sends. The gateway does
not rewrite YOUR or the flags; it sets RPT1/RPT2 for its own repeater, as it does for every
incoming stream. The server does not send repeater control codes in flag 1.

## 8. Voice and slow data

- The complete header is carried in **every** VOICE packet. A lost first packet does not lose the
  transmission, and a station joining late gets the header at once.
- Voice frames are carried **unchanged**: 9 bytes of AMBE and 3 bytes of slow data, in both
  directions. GPS/D-PRS, the 20-character message and any other slow data pass through without
  being decoded or rebuilt by the protocol.
- The server may put its own slow data (position, text message) into the frames it sends.
- The last frame has bit 6 of the sequence number set. Without it, the receiver ends the stream
  after **2 seconds** without frames.
- **One stream at a time per module.** If the repeater is receiving a stream from the server and a
  radio transmits locally, local RF wins, as for every other link type. The server must not send
  overlapping streams to the same module.
- Stream ids: the gateway uses the id of the RF stream; the server generates a new id for every
  stream it sends.

## 9. Status and text

- Two link states are added to the gateway: "linking to a DTG network" and "linked to a DTG
  network". They are appended after the existing states so that the numeric values already sent
  to repeaters do not change. Display text, the information announcement and the APRS status work
  as for reflectors, using the network name ("Linked to <network name>").
- A refused login shows "not linked" plus the reason (wrong password, callsign not registered).
- **TEXT** from the server is passed to the repeater as a temporary text (20 characters), for
  example to show the selected talk group. Repeaters that ignore text messages (Icom) simply do
  not show it.

## 10. Gateway configuration

```ini
[DTG 1]
Enabled=1
Name=NETNAME
Address=dtg.example.net
Port=30071
Password=password-for-this-network

[DTG 2]
Enabled=0
Name=OTHERNT
Address=dtg.other.example
Port=30071
Password=another-password
```

- Up to **4** DTG networks per gateway, each with its own name, address, port and password.
- Names must be unique, up to 7 characters; they are used in the link command
  (`<network name>L`) and on the display.

Per repeater module:

```ini
[Repeater 1]
...
DTG=1
```

- `DTG=n` links the module to DTG network `n` at start-up. `DTG=0` or missing: no DTG link at
  start-up. The existing reconnect setting applies as for reflectors.
- At any time a module is linked to **one** destination: a DTG network or a reflector.

## 11. Security considerations

- The password never travels on the network; only an HMAC bound to a fresh nonce, the module
  callsign and the protocol does.
- A captured exchange cannot be replayed, but it can be used for an offline guessing attack, as
  with any challenge–response scheme. Servers should require passwords of at least 8 characters.
- Servers should erase the plaintext password from memory as soon as the comparison is done.
- Voice is not encrypted, as in every amateur radio mode. The goal is to stop impersonation and
  traffic injection.
- The server is not authenticated to the gateway. A rogue server learns no password, only HMACs.
  Server authentication (for example over TLS) is left to a future version.

## 12. Versioning

CONNECT carries the protocol version (this document: **1**). A server that does not support the
version answers NAK `0x04`. New packet types may be added in later versions; unknown types are
ignored.

## 13. Reference implementations

- **Server:** the HamThings network master.
- **Gateway:** a DStarGateway branch implementing DTG, to be offered for inclusion upstream.

Both will be published together with this document.
