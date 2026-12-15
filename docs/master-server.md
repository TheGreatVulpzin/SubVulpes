# Master server

The game can send a short "I am alive" packet to a server list about every 17 seconds. The list of Cryptic Sea is gone, so the server keeps this off.

The setting is `master_server` in `user/server.ini`:

| Value | What the server does |
|---|---|
| missing, `off` or `0` | No lookup and no packet. This is the default. |
| `cryptic` | Asks the Cryptic Sea site for the address, as the old game did. Writes a warning when the site does not answer. |
| `1.2.3.4` or `1.2.3.4:27590` | Sends the packet to this address. The port is 27590 when you write none. |

The `cryptic` value connects at start, and the log warns when the site does not answer. An address gets a UDP packet with no answer, so the server cannot tell if it arrived.

Any other text gives the warning `Error connecting to the Master Server (...)` and the list stays off.
With `cryptic` the log shows `Connecting to the Master Server (...)` at start, then `Connected to the Master Server (...). Server may be public now.` or the error line.
With an address the log shows `Sending to the Master Server (...). Server may be public now.`

The launcher writes this setting: Settings, Server List and Log, "Master Server". A wrong text is saved as `off`.
