# Running parallel threads

## Coordination

Wave 0 and the initial Wave 1 cards are integrated. Check TASKS.md before sending assignments. The owner has authorized the lead to coordinate the three existing threads directly. Keep each isolated directory, check cleanliness, then create a fresh task branch at the assigned local commit. Preserve previous branches. Read the resulting commits and review them in the primary checkout. The prompts below are historical.

## Wave 1 archive

Use one fresh T3 worktree per Gemini thread based on the latest **local develop** containing decisions D09–D11. Copy one prompt per thread.

- **A** — Read AGENTS.md and TASKS.md. Take A1 only, implement and test the pure view selection module under D09, commit locally and return the THREADS.md handoff.
- **B** — Read AGENTS.md and TASKS.md. Take B1 only, implement and test the presentation statistics module under D10, commit locally and return the THREADS.md handoff.
- **C** — Read AGENTS.md and TASKS.md. Take C1 only, implement and verify the isolated build matrix under D11, commit locally and return the THREADS.md handoff.

The lead owns L1. Wave 0 is complete. Its prompts below are historical.

## Wave 0 archive

In T3, open three Gemini threads in this project, each in **its own worktree** based on **local develop**, on this machine. Choose the local branch explicitly. GitHub main lacks the port and these instructions. If the UI only offers remote branches, use a local commit as the base where supported or have the lead resolve the base before editing. Do not start multiple threads in the same checkout.

Use one prompt per thread. Opening a thread is the assignment. Tell the lead which IDs are active so it can record them. Do not assign the same ID twice. The lead can work on L0 concurrently.

### Gemini A — Window management

> Take A0 only. Read AGENTS.md and TASKS.md in this worktree and follow their startup checks. Design the per-output tag model and implement the standalone tested C model specified on A0. Keep it independent of the compositor. Commit locally and return the THREADS.md handoff with base and head SHAs.

### Gemini B — Rendering

> Take B0 only. Read AGENTS.md and TASKS.md in this worktree and follow their startup checks. Audit the pinned wlroots renderer, verify SceneFX compatibility from evidence, and build the isolated timing prototype on B0. Leave the live renderer alone. Commit locally and return the THREADS.md handoff with base and head SHAs.

### Gemini C — Build and tests

> Take C0 only. Read AGENTS.md and TASKS.md in this worktree and follow their startup checks. Build the isolated headless smoke test on C0, demonstrate both success and failure cleanup, and document the proposed make target. Commit locally and return the THREADS.md handoff with base and head SHAs.

### Codex lead — This thread or a replacement

> Act as integration lead for the dwl fork on local develop. Read AGENTS.md, TASKS.md, THREADS.md, PLAN.md, ARCHITECTURE.md, DECISIONS.md and TESTING.md. Check Git state and supplied handoffs. Record active assignments, perform the next unblocked lead task, review returned commits, and keep the board current. Leave other worktrees alone. Do not push or launch more agents unless requested.

### Later assignments

> Take task <ID> only from TASKS.md at local develop commit <SHA>. Follow AGENTS.md and the card's write scope, verify dependencies, implement and test the deliverables, commit locally, and return the THREADS.md handoff. Report any interface needs without editing shared files.

Replace the placeholders before sending. Start a fresh worktree at the new base for a new card. A continuing conversation still needs the latest integrated files.

## Worker handoff

Paste this completed block back to the lead. A branch and commit on the same local repository are sufficient. Keep the branch available until integration. No transcript is required.

```text
Task / status (ready for review or blocked)
Branch / original base SHA / head SHA
Files and behavior changed
Commands run and results, including failure cases
Skipped checks and reasons
Interface requests, assumptions and unresolved risks
Suggested next step
```

For a blocker, include the failing command and relevant error. For a reviewer, give the original card, base, head, and known concerns in a separate read-only thread. Request findings by severity, file and line, reproduction, and missing tests. Reviewers leave fixes to the assigned worker.

## Lead integration loop

1. Record the ID, branch, and base on the board. Verify the commit is locally reachable with `git cat-file -e <head>^{commit}`. If absent, get a reachable commit or complete patch. Never merge a summary.
2. Inspect `git log --oneline <base>..<head>`, `git diff --stat <base> <head>`, and the full diff. Check that the base is an ancestor, the change stays in scope, and no unrelated commits came along.
3. Reproduce the card's checks in isolation. Review lifetimes, invalid input, lock behavior and failure cleanup. Ask for focused changes on the same branch if needed.
4. Integrate reviewed commits on a clean develop branch in dependency order. Prefer cherry-picking the explicit task commits with provenance. Do not blindly merge stale shared files. Re-run affected tests and both builds after integration.
5. Record integrated SHAs, evidence, remaining risks, and new decisions. Advance only cards with satisfied dependencies. Keep main as the release branch. Publishing is a separate owner decision.

Threads do not automatically notify each other or continuously watch branches. The owner can simply send the lead “Review A0 on branch X at SHA Y” with the handoff when ready.

## Wave 1 integration

Run `tests/matrix/ci.sh HEAD` against a committed tree. The [matrix guide](tests/matrix/README.md) describes the four clean lanes. An invalid revision must fail before building. `make check-unit` covers master-width rounding, tag history (203 checks), and presentation statistics (512 checks). `make check` also exercises launcher selection with stub executables and the native client lifecycle.

The lead verified the integrated compositor on a private headless Pixman display using a temporary virtual keyboard client. Alt+2, Alt+Ctrl+3, Alt+0, Alt+Tab twice, then Alt+1 produced masks 2, 6, 511, 6, 511, 1 with the default nine tags. This was a manual integration check. Retain the sequence as a regression case for a future automated input fixture.

In debug mode, output reports include presented and discarded event counts and the last 256 valid presentation intervals (p50/p95/p99 in nanoseconds). A headless run emitted presentation data on shutdown. Intervals include idle time and are neither GPU render duration nor input latency. Real VRR hardware remains untested.
