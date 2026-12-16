# Phosphor architecture documentation

This directory is the single home for architecture documents and architecture decision records (ADRs). It does not
replace the existing audit (`audit/AUDYT-phosphor-idf.md`, the post-ESP-IDF-migration audit in Polish, whose findings
and fixes stay authoritative for the areas it covers) or the theme design sources (`design/themes/`).

`docs/` is the web installer published to GitHub Pages and must not hold architecture documents.

## Contents

| Document | Purpose |
|---|---|
| [adr/0001-lvgl9-unified-gui.md](adr/0001-lvgl9-unified-gui.md) | Decision: one LVGL 9 GUI on native ESP-IDF 6.1, U8g2 removed, themes as style data |
| [gui-lvgl/01-audit.md](gui-lvgl/01-audit.md) | Audit of the current presentation subsystem, technical debt, boundary violations |
| [gui-lvgl/02-target-architecture.md](gui-lvgl/02-target-architecture.md) | Target layers, dependency rules, directory layout, contracts, concurrency, ownership, lifecycle, themes and effects |
| [gui-lvgl/03-migration-roadmap.md](gui-lvgl/03-migration-roadmap.md) | Staged migration, continue and closure gates, test and hardware validation plan |
| [power-management.md](power-management.md) | Current power management: screen power, night light sleep, low-battery cut-off, charge inference, power log, time zone, their HTTP/NVS contracts |
| [gui-lvgl/04-claude-code-execution-prompt.md](gui-lvgl/04-claude-code-execution-prompt.md) | Self-contained prompt for a Claude Code session that starts the implementation |

## Rules for these documents

- The repository code is the source of truth. Every claim about current code cites a file and, where useful, a line.
- Evidence is labelled: **[CODE]** traced in the source, **[HOST]** executed on a host, **[HW]** measured on the board,
  **[HYPOTHESIS]** plausible but not reproduced. Nothing in `gui-lvgl/` was built, run or measured when it was written
  (2026-12-16, base commit `d49e57c`); it is a code-reading audit and a design.
- When the implementation diverges from a design document, update the document in the same pull request.
- New architecture decisions get a numbered ADR in `adr/`.
