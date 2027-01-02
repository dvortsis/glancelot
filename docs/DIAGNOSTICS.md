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

The command **Open diagnostics folder** (in Settings, under Controls) opens it, or says that nothing has been recorded. The Docker version has no file manager, so there the command names the folder instead: `/config/diagnostics`, which is in the volume or folder that you mounted at `/config`.

In safe mode the settings folder is a temporary one, so your own folder stays untouched. It is deleted when Glancelot closes normally, with the log in it. After a crash in safe mode it stays: look for `Glancelot-safe-…` in the system's temporary folder.

| File | Limit |
| --- | --- |
| `glancelot.log`, `glancelot.1.log` | 1 MiB each, the oldest is replaced |
| `decoder.log`, `decoder.1.log` | 512 KiB each, the oldest is replaced |
| `app-crash-1` to `app-crash-5` | 2 MiB each, the oldest is replaced |
| `decoder-crash-1` to `decoder-crash-3` | 2 MiB each, the oldest is replaced |
| `glancelot.log.lock`, `decoder.log.lock` | empty; they let several windows share a log |

Crash files end in `.dmp` on Windows and `.txt` on Linux. All of it together stays within 19 MiB. While a crash file is written its name ends in `.tmp`. It takes the place of the oldest one only when it is complete. If the process is stopped before that, the unfinished file can stay, on top of those 19 MiB. The next crash of the same program removes it, on Linux once it is a minute old.

If the folder can't be written, because the disk is full or the folder is read-only, Glancelot carries on without a log.

## What the log holds

`glancelot.log` is for the app and `decoder.log` for the separate process that opens photos, so neither can push out the other's lines. One line per message, with the time in UTC, the program (`app`, or `decoder`), its process number, the level (`W` warning, `E` error, `F` crash, `I` information, `D` detail), the category and the text:

```
2026-12-22T15:04:05.123Z app 4120 W glancelot.folders: Cannot list <path>: access denied
```

It takes the messages of Glancelot, of Qt and of the interface files. The first line of each process that writes anything gives the version of Glancelot, Qt and the operating system.

A process writes at most 100 warnings at once and 10 a second after that. The same warning again within 10 seconds is not written. Of the warnings over the limit, the newest 50 are kept in memory. They are written when the flood is over, when Glancelot closes, and before a crash, so the last lines are there when they matter. A line such as `49 lines left out` gives the number of those that are missing. They keep their own time and can stand after a later error. Errors and the text of a crash have no such limit. Only when the disk can't keep up, and 2 million characters are waiting, do errors count as warnings here.

Only warnings and worse are written. For more detail, start Glancelot with the environment variable `QT_LOGGING_RULES` set, for example to `glancelot.*=true`. The log then takes the details of Glancelot's own categories. Details from Qt can hold names that no rule recognises, such as the title of the window with the folder in it. They only go to the console, whatever the variable says.

### Names and folders

In doubt, Glancelot removes too much. Nothing that could be a name is kept, even when part of the message is lost with it:

- The text ends at the first path, web address or thumbnail address in it: `Cannot open C:/Users/Ann/a.jpg: denied` becomes `Cannot open [rest removed]`.
- When it isn't clear where the name starts, the whole text goes, and the line says `[text removed]`. That is so for a file name without a folder, a relative path, a colon in the middle of a name (`plan B:final`), an address of an unknown kind and percent-encoded text. On Linux it is also so for `\` and for a drive such as `C:`, because a name can hold them there. Time, program, level and category stay.
- A file name is anything with a dot and an extension that has a letter in it, so every photo format counts, and other files too.
- The check covers the whole message, line breaks included, before a long one is cut at 1,000 characters.
- Only files built into Glancelot keep their place, such as `qrc:/qt/qml/Glancelot/ui/Main.qml:12:5`. An address with `..` in it doesn't count as one.

A name without an extension and without a folder (`Paris`) can't be told from ordinary text and is not removed. Nor is the part before the space when a relative folder name ends in a space (`Paris /x`).

The log must not hold photo content or metadata values, such as a location, title or camera. No filter can recognise those, so this is a rule for the code: don't log them. Pass a path through `glancelot::diagnostics::forLog()`.

## What a crash file holds

**Windows: a minidump of the small kind.** It holds the type of crash and its place in the code, and, for every thread, the addresses in its registers and on its stack. It also lists the loaded program files with their versions, and the Windows version and processor type.

It does not hold the program's memory, so no photos, names or settings. A stack or a register can hold pieces of those, so before the file is written Glancelot leaves out every value there that isn't an address in a program file or on that thread's stack. In the registers and the details of the crash it also keeps numbers below 65,536. The address of the crash itself is kept only when it is in a program file. The list of program files has names without their folders, except that each file also names the symbol file it was built with. For Qt and Windows files that can be a folder on the computer that built them, never one of yours.

**Linux: a text file.** It holds the signal, the place in the code, the addresses on the crashed thread's stack that point into code, and the names of the loaded program files without their folders. The address that caused the crash is written only when it is a small number or in a program file. Otherwise the file says just whether it was on the stack.

The operating system may keep its own record of the crash, as it does for any program: Windows Error Reporting, or a core file on Linux. Glancelot doesn't change that. Such a record can hold the whole memory, with photos, and what happens to it is decided in the system's settings.

### When there is none

- Windows ends a program at once for some faults, such as a damaged heap or, since the release build uses Control Flow Guard, a call through a damaged function pointer. Only Windows records those.
- On Linux, a stack overflow outside the main thread.
- Writing it is limited to 5 seconds. A crash inside the system's memory or library functions can block it that long. Then there is no file, and the app ends as it would have.
- A decoder that is stopped while it writes, because you moved on to another photo, leaves nothing on Windows.

## For developers

- Categories are declared in `src/app/diagnostics.hpp`: `glancelot.viewer`, `.decoder`, `.thumbnails`, `.folders`, `.files`, `.metadata`, `.settings` and `.render`. Use `qCWarning(lcFolders) << …`, and link `glancelot_diagnostics` to the target.
- Logging from the GUI or render thread is cheap: the message goes into a queue of at most 1,000, and one thread, started by the first message, filters and writes it.
- Pass a path through `forLog()`, which gives `<path>` or `<path jpg>`. The rest of the message then stays readable.
- The app passes the folder and its version to the decoder in `GLANCELOT_DIAGNOSTICS_DIR` and `GLANCELOT_DIAGNOSTICS_VERSION`. A decoder that no app started writes nothing.
- To read a `.dmp` file, open it in Visual Studio or WinDbg with the program files and symbols of the same build. Release builds don't keep symbols today, so it gives the program file and the offset in it, not function names. For the Linux file, use `addr2line -e <file> <offset>`.
- `GLANCELOT_TEST_CRASH` is for the tests only. `app:access` or `decoder:access` crashes that program at the start; the other kinds are `abort`, `fatal`, `throw` and `overflow`.
