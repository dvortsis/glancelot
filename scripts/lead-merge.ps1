# Lead only: merge one pull request after checking the merge gate (AGENTS.md, "Pull requests and merging").
# Merges with a merge commit, pinned to the head that was checked, so a later push cannot slip in.
#   ci-ok              required by branch protection; checked here too
#   fresh-review       commit status on the head: a fresh Opus reviewer found nothing blocking
#   local-gate         commit status on the head: full Windows gate, plus Docker where scripts/ci/gate_scope.py asks for it
#   linux-viewer       green on the head, unless the local-gate description says "Docker passed"
# Refuses while an open PR has this PR's branch as its base: the branch is deleted after the merge, and GitHub then
# closes that PR. Warns when ci-ok is missing and the head commit says [skip ci], because then it never comes.
# Needs local-gate unless the PR is only docs or CI tooling, and then main must hold no code the head lacks, so the
# tree that lands is the tree that was gated. Lead bookkeeping (a lead/ branch that only touches the queue, handoffs,
# decisions or evidence) needs ci-ok only. -Auto hands the wait for ci-ok to GitHub auto-merge; refused when the PR
# needs local-gate, because main could move during the wait. Run it from a Glancelot checkout: the check on main uses
# local git, because the compare API lists at most 300 files.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][int]$Pr,
    [switch]$Auto,
    [switch]$Check, # report the merge gate's verdict and stop, without merging
    [string]$Repo = 'dvortsis/glancelot'
)
$ErrorActionPreference = 'Stop'

function Select-Code([string[]]$Lines) {
    # Of "<status><tab><path>" lines, the ones that aren't only documents. pr_guard.py uses the same rule, is_docs_only.
    if (-not $Lines) { return }
    $answer = @($Lines | python (Join-Path $PSScriptRoot 'ci/gate_scope.py') --code)
    # The first line says how many it judged: no answer must not read as "only documents".
    if ($LASTEXITCODE -or $answer[0] -ne "judged=$($Lines.Count)") { throw 'gate_scope.py could not tell code from documents.' }
    $answer | Select-Object -Skip 1
}
function Test-Bookkeeping([string]$Path) { $Path -eq 'docs/WORK-QUEUE.yaml' -or $Path -like 'docs/verification/*' -or $Path -like 'docs/handoff/*' -or $Path -like 'docs/decisions/*' }
function Test-CiTooling([string]$Path) { $Path -like '.github/*' -or $Path -like 'scripts/ci/*' -or $Path -like 'scripts/lead-*' }
function Test-LeadOnly([string]$Path) { $Path -like '.github/workflows/*' -or $Path -like 'scripts/ci/*' -or $Path -like 'scripts/lead-*' }

$pull = gh api "repos/$Repo/pulls/$Pr" | ConvertFrom-Json
if ($pull.state -ne 'open') { throw "PR $Pr is $($pull.state)." }
if ($pull.draft) { throw "PR $Pr is a draft." }
if ($pull.head.repo.full_name -ne $Repo) { throw "PR $Pr comes from a fork ($($pull.head.repo.full_name)); this script merges only this repository's branches." }
$sha = $pull.head.sha
$headRef = $pull.head.ref

# The REST list is paged, and carries the old name of a rename: a move out of src/ must not read as docs.
$files = @(gh api --paginate "repos/$Repo/pulls/$Pr/files" --jq '.[]|[.status, .filename, (.previous_filename // "")]|@tsv')
if ($files.Count -ne $pull.changed_files) { throw "PR $Pr lists $($files.Count) of $($pull.changed_files) files." }
$entries = @($files | ForEach-Object {
    $status, $path, $previous = $_ -split "`t"
    [pscustomobject]@{ Status = $status; Path = $path }
    if ($previous) { [pscustomobject]@{ Status = 'removed'; Path = $previous } }
})
$paths = @($entries | ForEach-Object Path)

$statuses = gh api "repos/$Repo/commits/$sha/status" | ConvertFrom-Json
function Test-Status([string]$Context) { [bool](@($statuses.statuses) | Where-Object { $_.context -eq $Context -and $_.state -eq 'success' }) }

$checks = gh pr view $Pr --repo $Repo --json statusCheckRollup | ConvertFrom-Json
$ciOk = @($checks.statusCheckRollup) | Where-Object { $_.name -eq 'ci-ok' } | Sort-Object { [datetime]$_.completedAt } -Descending | Select-Object -First 1

# A queued rerun has no real start time yet, so an unfinished run counts before any date does.
$linux = @($checks.statusCheckRollup) | Where-Object { $_.name -eq 'linux-viewer' } | Sort-Object { $_.status -eq 'COMPLETED' }, { -([datetime]$_.startedAt).Ticks } | Select-Object -First 1

$bookkeeping = $headRef -like 'lead/*' -and -not @($paths | Where-Object { -not (Test-Bookkeeping $_) })
$code = @(Select-Code @($entries | ForEach-Object { "$($_.Status)`t$($_.Path)" }))
$needsGate = [bool]@($code | Where-Object { -not (Test-CiTooling ($_ -split "`t")[1]) })

$problems = [System.Collections.Generic.List[string]]::new()
if ((-not $Auto -or $Check) -and (-not $ciOk -or $ciOk.conclusion -ne 'SUCCESS')) { $problems.Add("ci-ok is not green on $sha.") }
if (-not $bookkeeping -and -not (Test-Status 'fresh-review')) { $problems.Add("No fresh-review status on $sha.") }
# Skills are documents for the builds, but agents follow them, so they are reviewed like code.
if (($needsGate -or ($paths -match '^\.(claude|agents)/skills/')) -and
    (@($statuses.statuses) | Where-Object { $_.context -eq 'fresh-review' -and $_.description -match '^\s*(not applicable|n/a|waived)' })) {
    $problems.Add("fresh-review on $sha is waived, but the PR changes code or skills: get a review.")
}
if ($needsGate) {
    if ($Auto) { $problems.Add('-Auto is for PRs without code: main could move while it waits, and the landed tree would not be the gated one.') }
    if (-not (Test-Status 'local-gate')) { $problems.Add("No local-gate status on $sha.") }
    elseif (@($statuses.statuses) | Where-Object { $_.context -eq 'local-gate' -and ($_.description -notmatch 'docs/verification/|https://github\.com/\S+/actions/runs/\d+' -or $_.description -match '^\s*not applicable') }) {
        # A waiver is the lead's note for PRs without code (AGENTS.md); on code it would skip the gate.
        $problems.Add("local-gate on $sha names no evidence (docs/verification/... or a run URL), but the PR changes code: run the full gate.")
    }
    # The hosted Linux run stands in for Docker, so the ci-known-red label can't excuse it
    # (docs/decisions/2026-12-22-docker-gate-scope.md).
    $dockerPassed = [bool](@($statuses.statuses) | Where-Object { $_.context -eq 'local-gate' -and $_.state -eq 'success' -and $_.description -match '\bDocker passed\b' })
    if (-not $dockerPassed -and (-not $linux -or $linux.conclusion -ne 'SUCCESS')) {
        $problems.Add("linux-viewer is not green on $sha, and local-gate doesn't say that Docker passed.")
    }
    git fetch --quiet origin main $sha
    if ($LASTEXITCODE) { throw 'Could not fetch main and the head.' }
    # The two halves of a gate can be two runs, so a run URL alone doesn't show that both passed.
    $gateText = "$((@($statuses.statuses) | Where-Object { $_.context -eq 'local-gate' -and $_.state -eq 'success' }).description)"
    if ($gateText -notmatch '\bWindows passed\b') { $problems.Add("local-gate on $sha doesn't say that Windows passed.") }
    $scope = @(python (Join-Path $PSScriptRoot 'ci/gate_scope.py') --base origin/main --head $sha)
    if (($LASTEXITCODE -ne 0 -or -not $scope.Count -or $scope[0] -ne 'docker=false') -and -not $dockerPassed) {
        $problems.Add("gate_scope.py asks for Docker on $sha, and local-gate doesn't say that Docker passed.")
    }
    $diff = @(git -c core.quotepath=off diff --name-status --no-renames "$sha...origin/main")
    if ($LASTEXITCODE) { throw 'Could not compare the head with main.' }
    $drift = @(Select-Code $diff)
    if ($drift.Count) { $problems.Add("main has code this head lacks ($($drift.Count) files): merge main in and gate the new head.") }
}
$stacked = gh pr list --repo $Repo --base $headRef --state open --limit 100 --json number,headRefName
if ($LASTEXITCODE) { throw "Could not list the PRs that are based on $headRef." }
@($stacked | ConvertFrom-Json) | ForEach-Object {
    $problems.Add("PR $($_.number) ($($_.headRefName)) is based on $headRef, which is deleted after the merge: give it another base first, gh pr edit $($_.number) --base main.")
}
if (-not $ciOk) {
    $message = (gh api "repos/$Repo/commits/$sha" --jq .commit.message) -join "`n"
    if ($message -match '\[(skip ci|ci skip|no ci|skip actions|actions skip)\]') {
        Write-Warning "The head commit says $($Matches[0]), so GitHub starts no checks on ${sha}: push a commit without it."
    }
}
if ($headRef -like 'claude/*' -and @($pull.labels.name) -notcontains 'lead-grant') {
    # pr_guard.py cannot be trusted for this: a pull request runs its own copy of it.
    @($paths | Where-Object { Test-LeadOnly $_ }) | ForEach-Object { $problems.Add("$_ is lead-owned and the PR has no lead-grant label.") }
}
if ($problems.Count) { $problems | ForEach-Object { Write-Host $_ }; throw "PR $Pr does not meet the merge gate." }
if ($Check) { Write-Host "PR $Pr meets the merge gate at $sha. Nothing was merged."; return }

if ($Auto) {
    gh pr merge $Pr --repo $Repo --merge --match-head-commit $sha --auto
    if ($LASTEXITCODE) { throw 'gh pr merge failed.' }
    Write-Host "PR $Pr will merge at $sha when ci-ok passes."
    return
}
gh pr merge $Pr --repo $Repo --merge --match-head-commit $sha
if ($LASTEXITCODE) { throw 'gh pr merge failed.' }
gh api -X DELETE "repos/$Repo/git/refs/heads/$headRef" | Out-Null
if ($LASTEXITCODE) { Write-Warning "Merged PR $Pr at $sha, but could not delete $headRef."; return }
Write-Host "Merged PR $Pr at $sha and deleted $headRef."
