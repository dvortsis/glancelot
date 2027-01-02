# ASSET-GROUP contract

Status: **frozen** by PHASE2-CONTRACTS. Header: [`include/glancelot/asset_group.hpp`](../../include/glancelot/asset_group.hpp), the authoritative text of the interface. Code references are at `b1d57cd`. Owner: Track B. Implementing packet: B1 (F022). Decisions and their alternatives: [2026-11-05-phase2-contracts.md](../decisions/2026-11-05-phase2-contracts.md).

## Purpose

Group the files that users think of as one photo, and make every mutation choose **explicitly** between the named files (file-only) and the whole asset. Kinds:

- **RAW+rendered pair:** `IMG_0001.CR2` + `IMG_0001.JPG` or `.HEIC`.
- **Sidecars:** `IMG_0001.xmp` (Lightroom and Capture One style, stem match) and `IMG_0001.CR2.xmp` (darktable style, full-name match).
- **Motion pairs:** Apple Live Photo `IMG_0001.HEIC` + `IMG_0001.MOV`. An Android motion photo is an *embedded* payload: a flag on one member, never a second file.

`planDeletion` (`file_operations.hpp`) says "paired/sidecar files are never added implicitly", and `docs/DELETE-PLAN.md` defers paired sets to M4. That default stays for every companion that the grid shows: **asset scope is a per-operation user choice made in the confirmation.** The choice is not remembered. Since January 1, 2027 the grid doesn't show `.xmp` files, so nobody can select them, and a delete, a copy, a move and a rename take the ones of the selected files along by default ("The scope that every delete, copy, move and rename starts with").

## Consumers

**B1** (grouping service, companions previewed in every delete, copy, move and rename confirmation, file-only versus asset choice), **B2** (the journal records the expanded exact list), **B4** batch rename (stem rename of whole assets), **B5/B6** basket and drag/drop (same expansion), **C1** XMP engine (which sidecar a group writes), **C2/C5** culling (one rating per asset), **D7** lossless transforms (always file-only).

## Frozen interface

The header is frozen as committed: `kMaxMembers`, `kMaxExpandedItems`, `kMaxExcludedListed`, `kExpandBudgetMs`, `Role`, `SidecarStyle`, `Match`, `GroupFlag`, `Member`, `Group`, `GroupingSnapshot`, `ListingInput`, `groupListing`, `Scope`, `Operation`, `Exclusion`, `Planned`, `Excluded`, `Expansion`, `expand` and `renameAsset`.

**Where it lives.** B1 implements it in `src/app/asset_group.cpp`, added to `glancelot_platform`. Classification calls `RawPreviewExtractor::isRawExtension` (`raw_preview.hpp:19`) and `renameAsset` applies `MutationService::isValidFileName` (`mutation_service.hpp:34`), both Qt. The header itself stays free of Qt.

**Applied by B1 (B1's brief grants this exact diff)**, `include/glancelot/file_operation_service.hpp`. Existing calls keep file-only behaviour:

```diff
-    Q_INVOKABLE quint64 plan(const QStringList& paths, const QString& origin);
+    Q_INVOKABLE quint64 plan(const QStringList& paths, const QString& origin);   // == scope "file"
+    // scope: "file" | "asset". The summary gains companions [{path, role, requestedBy, included,
+    // exclusion}] and scope; confirm() executes exactly the snapshotted included list.
+    Q_INVOKABLE quint64 planScoped(const QStringList& paths, const QString& origin, const QString& scope);
```

`include/glancelot/copy_move_service.hpp`. `enqueueTransfer` (`:63`) stays for existing callers. B1 adds the plan step, so copy and move get a confirmation. Until B2, `confirmTransfer` accepts only `Skip` and `RenameBoth`. B2 adds Overwrite, the `replaceFate` summary key and the consent argument's effect (OPERATION-JOURNAL):

```diff
+    // scope: "file" | "asset". Summary as planScoped, plus collisions [{path, target, requestedBy}] and, from B2, replaceFate
+    // "trash" | "permanent" per the trash probe. confirmTransfer executes exactly the snapshotted list; one collision policy per plan.
+    Q_INVOKABLE quint64 planTransfer(const QStringList& sourcePaths, const QString& destinationDirectory,
+                                     glancelot::CopyMoveService::TransferMode mode, const QString& scope);
+    Q_INVOKABLE bool confirmTransfer(quint64 id, glancelot::CopyMoveService::CollisionPolicy collision,
+                                     bool permanentReplaceConsent = false);
@@ signals:
+    void transferPlanReady(quint64 id, const QVariantMap& summary);
```

`include/glancelot/mutation_service.hpp`. `renamePath` (`:60`) stays for a single-file rename. Asset scope needs a worker for `expand` and the journal for recovery, so B1 adds the plan and preview and B2 enables asset-scope `confirmRename`, as `Kind::BatchRename`. B4 builds batch rename on the same pair:

```diff
+    // scope: "file" | "asset". Summary: renames [{from, to}], collisions, excluded. Asset scope returns a refusal until B2 lands.
+    Q_INVOKABLE quint64 planRename(const QString& sourcePath, const QString& newName, const QString& scope);
+    Q_INVOKABLE bool confirmRename(quint64 id);
@@ signals:
+    void renamePlanReady(quint64 id, const QVariantMap& summary);
+    void renameFinished(quint64 id, const QVariantList& results);
```

In the plan scope `sidecars` (SIDECARS), `planRename` takes the file's own `.xmp` files along, and `confirmRename` runs it ("A rename takes its `.xmp` files along"). The comment in the header says so.

`FileOperationService`'s summary lists at most `kMaxExcludedListed` companions, with a count for the rest.

**Ratified with B1 (lead, November 12, 2026; review B1-REVIEW L-2 and L-4).** The applied header diffs are the text above plus the two `#include` lines their new signatures need. The summaries also carry two keys, and the rows carry a `name` field:
- `companionsNotListed`: the count of companions past the listed ones;
- `companionsIncomplete`: true when `kExpandBudgetMs` ran out or a parent folder couldn't be read. A cancel instead returns `Expansion::cancelled` (see "Failure and cancellation");
- `name`: the file name shown on each `companions` row, and on the transfer summary's `collisions`, `targets` and `rejected` rows.
- `sidecars`: on a `rejected` row of a delete or a move, the names of the sidecars that stay with that file, in one text. Missing when there are none.

On a delete (C2B), a companion that stays because a file needs it has the `exclusion` `needed` and the key `neededBy`, the name of that file. It is `neededGone` when that file is no longer there, and `folderUnread` when its folder couldn't be read. `sidecarsStaying` counts the sidecars that the plan leaves for a file that is there, and is missing when there are none. A sidecar that was requested itself is a `rejected` row with the same reasons, unless the file that it stays for is such a row already. A row of the results has `kept` when a sidecar stayed by this rule: `needed`, `gone` or `unread`.

In the plan scope `sidecars` (SIDECARS) the summaries carry more keys, each only when there is something to say:
- `alongside`: true on a row of `targets`, and of a delete's results, for a sidecar that nobody asked for and that goes along with its file. On a transfer it has `requestedBy`, and `neededBy` if the original stays;
- `otherCompanions`: true when something that isn't a sidecar of the requested files belongs to them as well;
- `pickedSidecars` (delete): the paths of the sidecars that were requested themselves.
- `sidecarProblem` (rename): the text that says why the `.xmp` files can't get their new names. `error` has it too, and the plan can't be confirmed.

Two more say that an `.xmp` file would be shared, in every scope ("An `.xmp` file lands beside another photo"):
- `sharedWith`: on a row of a transfer's `collisions`, the names of the other files that would read the same `.xmp` file. No name is taken then. An asset has one such row, and `sharedWith` is empty when an `.xmp` file is there that no file uses. `ratings` is the name of the `.xmp` file when the asset doesn't bring it. `arriving` is the name of the asset's file when the others come from another folder in the same command, and otherwise `target` is the first file that is there. As soon as one row has it, each row of `targets` has `renamedIfShared`: the new name under `KeepNames`, empty when it keeps its own;
- `sharing` (rename): the line that says whose ratings are shared under the new name.

## Rules

**Stem and case.** Stem = file name up to the last dot (`IMG.CR2.xmp` has stem `IMG.CR2`, which makes it a FullName sidecar of `IMG.CR2`). Keys are case-folded (`QString::toCaseFolded` semantics) on case-insensitive volumes, and exact on case-sensitive ones. On a case-sensitive volume, `a.JPG` and `a.jpg` are distinct members and set `Collision`.

**Classification.** The extension tables live in the `.cpp` and are versioned with tests.

| Role | Extensions | Rule |
| --- | --- | --- |
| `Raw` | `RawPreviewExtractor::isRawExtension` | Always a member of its stem |
| `Rendered` | jpg, jpeg, heic, heif, avif, jxl (families: jpeg = jpg+jpeg; heif = heic+heif; avif; jxl) | Always a member of its stem. Two files of one family set `Collision` |
| `Derived` | tif, tiff, png, webp | A member only when the stem has no `Raw` and no `Rendered` file, so a sidecar can attach to it. Beside a `Raw` or `Rendered` file it is left out of the group: exports and edited masters are never pulled into an asset. It appears in the confirmation as excluded (`NotApplicable`) |
| `Sidecar` | xmp | See below |
| `MotionVideo` | mov, mp4 | Only when a `Rendered` or `Raw` member shares the stem. Video with no partner is never grouped, but its sidecars go with it ("Files in no group") |
| `Other` | Everything else | Never grouped, but its sidecars go with it |

**Groups.** Two or more members sharing a stem key. Primary = Raw if present, else Rendered, else Derived. More than one Raw, more than one Rendered family or two files of one family (`IMG.jpg`+`IMG.jpeg`), two Derived with no Raw or Rendered, case variants or more than `kMaxMembers` candidates set `Collision`. `groupListing` sets `Incomplete` from its `truncated` argument. A Stem sidecar in a directory where the stem key maps to a Collision group sets `AmbiguousSidecar`. A FullName sidecar always attaches to its exact file.

**Motion pairs** match by stem only for B1. Every companion is listed by name in the confirmation before anything happens, so a coincidental stem match cannot act silently. `Match::ContentId` is reserved for ADV-09.

**Expansion policy (Asset scope):**

| Operation | Companions added | Never added |
| --- | --- | --- |
| Trash, Copy, Move | All members of the requested file's group | Members of a `Collision` group other than the requested one (shown as `Collision`); `AmbiguousSidecar` (shown as `Ambiguous`) |
| Rename (with B2; for the scope `sidecars` see below) | All members, renamed by `renameAsset`; every target is checked for collisions (case folding included) before anything runs | Same as above. A Collision group falls back to FileOnly with an explanation |
| SidecarWrite (C1) | Not an expansion: `expand` returns the request unchanged, and C1 resolves *which* sidecar a group writes (C1 owns the naming profile) | Writes never touch image members |
| LosslessTransform (D7) | None: always FileOnly | Sidecar orientation fields are C1 and D7 scope |

**Which sidecars a delete takes (C2B, the lead's decision, January 1, 2027).** A sidecar goes only when no file is left that it belongs to. Every file in the folder that isn't a sidecar and isn't really going counts, whatever its format and whatever the reason that it stays. So `IMG.xmp` stays beside an `IMG.tif` that is left out.
- One class says it, `SidecarRule` in `src/app/sidecar_rule.hpp`, and it is asked twice. For the plan, so that the question and its number are true. And again after the files of a folder went, right before its sidecars go. Each time the folder is read once, on the worker. If it can't be read, its sidecars stay.
- So the plan has the sidecars of a folder after the last of its files.
- A file that another program keeps beside a photo never has a sidecar, so it holds none back: `.aae` (Apple's edits), `.thm` (a camera's small picture), `.pp3` (RawTherapee), `.dop` (DxO PhotoLab) and `.xmp` itself. Any other ending is unknown and does (SIDECARS).
- In a Live Photo whose video isn't part of the command, `IMG.xmp` counts as the picture's, and `IMG.mov.xmp` stays with the video.
- In scope `file`, and for a sidecar that was requested itself in scope `sidecars`, the person named each file. A sidecar stays then only for a file that was named too.
- **A move** asks the same class (SIDECARS). In the scopes `asset` and `sidecars`, a sidecar that another file may need is copied: the photo that goes has it in the new folder, and the original stays. Its row in `companions` has the `exclusion` `copied` and `neededBy`, and is `included`. It is asked again right before each sidecar goes, and a file of the command that couldn't go counts as well. When none of its files moved, it stays (`SidecarKept: <name>`); when the question didn't say that it is copied, the result does (`SidecarCopied: <name>`). The folder is read for the plan, for the first sidecar that runs, and after that at most once a second and for a twentieth of the time. The plan has each sidecar right after the last of its files, so that stopping halfway doesn't part them. The journal records it as an item of kind `Copy` in an operation of kind `Move`, with `TrashCopy`. A sidecar that may belong to a file that the plan refuses stays with that one, as before. A plain `enqueueTransfer` moves exactly what it is given.
- It is no failure: the outcome is `cancelled` with a message that names the file, and the journal's operation is `Completed`.

**Files in no group (the lead's decision, January 2, 2027, SIDECARS).** The rule is the same in both directions: any file that would hold an `.xmp` file back also takes it along when it is the last one that needs it. So `expand` adds the sidecars of a requested file that no group has: a video alone, a `.psd`, a `.gif`, a link to a file, an export beside its photo.
- It finds them by the names that `SidecarRule` goes by (`sidecarKeysOf`), in the listing that it has read already. The groups, and `groupListing`, don't change.
- It says only which sidecars belong to the files. Whether one stays, goes or is copied is still `SidecarRule`'s to say.
- Where the drive tells `IMG.xmp` and `img.xmp` apart and has both, the one in the letters of the file is meant.
- A sidecar that belongs to a group of the same command is that group's. When nobody can tell whose it is (`AmbiguousSidecar`), it stays and is listed, as before.
- A folder has none. A file that is no longer there brings nothing along.

**Stars that nobody asked for (sidecar writes, C1 and C2).** `IMG.xmp` belongs to the RAW file and its JPEG, and a program sees only that file. An edit says what the person pressed, and nothing more. When a rejection comes or goes and the edit has no stars, `SidecarService` finds them at the moment of writing, for both photos that the sidecar belongs to, also if only one of them was passed:

- What the sidecar says counts first, also a 0, and the stars that it keeps behind a rejection (`RatingBeforeReject`). A rejection of another program, or one of ours that says "not known", doesn't say which stars it hides, so the photos are looked at then.
- Else a rejection keeps the stars that the photo shows from its own `IMG.CR2.xmp`, or the ones inside either photo, and 0 if there are none.
- **What nobody can tell is never written as 0.** That is a file that can't be read now, one in a format that the header reader doesn't search for a rating (CR3, RAF, ORF, RW2, HEIC, AVIF, GIF, BMP), one whose metadata goes on behind the part that is read, a damaged one (`MetaKeys::ratingKnown` is false for each), and a sidecar that can't be read. If no stars are found then, the rejection is saved with `RatingBeforeReject="-1"`, "not known". It is refused only if none of the photos that were passed can be opened now, and the sidecar doesn't reject the photo already.
- A pick, or no flag, writes the stars that are found. If everything is known and there are none, it writes 0 where it ends a rejection, in the sidecar or inside one of the files. Otherwise it ends a rejection of the sidecar by removing `xmp:Rating`, and what is inside the files counts again.
- One case needs a number all the same: a file is rejected inside. Then a 0 is written, and if the other file's stars aren't known, `PhotoResult::starsUnread` says so, for a notice.
- Stars that the other photo has in a sidecar of its own stay there and don't come into the shared one. That one gets no 0 either, because the two would contradict each other.
- `WriteResult::halves` has the marks of the other photo after the write.

Collision members are excluded and the operation continues with the rest, with each exclusion and its reason in the confirmation. The user can still select them explicitly in file-only scope.

When a requested file is itself a companion (the user selected the `.xmp`), Asset scope expands to the whole group the same way. Two requested members of one group are deduplicated. `included` order is stable: requested items first, then companions in role order.

**The scope that every delete, copy, move and rename starts with (the lead's decisions, January 1 and 2, 2027, SIDECARS).** It is the plan scope `sidecars`: of the companions only `.xmp` files go, and of these only those named after a requested file, as `IMG.xmp` or `IMG.CR2.xmp`. A requested sidecar brings nothing along. The rule above holds, so one that another file needs stays, or is copied along on a move.
- *Only sidecars belong to the files.* "The selected files and the files that belong with them" is chosen, and is this scope. "Only the selected files" is scope `file`.
- *Something else belongs to them too* (`otherCompanions`: the JPEG of a RAW file, the video of a Live Photo). The first choice is this scope and is chosen. It reads "Only the selected files, with their ratings" when a sidecar goes along, else "Only the selected files". The second is scope `asset`.
- *Words.* The title and the result of a delete count what was requested. The question says how many `.xmp` files go along, and the result names them only if one stays.

**A rename takes its `.xmp` files along (the lead's decision, January 2, 2027, SIDECARS).** The choices are those of the other commands. The first says "Rename only this file, with its ratings" where something else belongs to the file too.
- *Names.* `IMG.CR2.xmp` gets the photo's whole new name, and `IMG.xmp` the part before its last dot. Each keeps its own ending, `.XMP` too. One whose name wouldn't change isn't part of the rename.
- *Another file needs it.* `SidecarRule` says so, as on a move: for the plan, and again right before the photo is renamed. The original then stays and the photo gets a copy. In doubt, when the folder can't be read, it is a copy as well. Where the drive holds the old and the new name for one file, the `.xmp` file stays as it is.
- *A name is taken or too long.* `sidecarProblem` says so before the rename. Nothing is ever replaced, also when something takes the name later. The person can choose another name, or the file alone.
- *All or nothing.* The copies are made first, under temporary names. Then the photo gets its new name, its `.xmp` files theirs, and the copies theirs. If one of these fails, the photo goes back first and the others follow, and the text says which file it was. If something can't go back, the result is `stranded` and the text says what has which name.
- *The journal* has one operation of kind `Rename`: an item of kind `Rename` for the photo and each `.xmp` file that changes its name, with its own middle name if only the case changes, and one of kind `Copy` for each copy. `requestedBy` is the photo. After a crash in the middle the next start judges each by itself, as for every operation, and finishes nothing. The photo can then have its new name while an `.xmp` file still has its old one. The notice at that start names both and the folder, and its button shows the `.xmp` file (OPERATION-JOURNAL, "What the start-up check shows").
- *An `.xmp` file that came while the dialog was open* goes along as if it had been there. The folder is looked at again right before the rename: in one listing when an `.xmp` file goes along, else by asking for the few names that matter.

**An `.xmp` file lands beside another photo (the lead's decision, January 2, 2027, SIDECARS).** The rule: a photo never comes to read or write an `.xmp` file that another photo also uses, or that belonged to another one, without the person having said so. It begins when such an `.xmp` file exists: a RAW and a picture of one name in one folder count as one photo, so where neither can read an `.xmp` file of the other yet, nothing is asked, and the first mark given to one counts for both. Every file called `IMG` reads `IMG.xmp`, so it matters which files are there already. A photo that has both kinds reads both, and a mark goes into both. So an `IMG.CR2.xmp` of its own doesn't make an `IMG.xmp` less shared, and the other way round. Which of them can read one is `SidecarRule`'s to say: not the five endings that never have one, and not a video beside a photo. `IMG.CR2.xmp` counts only for the file `IMG.CR2`, whichever of the two comes first. Files that shared an `.xmp` file where they come from, such as a RAW file and its JPEG, never count among themselves.
- *Copy, move and paste* ask in three cases: an `.xmp` file comes to a photo that could read it, a photo that brings none comes to an `.xmp` file that it would read, and two files of one command come from different folders and one of them brings an `.xmp` file that both would read. What a photo brings itself changes nothing for the other kind. The plan reports a collision with `sharedWith`, and the question says what is there. Its answers are "Same photo: share the ratings" (`KeepNames`: everything keeps its name, and only a name that is taken gets a number), "Different photos: give new names" (`RenameBoth`: one number for what comes, and never one that another photo or `.xmp` file has. What is there keeps its name, and of two that come the later one gets the number) and "Skip". One answer is for all of them. A command whose files share nothing new, such as a whole card that goes to an empty folder, has no question. Nor has one whose destination can't be listed. With "Same photo", a file that would share with one that nobody was asked about still gets a number. None is chosen at first: the button waits for an answer and Cancel has the focus, so Enter never mixes two photos.
- *A rename* doesn't ask. `sharing` is one line in the dialog, such as "“b.CR2” will share these ratings." The other way round it is "“b.jpg” will show the ratings of “b.xmp”.", when there is an `.xmp` file of one kind for the new name and none of that kind goes along. Both can be true at once, and then both are said. An `.xmp` file that is renamed by itself has the first line too.
- *Looked at again.* Right before the photo goes, a file of that kind that wasn't in the question or the line stops it, be it a photo or an `.xmp` file. A copy or a move reports `DestinationShares: <name>` for the photo and its `.xmp` files, and they stay. A rename says which file came, and pressing Rename again is the answer. Copies and moves read the destination for this at most once a second and for a twentieth of the time.

**Lead decisions, November 5, 2026 (B1 round 2; `docs/decisions/2026-11-06-asset-group-confirmations.md`).**
- *When copy and move confirm.* "Copy and move get a confirmation" applies when there is something to decide or show. A paste or move whose plan has no companions (listed or `companionsNotListed`) other than sidecars that go along (SIDECARS), no collisions, no exclusions, no `companionsIncomplete` and no refusal runs straight through, as before B1. If such a move leaves the original of a sidecar for another file, a notice says so afterwards, or the results if there are any. They also name a sidecar that stayed because the person stopped right after its photo had gone. Anything else shows the confirmation. A plan slower than 400 ms shows a quiet "Checking…" state with Cancel first.
- *Destination-name collisions under asset scope.* When any member's name is already taken at the destination, the whole asset is handled as one. Keep both gives every member the same numbered name: `IMG.CR2` becomes `IMG (2).CR2`, `IMG.jpg` becomes `IMG (2).jpg`, and the FullName sidecar `IMG.CR2.xmp` becomes `IMG (2).CR2.xmp`, so it still names its file. Skip leaves the whole asset behind. These are not grouping `Collision` groups, which are covered above. A sidecar never lands beside a different photo of the same name. B2's Overwrite keeps its rule below.
- *Move into the source's own folder.* Nothing to do, so a non-modal notice says "It's already in this folder." and the cut stays on the clipboard. A move where only some items are already there still confirms.

**Lead decisions, November 12, 2026 (B1 review; `docs/decisions/2026-11-12-copy-into-own-folder.md`).**
- *Copy into the source's own folder.* This rule applies to the first plan of a paste. It relaxes only the "no collisions" condition of the November 5 rule. A source collides with itself when its target is its own path, compared with the key the move's same-folder check uses. When every collision in a copy plan is of that kind, the paste runs straight through as keep both, with no dialog, as Windows Explorer's duplicate does. Requested files that belong to one group get the same `(n)`: selecting `IMG.CR2` and `IMG.CR2.xmp` gives `IMG (2).CR2` and `IMG (2).CR2.xmp`, so the sidecar still names its file. Companions other than sidecars that go along, any other collision, an exclusion, `companionsIncomplete` or a refusal still show the confirmation.
- *What counts as one asset when keep both or skip applies.* This holds in both scopes. Requested files are keyed by group membership. A request whose role is `Other`, and a folder, are each their own key, so `notes.txt` and `notes.pdf` are never one asset. The sidecars of a file in no group share its key, and so do two such files that share one: with a `notes.xmp`, both are numbered alike (SIDECARS). A `Derived` file left out beside a Raw or Rendered member is keyed apart from that group, together with its own FullName sidecar if it has one, so `IMG.tif` and `IMG.tif.xmp` stay together. A destination name that appears after the plan never splits an asset: either the asset is re-resolved as one at execution, or it is reported as skipped because the destination changed, and left untouched.
- *Plan cost and cancel.* `planTransfer` checks cancel in every loop, including the destination read and the `(n)` search. It reads the destination folder once into a set of full file names, with every entry included (hidden, system and dangling links). Names are compared by the case rule above: case-folded on case-insensitive volumes, exact on case-sensitive ones. They aren't reduced to stems. A collision check is then a lookup, not a stat.

**Overwrite (with B2).** Copy and Move collisions under asset scope take one decision per plan, never per member, and each overwritten member goes through the COPY-SAFETY-01 path (`copy_safety::replaceFileAtomically`). The decision applies only to members that collide. That can leave a destination companion the source asset doesn't have, such as an old `IMG.CR2.xmp`, beside the new photo, where it describes the wrong picture. B2 decides whether Overwrite also replaces or removes those companions through the journal, and tests it (the B2 queue row, `lead_note_b1`).

**Snapshot and revalidation.** `expand` runs inside the existing plan step (worker). Its `included` list becomes the immutable target snapshot (`planDeletion` input, or journal intents), and from there on `executeDeletion`-style identity revalidation applies unchanged.

**Generation fencing.** A `GroupingSnapshot` carries its listing generation. Grid badges and confirmation previews drop snapshots older than the current listing generation. `expand` never trusts the snapshot for existence (it re-probes), so a stale hint can only cost probes, never add a wrong file.

**Companion lookup.** A `plan()` for 10,000 files on a network share must stay usable, and it lists companions too. With a current hint, `expand` stats only the hint's members. Without one, it reads each parent directory once, which also finds mixed-case names that guessing can't. `kExpandBudgetMs` bounds the lookups per plan. When it runs out, `companionsIncomplete` is set: unchecked companions stay out, and the confirmation says "Companions couldn't all be checked."

**Bounds.** At most `kMaxMembers` per group and `kMaxExpandedItems` included per expansion, past which entries are `LimitReached`. `excluded` keeps at most `kMaxExcludedListed`, with the rest counted in `excludedNotListed`. Requests are capped by the plan's existing limit (100,000 entries). Grouping is pure and runs on the listing worker. Badges consume the snapshot on the UI thread as values.

## Failure and cancellation

| Case | Result |
| --- | --- |
| Cancel during lookups | `Expansion::cancelled`; no partial plan can be confirmed |
| Companion deleted after grouping (stale hint) | `Missing` in `excluded`, not included |
| `kMaxExpandedItems` or `kMaxMembers` exceeded | `LimitReached` in `excluded`; never silently dropped |
| `kExpandBudgetMs` exhausted | `companionsIncomplete`; the confirmation says so, and unchecked companions stay out |
| Companion replaced or vanished between confirmation and execution | Reported `Changed` or `Missing`, never substituted; the other members proceed |
| Partial failure on Trash, Copy or Move | Per-member results, as today; assets are not transactional. On Trash and Move a sidecar stays when one of its files did |
| `renameAsset` target collision | Blocks the whole asset rename before any mutation |
| An `.xmp` file can't be renamed with its photo (scope `sidecars`) | The photo and the others get their old names back, and the text says why |
| Asset rename fails partway | Stops, reverses the members already renamed as a new operation with `undoOf`, and reports each member's final name. If a reversal also fails, the report says exactly which names remain changed. Asset rename is `Kind::BatchRename`, so it requires the journal, and a crash partway reconciles as a split asset (OPERATION-JOURNAL) |
| Invalid new stem | `renameAsset` returns empty; nothing runs |
| Unreadable or truncated listing | `Incomplete`; expansion still finds companions by reading the parent directory |

## Migration without behaviour change

- `planDeletion`, `executeDeletion` and `FileOperationService::plan` stay as they are. `plan()` is `planScoped(..., "file")`. The only visible change in B1 is the *preview*: companions appear in the confirmation as "not included", plus the new choice.
- `DirectoryEntryModel` gains no role in this contract. B1 adds a grouping proxy or role later through the lead (META-ROLES is the precedent).
- `CopyMoveService` today moves exactly the given paths, and `enqueueTransfer` keeps doing so.
- Asset-scope rename arrives with B2, because it needs the journal. Until then B1's preview shows companions and asset scope is refused with the reason.

## Acceptance tests B1 must pass

`tests/asset_group_tests.cpp`; generated media only.

- **Grouping:** RAW+JPEG, RAW+HEIC, JPEG+XMP (stem), CR2+CR2.xmp (full name), both sidecar styles on one RAW, HEIC+MOV, MOV alone (not grouped), JPEG with an embedded motion payload (flag only), PNG+XMP (Derived primary), CR2+JPG+TIF (the TIF excluded, not a member).
- **Same-stem collisions:** `IMG.CR2`+`IMG.NEF`+`IMG.xmp` (Collision plus AmbiguousSidecar; the sidecar is excluded with reason); `a.JPG`+`a.jpg` on case-sensitive (Linux/tmpfs) versus case-insensitive (NTFS) fixtures; `IMG.jpg`+`IMG.jpeg` are two files of one family (Collision); `IMG.png`+`IMG.tif`+`IMG.xmp` (Collision plus AmbiguousSidecar); 17 same-stem files (`kMaxMembers`); Unicode stems that only match after case folding; names with several dots.
- **File-only versus asset:** for each operation, FileOnly returns exactly the request and lists companions as excluded; Asset adds exactly the table's members; LosslessTransform ignores Asset.
- **Bounds:** 100,000 requests with companions stop at `kMaxExpandedItems`, with the rest `LimitReached`; excluded entries stop at `kMaxExcludedListed`, with the count right; `groupListing` with `truncated` sets `Incomplete`.
- **Lookup cost:** with a hint, the backend is asked only for the hint's members (counted through a hook); without one, one directory read per parent, and a mixed-case companion is found on a case-sensitive volume; an injected slow volume ends at `kExpandBudgetMs` with `companionsIncomplete` and the confirmation's wording.
- **Expansion robustness:** a truncated listing (companion beyond the limit is still found by reading the parent); a stale hint (companion deleted after grouping gives `Missing`, not included); a companion replaced between confirmation and execution gives `Changed` at execution; cancellation during lookups gives `cancelled`, and no partial plan is confirmable.
- **Rename:** `renameAsset` preserves extensions and the darktable double extension; `planRename` with asset scope previews every member and is refused with the reason until the journal lands. B2's acceptance tests cover the rename itself (collisions, reversal).
- **Overwrite refused until B2:** `confirmTransfer` with Overwrite returns false and nothing runs. B2's acceptance tests cover the asset Overwrite.
- **Transfer plan:** `planTransfer` lists collisions and companions before anything runs, and `confirmTransfer` executes exactly the snapshot.
- **Service:** `planScoped("asset")` summary lists companions; `confirm` trashes exactly the included list via a fake `TrashBackend`; a partial failure is reported per member; `plan()` output is unchanged from today apart from the added `companions` and `scope` keys.

## Not covered

- No implicit companion inclusion, with one exception by the lead's decisions: the sidecars of the files themselves, which hold the marks. "Move the rejected photos to the Recycle Bin" takes them with the photos (C2B), and so does every other delete, copy, move and rename (SIDECARS), in the plan scope `sidecars` ("Expansion policy"). Asset scope is always an explicit confirmation choice.
- No cross-directory grouping (Capture One session folders, darktable's central library), no catalog, no persistent group database.
- No parsing of XMP content or Apple and Android motion payloads here (C1, ADV-09).
- No burst or time grouping (C5), and no duplicate detection (B7).
- No change to deletion semantics: there is still no permanent-delete path.
