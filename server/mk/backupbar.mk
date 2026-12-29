# Backups' menu bar item and notices with several jobs (sdk/backupjobsmodel.js, docs/BACKUP-JOBS.md 7.3)
test: backup-jobs-model-test
backup-jobs-model-test:
	@if command -v node >/dev/null 2>&1; then node tests/backup_jobs_model_test.mjs; else echo "backup_jobs_model_test: skipped: needs node"; fi
.PHONY: backup-jobs-model-test
