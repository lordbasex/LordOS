#!/bin/bash
# q.sh SESSION cmd...  — short forms over qa_session.py
S=$1; shift
Q="python3 $(dirname "$0")/qa_session.py $S"
case "$1" in
  tree) $Q call read_window "{\"window_id\":\"${2:-}\"}" ;;
  find) $Q call find "{\"window_id\":\"${3:-}\",\"query\":\"$2\"}" ;;
  clickref) $Q call computer "{\"action\":\"left_click\",\"ref\":\"$2\"}" ;;
  # clicktext REGEX [window]: the agent's click on the first node whose line matches REGEX
  clicktext) R=$($Q call read_window "{\"window_id\":\"${3:-}\"}" | grep -E -m1 "$2" | grep -o 'ref_[0-9]*' | head -1); [ -n "$R" ] && $Q call computer "{\"action\":\"left_click\",\"ref\":\"$R\"}" || echo "NO MATCH $2" ;;
  rclicktext) R=$($Q call read_window "{\"window_id\":\"${3:-}\"}" | grep -E -m1 "$2" | grep -o 'ref_[0-9]*' | head -1); [ -n "$R" ] && $Q call computer "{\"action\":\"right_click\",\"ref\":\"$R\"}" || echo "NO MATCH $2" ;;
  click) $Q call computer "{\"action\":\"left_click\",\"coordinate\":[$2,$3]}" ;;
  key) $Q call computer "{\"action\":\"key\",\"text\":\"$2\"}" ;;
  typ) $Q call computer "{\"action\":\"type\",\"text\":\"$2\"}" ;;
  scroll) $Q call computer "{\"action\":\"scroll\",\"coordinate\":[$2,$3],\"scroll_direction\":\"${4:-down}\",\"scroll_amount\":${5:-5}}" ;;
  shot) $Q shot "$2" '{}' | tail -1 ;;
  pclick) $Q click "$2" "${3:-}" ;;
  wheel) $Q hook "ptr $2 $3; wheel $4" ;;
  real) $Q real "$2" ;;
  *) $Q "$@" ;;
esac
