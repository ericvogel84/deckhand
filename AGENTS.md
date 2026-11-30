# AGENTS.md — project rules (read by both the tech lead and the developer)

## Project
<!-- One paragraph: what this is, who it's for. Filled in at /kickoff. Full detail: docs/BRIEF.md -->
TBD

## Stack
<!-- e.g. Python 3.12, FastAPI, SQLite, pytest. Reasons: docs/DECISIONS.md -->
TBD

## Commands
| Purpose | Command |
|---|---|
| Install deps | TBD |
| Run tests | TBD |
| Lint / typecheck | TBD |
| Run the app | TBD |

## Layout
<!-- Main folders and what lives where. -->
- `tests/` — acceptance and unit tests (written by the tech lead)
- `docs/` — brief, plan, decisions
- `tasks/` — one file per ticket

## Conventions
- Small, readable functions; clear names over comments.
- Handle errors explicitly; never swallow exceptions silently.
- No secrets in code. Configuration comes from environment variables (see `.env.example`).
- Prefer the standard library and the existing dependencies. New dependencies need a reason.

## Team roles
- **Tech lead (Claude):** plans, writes tickets and tests, reviews, commits. Owns `docs/`, `tasks/`, `tests/`, and the config files.
- **Developer (opencode agent):** implements one ticket at a time.

### Rules for the developer
1. Read the ticket fully, and stay inside its scope.
2. Never edit tests, docs, tasks, STATUS.md, AGENTS.md, CLAUDE.md, opencode.json, or `.env*`.
3. Never commit, push, or rewrite git history.
4. Never hard-code results to satisfy a test; implement the real behavior.
5. Run the test command before finishing, and end with the `## Report` block the ticket asks for.
