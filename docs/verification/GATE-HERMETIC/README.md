# GATE-HERMETIC verification

Written for: the lead or tester who runs the two consecutive full gates.

**Status: open.** The two gates have not been run. Each mechanism was tried on a small set of tests; the output is in [the handoff](../../handoff/GATE-HERMETIC-HANDOFF.md). Fill in the table at the end when you run them.

## Before you start

- Use one checkout of the commit to be merged and one build directory for both runs. Run the commands from the root of that checkout, in one PowerShell 7 window.
- Nothing else may run Glancelot tests during the check. Tests from checkouts without this change still write to the same folders, and the comparison can't tell them apart. The gate lock keeps builds and gates out, but not a `ctest` that someone starts without a build slot.
- The old `*_tests*` folders in local application data may stay. The check compares write times, so it doesn't need the one-off cleanup.

Paste this helper first:

```powershell
$build = 'build-gate-hermetic-check'
function Get-Leaks {
    # Folder name -> newest write time of anything inside. The top folder's own time doesn't show changes deeper down.
    $found = @{}
    $temp = [IO.Path]::GetTempPath()
    foreach ($folder in @(Get-ChildItem -LiteralPath $env:LOCALAPPDATA -Directory -Filter '*_tests*') +
                        @(Get-ChildItem -LiteralPath $temp -Directory -Filter '*_tests-*') +
                        @(Get-ChildItem -LiteralPath $temp -Directory -Filter 'glt-*')) {
        $items = @($folder) + @(Get-ChildItem -LiteralPath $folder.FullName -Recurse -Force -ErrorAction SilentlyContinue)
        $found[$folder.FullName] = ($items | Measure-Object LastWriteTimeUtc -Maximum).Maximum
    }
    $found
}
function Compare-Leaks($before, $after) {
    $changed = @($after.Keys | Where-Object { -not $before.ContainsKey($_) -or $before[$_] -ne $after[$_] })
    if ($changed) { $changed | ForEach-Object { "LEAK: $_" } } else { 'no leaks' }
}
```

## Run 1

```powershell
$before = Get-Leaks
./scripts/build.ps1 -BuildDir $build -Test *>&1 | Tee-Object gate-1.log
Compare-Leaks $before (Get-Leaks)
Select-String -Path gate-1.log -Pattern 'required opt-in tests|not run here|Total Test time|Temporary folder of this run'
```

Expect:

- `no leaks`;
- `required opt-in tests: 0 ran, 0 skipped, 3 not run here`, followed by the three names, each "covered by the hosted viewer job". With `GLANCELOT_CROSS_VOLUME_DIR` set, it is `1 ran, 0 skipped, 2 not run here`;
- `budget_selftest_strict` and `budget_selftest_advisory` among the passed tests.

## Leave a setting behind

`filter_tests` has written its settings. Change one to a value that isn't the default, and check that the change is there:

```powershell
$settings = "$build/test-home/filter/config/settings.json"
$json = Get-Content -LiteralPath $settings -Raw | ConvertFrom-Json -AsHashtable
$json['theme'] = 'left-by-run-1'
$json | ConvertTo-Json -Depth 20 | Set-Content -LiteralPath $settings
Select-String -Path $settings -Pattern 'left-by-run-1'
```

## Run 2

Repeat the commands of run 1 with `gate-2.log`, then:

```powershell
Test-Path $settings                                       # True: filter_tests wrote it again
Select-String -Path $settings -Pattern 'left-by-run-1'    # nothing
```

## A first failure is named

A retry isn't part of the gate, so this uses a stand-in instead of a gate. It runs in a few seconds and needs no build, only `ctest` on the PATH:

```powershell
python scripts/ci/test_ctest_report.py -v Run
```

`test_a_retry_keeps_and_names_the_first_failure` fails a test on its first attempt and checks that the summary names the function. In a real run, look for "Passed only on a retry" in the summary of a hosted viewer job.

## A skipped opt-in test fails the run

```powershell
python scripts/ci/ctest_report.py run --build-dir $build --opt-in require -- -R '^copy_move$'; $LASTEXITCODE
$env:GLANCELOT_CROSS_VOLUME_DIR = [IO.Path]::GetTempPath()   # set, but on the same volume
python scripts/ci/ctest_report.py run --build-dir $build -- -R '^copy_move$'; $LASTEXITCODE
Remove-Item Env:GLANCELOT_CROSS_VOLUME_DIR
```

Both must print `ERROR: a required opt-in test did not run` and exit with 1. Then read the hosted viewer job's report on the same commit: it must say `required opt-in tests: 3 ran, 0 skipped`.

## Results

| Check | Run 1 | Run 2 |
| --- | --- | --- |
| Commit | `f326ef5` | `f326ef5` |
| Tests passed | 82 of 82 | 82 of 82 |
| Total test time | 1712 s | 1754 s |
| Leaks | One folder named, not from this run (below) | None |
| Opt-in line | 0 ran, 0 skipped, 3 not run here | 0 ran, 0 skipped, 3 not run here |
| Setting of run 1 found | not applicable | No |

Run on December 23, 2026, on the user's PC, 16:01 to 17:20.

Run 1 named `photo_canvas_tests` under local application data. That is a test program of PR 69, which isn't in this commit. The newest write inside the folder was at 15:46, before the run started. Why the comparison saw a change is not explained.

| Other check | Result |
| --- | --- |
| A first failure is named | Passed, 26 tests |
| Opt-in test skipped, variable not set | `ERROR: a required opt-in test did not run`, exit 1 |
| Opt-in test skipped, same volume | `ERROR: a required opt-in test did not run`, exit 1 |
| Hosted viewer job, [run 51449483979](https://github.com/dvortsis/glancelot/actions/runs/51449483979) | required opt-in tests: 3 ran, 0 skipped |
