# Shared skills and their merge rule: review

| PR | Head | Verdict |
|---|---|---|
| [#133](https://github.com/dvortsis/glancelot/pull/133), skills count as docs | `78972938c76c674c26677cd8ab578ca6c0a31870` against `main` at `aa60bcec` | **APPROVED** |
| [#119](https://github.com/dvortsis/glancelot/pull/119), copy of dvortsis/skills at `afe94cc8` | `865de4b865eff64c857e83ea334eae4dc555809b` against `c24483a6` | **APPROVED** |
| [#119](https://github.com/dvortsis/glancelot/pull/119), second round, copy of dvortsis/skills at `2693b4b2` | `90f21c09a450f281fc43c318014dd95597fb0d2d` against `865de4b8` | **APPROVED** |

- **Reviewer:** a fresh session that wrote neither change.
- **Limits:** nothing was built, and no script of the skills was run. Findings about them come from reading.

## PR 133

No blocking findings.

**Do both scripts agree?** Yes, except for upper and lower case. 25 edge paths went through `is_docs_only` and `Test-DocsOnly`; the differences are listed under "What was run".

- **Moves and deletions:** a move from `src/` into a skills folder still counts as code in both. `pr_guard.py` lists files with `--no-renames`, and `lead-merge.ps1` adds the old name of a rename as removed. Adding or deleting a skill file is docs in both.
- **Neighbours:** `.claude/settings.json`, `.claude/hooks/`, `.agents/a.py`, a file named `.claude/skills` and `src/.claude/skills/` stay code.
- **Case:** `.Claude/Skills/a.py` is docs for PowerShell and code for Python. The hosted builds then still run and only the local gate is skipped. Nothing reads such a path, and `docs/` already behaves this way.

**Can code slip through without a gate?** Not today. Nothing that is built, tested, packaged or run by CI reads the two folders:

- The CMake globs cover `assets/` and `translations/`. The Dockerfile copies named folders, none of them these.
- The C++ tests that take the source folder read `ui`, `src`, `app`, `assets`, `translations`, `tests` and `scripts`.
- `milestone_check.py` lists all tracked files, but only to see whether an evidence path exists.
- A change that makes a build read these folders is itself code and gets the gate. Later edits to the skills would not, which is also true of `docs/`.

**Lead-only and size rules:** the lead-only list is unchanged. Skills no longer count towards the size limit, so #119 would pass without its `Large PR` line.

**Tests:** the two new docs rows fail without the change. The new "stays code" rows pass with and without it, as expected.

Notes, none blocking:

1. `lead-merge.ps1` refuses a waived `fresh-review` ("not applicable") only when the PR needs the gate. A PR with only skills no longer does, so the script would now accept a waiver for it. Skills hold scripts and instructions that agents follow, so a real review matters more there than for other docs. Suggested: refuse the waiver when a path is in one of the two folders.
2. `gate_scope.py` doesn't know the folders, so new skill files in a batch with code ask for the Docker part. That is safe and costs time only.
3. `.dockerignore` doesn't name the folders, so #119 adds about 26 MB to what is sent to a Docker build. None of it reaches the image.

## PR 119

No blocking findings.

**Instructions.** All 23 `SKILL.md` files were read, and the rest was searched.

- No text tries to steer an agent, hide something from the user or widen permissions. There are no hidden or control characters.
- Nothing runs on load: no hooks, no `allowed-tools` and no embedded commands in the files.
- `semantic-versioning` describes rewriting history, force-pushing and lifting a ruleset for a short time. It asks for the user's explicit approval each time and advises against it for shared or public history. AGENTS.md forbids it here, and AGENTS.md applies.
- `github-docs` says not to commit or push unless asked.

**Scripts.** They use no network and install nothing. They start LibreOffice, Word, PowerPoint, Node (version only), `fc-match` or each other. They write to the output that was named, to new folders and to the temp folder. `discover.py` masks secrets before it writes its results.

**Licences.** Inter and JetBrains Mono carry the SIL Open Font License, and the Tabler icons carry the MIT licence, in every skill that bundles them. All six font files match the SHA-256 values in `fonts.json`; they were not compared with the upstream releases.

**Private details.** No names of people, home addresses, personal machine paths, keys or employer names were found. E-mail addresses use reserved example domains, and the addresses are generic examples.

Notes, none blocking. Fixes belong in dvortsis/skills, because the next sync replaces a change made here:

1. **PowerPoint can be closed while in use.** In `slide-deck` and `document-builder`, `scripts/visual_batch.py` converts a `.pptx` through PowerPoint on Windows when LibreOffice is missing or fails, and ends with `$a.Quit()`. PowerPoint runs as a single instance, so this can be the one the user has open, with unsaved work. Found by reading, not reproduced. Linux cloud sessions, which this copy is for, aren't affected. **Fix:** quit only if no presentation was open before.
2. **`docs_tool.py sync` must not run on this repository's `docs/`.** It adds a navigation footer to every Markdown file directly in the folder it is given (67 here), and `github-docs` says to run it after every edit. Subfolders such as `docs/verification/` aren't touched, and Git can undo it. Use it on a new subfolder only.
3. **`render_preview.py --outdir`** deletes `slide_*.png` and `contact_sheet.png` in the folder it is given. The default is a new folder.
4. **False "CHANGED" lines on Windows.** With `core.autocrlf=true`, Git changes the line endings and the preflight's file hashes no longer match. It still says `READY`. A `-text` rule for both folders in `.gitattributes` would stop it.
5. `design-review` says that it was adapted from another skill and names no licence for it.

## PR 119, second round

Reviewed: `git diff 865de4b8 90f21c09 -- .claude/skills .agents/skills`, 103 files in each folder. New are `app-design-kit` and `theming-and-skins`; eleven other skills have small text changes. The branch was rebuilt on `main`, so it holds one commit and no merge.

**No blocking findings.** The first verdict on this head was CHANGES REQUIRED, because `SKILL.md`, line 22, of `app-design-kit` says that its source, a `design-kit.zip`, has no `LICENSE` file and that its origin must be established before it is published. The other open question was whether the "Leader Quick Start" sample in `training-material-designer` is made up. Both are settled: the repository's owner confirmed on January 1, 2027 that both are their own work.

**Parts from elsewhere in the kit:** none found that need a licence line.

- **Headers:** no source file names another author, project or licence. The only packages that the components import are `react` and `react-dom`, and neither is included.
- **Icons:** one set of path data on a 20-pixel grid, without a source named. The path data was read, not compared with published icon sets.
- **Fonts and pictures:** the style sheets name system fonts only. The few pictures in them are simple shapes drawn in the CSS.
- **Palettes:** `nord-frost` and `solar-night` use some colour values of the Nord and Solarized themes, recognised by eye. Single colour values need no licence text; a credit would be a courtesy.

The rest of the round:

- **Copies:** both folders have the same Git tree, `a122d95b1ed533f187abae935b49d05bb65312de`. Apart from the `.skill-sync.json` files, every file's content is in dvortsis/skills at `2693b4b2`. Nothing outside the two folders changes.
- **Instructions:** nothing steers an agent, runs on load, widens permissions, or downloads, sends or deletes without asking. There are no hidden characters.
- **Scripts:** the three new ones use only Python's standard library, no network and no other programs. `scaffold_kit.py` refuses to overwrite files unless told to with `--force` or `--upgrade`, and then makes a backup first. It removes only its own temporary files.
- **Private details:** none in the new or changed text. No names, e-mail addresses, network addresses, machine paths or keys.
- **Files:** no binary or executable files, and no font or picture files. The style sheets name system fonts only and load nothing from the web.
- **AGENTS.md:** no conflict. The kit is for React and CSS and says to use it only when it is asked for by name or already installed, so it doesn't bring a web framework into this Qt application. It suggests lines for a project's `AGENTS.md`; here only the lead edits that file.

Notes, none blocking:

1. With `core.autocrlf=true`, `scaffold_kit.py` stops with a checksum error, because Git changes the line endings. The `-text` rule from note 4 above would fix this too.
2. The five notes above still apply; none of those files changed in a way that settles them.
3. Two sentences to correct in dvortsis/skills: `app-design-kit/SKILL.md`, line 22, can now state the origin and a licence, and `training-material-designer/scripts/test_training.py`, line 139, calls the made-up sample "a real delivered Quick Start".

**Limits:** the changed text, both new `SKILL.md` files, the kit's references and `scaffold_kit.py` were read. The other two scripts, the components and the style sheets were searched and read in part. Only `git` and `gh` were used, and no script was run.

## What was run

The self-tests, with the change and then with `pr_guard.py` from `main`:

```
$ python scripts/ci/test_pr_guard.py
Ran 47 tests in 4.310s

OK

$ python scripts/ci/test_pr_guard.py        # pr_guard.py from main
FAIL: test_docs_and_markdown_skip_the_builds (__main__.DocsOnly.test_docs_and_markdown_skip_the_builds)
AssertionError: False is not true : .claude/skills/a/scripts/b.py
Ran 47 tests in 4.626s

FAILED (failures=1)
```

`is_docs_only` (`<`) and `Test-DocsOnly` (`>`, taken out of `lead-merge.ps1`) on 25 paths; these are all the differences:

```
< modified|.Claude/skills/a/b.py|False
< modified|.claude/Skills/a/b.py|False
< modified|.AGENTS/SKILLS/a/b.py|False
> modified|.Claude/skills/a/b.py|True
> modified|.claude/Skills/a/b.py|True
> modified|.AGENTS/SKILLS/a/b.py|True
< modified|Docs/a.py|False
> modified|Docs/a.py|True
< modified|a.MD|False
> modified|a.MD|True
```

Both call all 562 paths of #119 docs. A move in each direction, in a throwaway repository, through `changed_files` and `is_docs_only`:

```
[('A', '.claude/skills/x/a.cpp', True), ('D', '.claude/skills/x/t.py', True), ('D', 'src/a.cpp', False), ('A', 'src/t.py', False)]
```

The guard and the Docker rule on both PRs:

```
$ python scripts/ci/pr_guard.py --base origin/main --head-ref lead/skills-not-code
pr_guard: code=True, 0 error(s)
$ python scripts/ci/pr_guard.py --base c24483a6 --head 865de4b8 --head-ref skills-sync/main
pr_guard: code=False, 0 error(s)
$ python scripts/ci/gate_scope.py --base c24483a6 --head 865de4b8
docker=true
- .agents/skills/analytics-chart-selection/.skill-sync.json: a new place that the Dockerfile may not copy
```
