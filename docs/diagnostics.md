# Diagnostics and error reports

Éter writes a daily error log (`logs/eter-YYYY-MM-DD.txt`; *Help → Error log folder…*). Since 0.111.0 it also
records measurements that help to find the cause of freezes, stutters and slowdowns. Settings: *Settings →
Diagnostics*.

## What is recorded

| Category | Since before | New in 0.111.0 |
|---|---|---|
| **Interface** (`Felület`) | Qt warnings (drawing, windows) | A watchdog on the main thread. If the interface does not respond for longer than the threshold (default 1 s), the log gets how long it was stuck and the **call stack of the main thread** at that moment. After a long freeze (default 15 s) an entry is written at once – so it is there even if the program is then ended in Task Manager – and on Windows a **memory dump** (`logs/dumps/*.dmp`) is saved. |
| **SQL** | SQL errors | Slow queries with their time and the beginning of the statement (default: over 300 ms, on the main thread over 100 ms – the interface waits meanwhile), lock wait timeouts (another connection holds the rows), deadlocks, connection loss during a query. |
| **Playback** (`Lejátszás`) | Decoding errors, missing files, silence | Audio stutter, summed up per minute: not enough audio data (reading or decoding could not keep up) and late output cycles (the system did not call the audio output in time). The output device stopping, being rerouted or interrupted. In automatic mode: an item starting late (default over 1 s after its planned time) and a fixed-time item starting far from its time (default over 10 s). |
| **Memory** (`Memória`) | – | Every minute: memory, threads, open files / handles, CPU. A warning if memory use is high (default 1.5 GB), has been growing steadily for hours (default more than 100 MB per hour for two hours), or if free disk space is below 1 GB. |
| **Network** (`Hálózat`) | Website, stream, remote control, update errors | Slow website responses (default over 3 s). |

**Levels.** *Default*: only events above the thresholds. *Detailed*: the memory measurements and an SQL summary
(number of queries, time spent on the main thread) every minute as well – for troubleshooting, for a few days.

The measurements are cheap: the watchdog wakes ten times a second, the memory sample runs once a minute, and the audio
thread only increments counters.

**Retention.** Logs are kept for 30 days and at most 200 MB together (both can be set); the oldest go first. Of the
memory dumps the last five are kept.

## Error report

*Help → Create error report…* (or *Settings → Diagnostics*) saves a `.zip`:

- the logs of the chosen period (today … last 30 days),
- a summary: Éter version, operating system, CPU cores, memory, displays, audio system and outputs, database mode
  (local SQLite size, or server version and change tracking), library size,
- the settings **without passwords, keys and addresses** (the server and website addresses are also masked in the
  logs),
- crash notes, and optionally the memory dumps (large, but they show the cause of a freeze most precisely).

Éter does not send anything by itself; attach the file to a GitHub issue. *Contents* lists the files before saving.

## Reading a freeze entry

```
FIGYELMEZTETÉS [Felület] A felület 23,4 mp-ig nem válaszolt. A fő szál ekkor:
  #00 mysql_stmt_fetch (libmariadb.so.3)
  #01 Database::items() (eter)
  #02 WebSync::buildCatalog() (eter)
  …
```

The first lines show what the main thread was doing. On Windows the frames are shown as `module+offset` (for example
`eter.exe+0x3247da`); together with the memory dump and the matching release they can be resolved to function names.

## Platforms

- **Windows:** the call stack is read by suspending the main thread for a moment; memory dumps use `dbghelp.dll`
  (part of Windows).
- **Linux, macOS:** the call stack is read with a signal (`SIGUSR2`) sent to the main thread; no memory dump.
