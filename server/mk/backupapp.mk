# Backups' window with jobs (apps/backup; tests/backup_window_scene.mjs, docs/BACKUP-JOBS.md 16.5) over every state of
# tests/fixtures/backup-status-jobs.json. Its other scenes and the model's test are in tests/run_suites.sh.
test: backup-window-scene
backup-window-scene:
	@if command -v node >/dev/null 2>&1 && [ -d ../node_modules/esbuild ]; then node tests/textfield_menu_test.mjs backup_window_scene.mjs; else echo "backup_window_scene: skipped: needs node and npm install"; fi
.PHONY: backup-window-scene
