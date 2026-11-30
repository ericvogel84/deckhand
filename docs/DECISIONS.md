# Decisions (ADR log)

Short records of decisions that shouldn't be re-argued. Newest at the bottom.

## ADR-000: Team setup
- **Decision:** Claude (Claude Code) is tech lead/PM/reviewer. The opencode `coder` agent (see opencode.json) implements tickets, with `senior` as the escalation.
- **Why:** Saves Claude usage for planning and review; the open models are cheap for implementation.
- **Consequence:** Tickets must be self-contained and tests are written before the code.

<!-- ## ADR-001: Stack
- Decision:
- Alternatives considered:
- Why: -->
