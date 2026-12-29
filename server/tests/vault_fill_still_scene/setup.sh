#!/bin/sh
# setup.sh HOME — vault_fill_scene's three made-up vaults, and what stops and wakes the lord-vaults of the lord-server the Terminal is in, and no other
"$(dirname "$0")/../vault_fill_scene/setup.sh" "$1" || exit 1
cat >"$1/bin/vaults" <<'END'
#!/bin/bash
# vaults STOP|CONT, typed in the Terminal: its shell's parent is lord-server
up=$(ps -o ppid= -p "$PPID" | tr -d ' ')
[ "$(ps -o comm= -p "$up")" = lord-server ] || { echo "not under lord-server"; exit 1; }
n=0; for p in $(pgrep -P "$up" -x lord-vault); do kill "-$1" "$p" && n=$((n + 1)); done
echo "$1 $n" >>"$HOME/vaults"
END
chmod 755 "$1/bin/vaults"
