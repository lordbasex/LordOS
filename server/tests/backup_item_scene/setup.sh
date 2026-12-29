#!/bin/sh
# The statuses that the scene shows (driver.js), where lord.fs can read them: `setup.sh HOME`
cp "$(dirname "$0")/../fixtures/backup-status-jobs.json" "$1/"
