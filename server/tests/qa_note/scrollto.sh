#!/bin/bash
# scrollto.sh REGEX [dir]: wheel the message list (as the person) until a row matches
q=$(dirname "$0")/q.sh
for i in $(seq 1 40); do $q m1 tree | grep -a -qE "$1" && { echo "visible after $i"; exit 0; }; $q m1 hook "ptr 430 480; ptr 440 500; wheel ${2:--3}; wheel ${2:--3}; wheel ${2:--3}" >/dev/null; sleep 0.4; done; echo "NOT FOUND $1"; exit 1
