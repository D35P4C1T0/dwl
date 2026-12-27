# Working on this dwl fork

The owner directs scope. The Codex lead in the primary checkout owns integration. Each Gemini thread owns **one assigned task ID**, regardless of model. A thread has no access to another thread's conversation by default. Put durable decisions and results in Git.

## Start here

1. Read your card in [TASKS.md](TASKS.md), the relevant [milestone](PLAN.md), [architecture](ARCHITECTURE.md), [decisions](DECISIONS.md), and [test instructions](TESTING.md). [THREADS.md](THREADS.md) contains launch prompts and the handoff procedure.
2. Run `git status -sb`, `git worktree list`, `git log -3 --oneline` and `git rev-parse HEAD`. Record the original base SHA. Check the task's prerequisite files exist. Never assume a new thread received local commits.
3. Workers use a separate T3 worktree based on **local develop**. If in the primary checkout, on main/develop, missing the agreed base, or sharing another worker's edits, report the mismatch before writing. A clean detached worktree may use `git switch -c task/<ID>`. Keep an existing dedicated T3 branch. Do not create additional worktrees.
4. Work only inside the card's write scope. Read any relevant source. If shared changes are needed, describe the smallest proposed signature, ownership, failure behavior, and caller in the handoff. Continue independent work. Do not silently expand scope or start the next card.
5. Test the actual change, inspect the diff, stage explicit paths, and commit locally with the ID in the subject. Return the handoff from THREADS.md. No push, merge, history rewrite, package installation, or further delegation unless explicitly requested.

## Engineering rules

- Follow nearby C style, tabs, explicit lifetimes, and existing warning flags. Keep behavior changes separate from mechanical extraction. Preserve licenses and credit adapted patches with revision and source.
- Work against the pinned wlroots headers. Check event payloads in that revision. Track creation, invalidation, listener removal, timer cancellation, buffer release and destruction together. A client can disappear during a callback.
- Keep layout math independent of wlroots when possible. Route geometry through transactions. Validate tag masks and signed dimensions before shifts and arithmetic. Never put raw object pointers in durable state or IPC.
- Respect session lock, exclusive input, popup and fullscreen semantics. No real desktop takeover during tests. Never kill unrelated processes or mutate the user's config, private library prefix, or global environment.
- Keep local `config.h`, binaries, generated headers and test logs out of commits. Use private temporary directories. Avoid unrelated formatting and new dependencies without a recorded decision.
- Lead owns shared headers, build entry points, protocols, defaults, coordination documents and changes to the current monolith unless a card grants a specific exception. Workers place proposals in their assigned files. Only the lead updates the board.

## Lead responsibilities

Record assignments by ID, base and branch when known. Review against the task's acceptance tests, inspect the full branch diff, reproduce results, and resolve shared interfaces before integration. Keep the fork buildable between changes. Use [THREADS.md](THREADS.md) when resuming in a fresh lead thread.
