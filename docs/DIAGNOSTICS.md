# Log and crash files

Glancelot keeps a small log of warnings and, when it crashes, a small crash file. Both stay on your computer. Glancelot never sends them anywhere. You can read them, delete them at any time, or attach them to a bug report yourself.

## Where they are

In the folder `diagnostics` inside the settings folder:

| System | Folder |
| --- | --- |
| Windows | `%LOCALAPPDATA%\Glancelot\Glancelot\diagnostics` |
| Linux | `~/.config/Glancelot/Glancelot/diagnostics` |
| `GLANCELOT_CONFIG_DIR` is set | `diagnostics` inside that folder |

The folder appears with the first warning or crash. A session without either writes nothing.

In safe mode the settings folder is a temporary one, so your own folder stays untouched. It is deleted when Glancelot closes normally, with the log in it. After a crash in safe mode it stays: look for `Glancelot-safe-…` in the system's temporary folder.

| File | Limit |
| --- | --- |
| `glancelot.log`, `glancelot.1.log`, `glancelot.2.log` | 1 MiB each, the oldest is replaced |
| `app-crash-1` to `app-crash-5` | 2 MiB each, the oldest is replaced |
| `decoder-crash-1` to `decoder-crash-3` | 2 MiB each, the oldest is replaced |
| `glancelot.log.lock` | empty; it lets several windows share the log |

Crash files end in `.dmp` on Windows and `.txt` on Linux. All of it together stays within 19 MiB.

If the folder can't be written, because the disk is full or the folder is read-only, Glancelot carries on without a log.

## What the log holds

One line per message, with the time in UTC, the program (`app`, or `decoder` for the separate process that opens photos), its process number, the level (`W` warning, `E` error, `F` crash, `I` information, `D` detail), the category and the text:

```
2026-12-22T15:04:05.123Z app 4120 W glancelot.folders: Cannot list <path>
```

It takes the messages of Glancelot, of Qt and of the interface files. The first line of each process that writes anything gives the version of Glancelot, Qt and the operating system.

Only warnings and worse are written. For more detail, start Glancelot with the environment variable `QT_LOGGING_RULES` set, for example to `glancelot.*=true`. The console then shows the same extra messages.

### Names and folders

- A path becomes `<path>`, or `<path .jpg>` when it ends in a known photo extension. Drive, network, home and `file:` paths, thumbnail addresses and web addresses all count.
- A photo name without a folder is replaced too.
- When it isn't clear where a path or name starts or ends, the text around it goes as well. A line can lose part of its message that way.
- Files of Glancelot itself keep their place, as `<app>/…` or `qrc:/…`.
- A relative folder without a photo name (`Trips/Paris`) can't be told from ordinary text and is not replaced.

The log must not hold photo content or metadata values, such as a location, title or camera. No filter can recognise those, so this is a rule for the code: don't log them. Pass a path through `glancelot::diagnostics::forLog()`.

## What a crash file holds

**Windows: a minidump of the small kind.** It holds the type of crash and its place in the code, and, for every thread, the addresses in its registers and on its stack. It also lists the loaded program files with their versions, and the Windows version and processor type.

It does not hold the program's memory, so no photos, names or settings. A stack or a register can hold pieces of those, so before the file is written Glancelot leaves out every value there that isn't an address in a program file or on that thread's stack. In the registers it also keeps numbers below 65,536. The list of program files has names without their folders, except that each file also names the symbol file it was built with. For Qt and Windows files that can be a folder on the computer that built them, never one of yours.

**Linux: a text file.** It holds the signal, the place in the code, the addresses on the crashed thread's stack that point into code, and the names of the loaded program files without their folders. The address that caused the crash is written only when it is a small number or in a program file. Otherwise the file says just whether it was on the stack.

The operating system may keep its own record of the crash, as it does for any program: Windows Error Reporting, or a core file on Linux. Glancelot doesn't change that. Such a record can hold the whole memory, with photos, and what happens to it is decided in the system's settings.

### When there is none

- Windows ends a program at once for some faults, such as a damaged heap. Only Windows records those.
- On Linux, a stack overflow outside the main thread.
- Writing it is limited to 5 seconds.
- A decoder that is stopped while it writes, because you moved on to another photo, leaves nothing on Windows.

## For developers

- Categories are declared in `src/app/diagnostics.hpp`: `glancelot.viewer`, `.decoder`, `.thumbnails`, `.folders`, `.files`, `.metadata`, `.settings` and `.render`. Use `qCWarning(lcFolders) << …`, and link `glancelot_diagnostics` to the target.
- Logging from the GUI or render thread is cheap: the message goes into a queue of at most 1,000, and one thread, started by the first message, filters and writes it. When the queue is full, messages are counted and left out.
- The app passes the folder and its version to the decoder in `GLANCELOT_DIAGNOSTICS_DIR` and `GLANCELOT_DIAGNOSTICS_VERSION`. A decoder that no app started writes nothing.
- To read a `.dmp` file, open it in Visual Studio or WinDbg with the program files and symbols of the same build. Release builds don't keep symbols today, so it gives the program file and the offset in it, not function names. For the Linux file, use `addr2line -e <file> <offset>`.
- `GLANCELOT_TEST_CRASH` is for the tests only. `app:access` or `decoder:access` crashes that program at the start; the other kinds are `abort`, `fatal`, `throw` and `overflow`.
