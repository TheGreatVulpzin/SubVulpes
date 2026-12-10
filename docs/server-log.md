# Server log

How the server writes its log, and how the launcher reads it.

## Line format

A server run writes each line as `[12:34:56] [INFO]: text`. The time is local. The level is `INFO`, `WARN` or `ERROR`.
The code chooses the level with `sv_log`, `sv_warn` or `sv_error`. The launcher reads the level from the tag.
No program guesses a level from the words of a line.

A line with a tab character is a data line for a program (`PLUGIN`, `MANIFEST`, `SHA256`, `MOD`, `INVALID`). It stays plain.
The commands of the command line (`--plugins-check` and the others) also print plain lines, with no time and no level.

## Message style

- Write `Can't`, not `Cannot`. Write enabled and disabled.
- No period at the end of a line.
- A failure reads `Can't <do x>. <reason>`. A line may also read `<error>. <what the server does>`.
- A line does not advise the user. It says what happened.
- A message of the plugin system starts with `[Plugins]`. A message of a mod file starts with `[svmod]`.
  A message that a plugin writes starts with the id of the plugin: `[sv.ai] text`.
- `[OverRosa]` marks only a failure of the OverRosa host (the module, the TCP port, the HTTP thread, the folder watcher).

## Files

| File | Use |
|---|---|
| `logs/latest.log` | The log of the run. `SV_LOG=<file>` chooses another file. The launcher does this. |
| `logs/latest-YYYY-MM-DD-N.log.gz` | An old log. The next start renames the old file, and a thread packs it. |
| `SV_STATUS=<file>` | The status file. It is JSON, and the server writes it about once each second. |

The server keeps up to 1000 old logs and deletes the oldest ones. Packing needs miniz:
run `tools/log/fetch_miniz.ps1` once. Without miniz the server builds and runs, and an old log is renamed but not packed.

## Status file

The server writes a temporary file and renames it, so a reader never sees half a file.

| Field | Meaning |
|---|---|
| `state` | `starting`, `running`, `stopping`, `stopped` or `crashed` |
| `version`, `pid`, `port` | The server |
| `ticks_per_second`, `players`, `bots`, `max_players` | The numbers of the last second |
| `behind_ms` | The time that the server lost in the slow seconds that it did not recover yet |
| `uptime_s` | Seconds since the start |
| `updated` | The time of the last write, in milliseconds since 1970 |

The launcher reads this file. A file whose `updated` value stops moving means that the main loop is stuck.

## Slow server warning

The loop aims at 62.5 ticks per second. A second below 50 adds the lost part of that second to a sum. A second at 58 or more clears the sum.
When the sum reaches 2 seconds, the server writes `The server is N s behind` at the `WARN` level.
It writes this at most once every 30 seconds.

## Start banner

The server shows a fox, the name and the version, and one short message at each start.
A console gets it with colors. The log file and the launcher get the plain text.
The messages are in `src/standalone/banner_messages.inc`. One function (`pick_message`) chooses a message, so a network source can replace it later.

## Game events

The server writes what the players do. A bot gives no line. A name or a text from a client shows each control character as `?`.

| Line | Level |
|---|---|
| `Alex is joining from 1.2.3.4 as a vanilla client` (or `as an OverRosa client`) | INFO |
| `Alex left the game` | INFO |
| `<Alex> hello` (local), `[Phone] <Alex> hello`, `[Dead] <Alex> hello` | INFO |
| `Alex died`, `Alex was killed by Bia` | INFO |
| `Round 3 started`, `Round 3 ended` | INFO |
| `Alex issued command: /kick Bob` | INFO |
| `Alex logged in as an admin` | INFO |
| `Alex failed an admin login` | WARN |
| `Bob was kicked` | INFO |

A command of a plugin shows only its name, because its arguments can hold a secret. The command `/admin` never shows its argument,
because that is the password. A player that a ban or a plugin dropped at once gives no `left the game` line.

## Launcher

The launcher reads `status.json` once a second. The numbers and the status bar change each second. The graph shows the last 5 minutes,
one value for each second, and moves left as time goes on.

The funnel icon of the log (with the copy and save icons) opens the filter menu. It has the levels (all, info, warnings, errors)
and the groups of lines to hide: Chat, Joins and leaves, Deaths, Rounds, Commands and Plugins. A dot on the icon shows that a filter is on.
The menu also has "Hide IP addresses", on by default. It only changes what the launcher shows (`177.23.45.67` looks like `177.23.x.x`):
the log file and the copy in memory keep the real address. The choice is saved in `log_hide_ip`.
The launcher knows the group from the form of the line. A chat line always starts with `<name>`, so a player cannot write a line of another group.
The choice is saved in `log_hidden` of the launcher settings.

The line `Server status: ...` of each minute is off by default. Set `SV_STATUS_LINE=1` (or `status_line=1` in the launcher settings) to turn it on.
The launcher has this switch in Settings, Server List and Log, as "Status Line in the Log". The same section has "Master Server" (see `docs/master-server.md`).
