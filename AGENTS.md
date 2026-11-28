# Agent rules

- Do not modify the sibling trellis2mlx repository. Use its existing venv and CLI.
- Do not launch inference without explicit authorization; prep, dry-run and reporting are CPU-only.
- Generation is strictly serial through pipeline.py; preserve checkpoints and attempt logs.
- Row 06 may select only facial runs 03–05, after visual review. Body styles cannot win.
- Keep generated artifacts in ignored runs/. Keep source images and their hash manifest tracked.
- Follow README Checks. Use Ruff's 120-column convention.
- UE editor/MCP work belongs to the later phase; coordinate editor ownership with the lead.
