# FILE-SAFETY-02 review, part b: PR 170

**Verdict: APPROVED** for the code at `0ea54b04934b99b73da255b00cba0b693c35fc5d`, by reading. It counts only once the build and the test runs on that code are green. N-1 and N-2 should still go into this PR.

- **Reviewer:** a fresh-context local Opus subagent. I implemented none of this packet.
- **Reviewed:** `git diff 82a87760bd1a8b0fdc31c4ee0954e288e204d7f4 0ea54b04934b99b73da255b00cba0b693c35fc5d` on `claude/file-safety-02b`, with the handoff as of `65195864`. PR 162, which this one sits on, has its own review.
- **How:** by reading, plus the Python scan of the settings keys and its self-tests. `83f0bfd8` was built on Linux without errors. `0ea54b04` wasn't built yet, and no test of this packet had run. The Windows code was compiled by nobody.

## Blocking

None.

## Not blocking

**N-1. One unusable layout in the file replaces a good one** (`src/app/settings_file.cpp:470`).

- If `layouts` as a whole isn't an object, the layouts here stay. But each entry in it is taken as it is, for example `"1": 5`, or one with a newer `version`.
- What happens: that window starts with the default panes. With a newer version, `PaneLayout` also refuses to save over the entry, so the person's changes last only for the session until they reset the layout.
- The same line also replaces a layout with a newer version that is already here, which `PaneLayout` would never do.
- Smallest fix: take over an entry only if it is an object whose `version` is 1 and ours isn't newer, and keep ours otherwise. Two rows in `portable_settings` would show it. `everyPreferenceGoesAlongAndNothingElse` may need an entry of that form.

**N-2. The result should say when layouts weren't taken over** (the lead's question; `src/app/settings_file.cpp:469`, `src/app/viewer_controller.cpp:2892`).

- The silence loses nothing, so it doesn't block. But "Settings imported." then says more than is true. Open panes don't move in an import, so the person can't see the difference until the next window. Unreadable layout presets do get a message.
- Smallest fix: one more sentence, such as "The pane layouts in the file couldn't be read, so yours stayed." It also covers the entries of N-1.
- Nothing says either that an imported layout counts only from the next window on. "Pane layouts apply to the next window." would do.

**N-3. An import that is refused still writes** (`src/app/settings_file.cpp:464`).

- With "The layout presets on this computer can't be read, so nothing was imported.", the edit returns early, but the transaction commits all the same. It writes the current file over `settings.json.bak`.
- What happens: an older last good copy, perhaps one with readable presets, is gone. The next ordinary save would do the same, so the harm is small.
- `anImportThatFailsChangesNothing` can't see it, because it makes both files equal first (`tests/portable_settings_tests.cpp:259`).
- Smallest fix: no commit when the edit refuses, for example with `skipUnchanged`. In the test, give the last good copy other bytes than the file.

**N-4. The scan of the settings keys doesn't see every way to write a key** (`tests/settings_keys_scan.py:114`).

- A new key that isn't listed does fail the test in each form that the sources use today. I tried other forms on samples. These pass without a word:
  - a named lambda or a function handed to `updateSettings`
  - a helper that takes a `QJsonObject&`
  - a parameter `auto& root`, or a reference to the root under another name
  - an object filled by `readSettings` and then handed to another function
- What happens: such a preference isn't exported or imported, and nobody is told. Nothing private gets out, because what isn't listed is left out.
- Smallest fix: fail for a call of `updateSettings` or `saveWithRetry` in which the scan finds no edit that it can read, and accept `auto&`. Until then, the handoff's "every top-level key" is too much.

**N-5. A marked folder that was picked itself is copied** (`src/app/copy_move_service.cpp:2563`).

- A DFS or NFS folder inside a copied folder is left out and named. One that was picked itself for Copy is entered, as with a junction. A move leaves both where they are.
- The decision says that such a folder isn't copied or moved as a whole. Copying only reads, so nothing is at risk. The lead says which is meant, and the handoff records it.

**N-6. The theme doesn't apply at once** (handoff, "What a person sees").

- `ThemeManager` reads `appearance` only when it is made, and nothing calls it after an import. An imported theme shows after a restart. This PR doesn't change that, but the sentence in the handoff is wrong.
- Smallest fix: correct the sentence. Reloading the theme can be a follow-up.

**N-7. A message of the load gets lost** (`src/app/viewer_controller.cpp:2891`).

- `load()` may say that saved shortcuts conflict. "Settings imported." replaces that at once. This was so before.
- Smallest fix: add the message of the load to the result.

**N-8. The result under the button isn't announced** (`ui/SettingsDialog.qml`). The note has the new sentences, but no alert role and no announcement, as before. A screen reader user has to look for it. A follow-up is enough.

## What I checked

| Question | Result |
| --- | --- |
| Links: copy, move, delete, rename | Folders with the marks for DFS, DFSR and NFS count as links in copy, move and delete. A move leaves such a folder where it is when it can't be renamed in one step. A rename only changes the name of the entry and has no such check, as before. OneDrive, deduplicated and compressed items stay ordinary |
| Links: undo | There is no command yet that undoes a transfer. The journal only records what would be possible, and that is unchanged |
| Planning a deletion | Lookups replace the comparison of all pairs. The plan is the same as before, except that items in a folder that is a duplicate of another by file number are dropped too. Nothing more is deleted. A stop is heard at each step and gives an empty plan |
| Export | Only listed preferences. Favorites, open windows, recovery records and display settings are left out, and so is every key that isn't listed |
| Export onto the settings file or its last good copy | Refused, also in capitals on Windows and through a link |
| Import | Only listed preferences, also from a file of an earlier version. What is left out is counted |
| Presets | None here is lost or replaced. A clash gets a number, and the same import twice adds nothing |
| Layouts | Replaced only for the same window number. The others stay |
| Write of the import | One locked write. A failure leaves the settings file as it was, and N-3 is about its last good copy |
| A new folder at 260 characters or more | Refused while typing and again when it is made, with the cause. Nothing is half made |
| Delete, rename and move at 260 characters or more | Refused with the cause, as before. Listing and copying work. For a move, the limit is about the source. A long destination isn't refused, as before |
| Texts and QML | Plain and right for one and several entries. The test language has all new texts. The note wraps. The point at 40 % of a tile lies in the picture in all sizes that I worked out |
| Windows code | I found no compile error by eye, and no name in the headers that the new functions in `detail` would hide |
| Tests | No fixed waits, deadlines of at least 10 s, and files only in folders of their own. The check named in N-3 is the only one that I found too weak |

The UI was checked from the source against `application-interface-design` and `design-review`. Nothing was rendered.

```text
$ python tests/settings_keys_scan.py
22 keys found, 22 listed, 0 problems
```

Its four self-tests pass.

## Not verified

- The build of `0ea54b04`, all tests on Linux and Windows, and the fault runs. Until the fault runs are there, nothing shows that the new checks can fail.
- All Windows code, which nobody has compiled.
- A real DFS or NFS folder. The tests check the numbers of the marks, and use a made-up mark for folders.
- The real Recycle Bin.
- The smallest tile with the largest text, on a screen.
- A stop while sidecars are sorted out: by reading only.
- A screen reader.
