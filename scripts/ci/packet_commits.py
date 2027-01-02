#!/usr/bin/env python3
"""Before a packet joins a batch: does its branch bring commits of other packets? (AGENTS.md, "Keeping PRs from colliding")

    git fetch origin
    python scripts/ci/packet_commits.py claude/<task> [--task <TASK-ID>] [--prs]

Lists the commits that origin/main lacks, grouped by their "Task:" line. It changes nothing and doesn't fetch.
Exit code 0: only the branch's own task. 1: also other tasks, commits that name none, or, with --prs, another open
pull request. 2: it could not tell, also when --prs gets no answer from GitHub and nothing else was found.
The own task is the one whose queue row names the branch, or whose ID begins the branch name; --task says it outright.
--prs also names the open pull requests of the other tasks, and those whose newest commit is on the branch. Without it,
branches stacked within one task look like one.
It needs PyYAML, as pr_guard.py does.
"""
import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import pr_guard  # noqa: E402

# Not Git's own trailers: it overlooks a "Task:" line that isn't in the last paragraph, and sessions write those.
TASK = re.compile(r"^Task:(.*)$", re.M)
TASK_ID = re.compile(r"\b(?=[0-9-]*[A-Z])[A-Z0-9][A-Z0-9-]*\b")  # a line may name several
NONE = "(no Task: line)"


def commits_by_task(base, head):
    """{task: ["<short SHA> <subject>", ...]}, newest first."""
    found = {}
    for record in pr_guard.git("log", "--no-merges", "--format=%h%x1f%s%x1f%B%x1e", f"{base}..{head}").split("\x1e"):
        if record.strip():
            sha, subject, message = record.strip("\n").split("\x1f", 2)
            for task in dict.fromkeys(TASK_ID.findall(" ".join(TASK.findall(message)))) or [NONE]:
                found.setdefault(task, []).append(f"{sha} {subject}")
    return found


def named_after(branch, task):
    return pr_guard.owns_row(branch.split("/", 1)[-1], {"id": task})  # without claude/ or lead/


def own_task(branch, tasks, rows):
    """The task of the branch: the one whose queue row names it, else the longest ID that the branch name begins with."""
    named = [task for task, row in rows.items() if row.get("branch") == branch]
    return max([task for task in tasks if task in named] or named or [task for task in tasks if named_after(branch, task)],
               key=len, default=None)


def open_pulls():
    """Open pull requests, or None when GitHub doesn't answer."""
    try:
        out = subprocess.run(["gh", "pr", "list", "--state", "open", "--limit", "200", "--json", "number,headRefName,headRefOid"],
                             check=True, capture_output=True, text=True, encoding="utf-8", timeout=60).stdout
        return json.loads(out)
    except (OSError, subprocess.SubprocessError, ValueError):
        return None


def report(branch, task=None, prs=False):
    base, head = "refs/remotes/origin/main", f"refs/remotes/origin/{branch}"
    found = commits_by_task(base, head)
    rows = {row["id"]: row for row in pr_guard.parse_queue(pr_guard.show_queue(head) or "{}").get("tasks") or []}
    own = task or own_task(branch, found, rows)
    others = [name for name in found if name != own]
    pulls = open_pulls() if prs else []
    commits = set(pr_guard.git("rev-list", f"{base}..{head}").split())
    inside = [pull for pull in pulls or [] if pull["headRefName"] != branch and pull["headRefOid"] in commits]
    for name in sorted(found, key=lambda name: (name != own, name)):
        print(f"{name}{' (its own)' if name == own else ''}: {len(found[name])}")
        print("".join(f"  {line}\n" for line in found[name]), end="")
    if pulls is None:
        print("GitHub didn't list the pull requests.")
    for pull in inside:
        print(f"{branch} contains the open PR {pull['number']} ({pull['headRefName']})")
    if not others:
        print(f"{branch}: " + (f"only its own task, {own}" if found else "nothing that main lacks"))
        return 1 if inside else 2 if pulls is None else 0
    if not own:
        print("No task fits the branch name; name its own with --task.")
    for name in others:
        numbers = sorted(pull["number"] for pull in pulls or [] if pull["headRefName"] != branch
                         and own_task(pull["headRefName"], [name], rows) == name)
        print(f"{branch} also brings {name}, commits: {len(found[name])}" + "".join(f", PR {number}" for number in numbers))
    return 1


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("branch", help="the packet's branch on origin, such as claude/a7a")
    parser.add_argument("--task", help="the branch's own task, when its name doesn't say")
    parser.add_argument("--prs", action="store_true", help="also name open pull requests that the branch contains")
    args = parser.parse_args(argv)
    try:
        return report(args.branch.removeprefix("origin/"), args.task, args.prs)
    except subprocess.CalledProcessError as error:
        print(f"packet_commits: {(error.stderr or str(error)).strip()}", file=sys.stderr)
    except Exception as error:  # 1 means "other tasks", so nothing else may end with it
        print(f"packet_commits: {error!r}", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.stdout.reconfigure(errors="replace")
    sys.exit(main())
