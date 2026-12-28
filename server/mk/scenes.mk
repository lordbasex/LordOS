# No scene lists the disks of the machine it runs on (tests/scene_nodisks.js, first in every bundle a scene makes)
test: scene-nodisks-test
scene-nodisks-test:
	@if command -v node >/dev/null 2>&1; then node tests/scene_nodisks_test.mjs; else echo "scene_nodisks_test: skipped: needs node"; fi
.PHONY: scene-nodisks-test
