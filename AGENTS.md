# Agent rules

- Do not modify the sibling trellis2mlx repository. Use its existing venv and CLI.
- Do not launch inference without explicit authorization; prep, dry-run and reporting are CPU-only.
- Generation is strictly serial through pipeline.py; preserve checkpoints and attempt logs.
- Row 06 may select only facial runs 03–05, after visual review. Body styles cannot win.
- Keep generated artifacts in ignored runs/. Keep source images and their hash manifest tracked.
- Follow README Checks. Use Ruff's 120-column convention.
- Only the Niles lead opens, connects to, drives or closes the Unreal editor, including editor.sh, editor-py and editor-mcp. Workers must not run UnrealEditor or contact its MCP server. Workers may edit scripts and run offline tests with private mocks.
- There is one editor and one MCP listener at 127.0.0.1:8000. Do not open CharacterLab while ue-forest owns that listener.
- Use the content-only CharacterLab.uproject with UE 5.8. Keep fitting head-only, with hair included for option 1.
- Do not change git config or LFS endpoints; the lead configures the local LFS backup before saving UE binary assets.
