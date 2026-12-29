#!/bin/sh
# setup.sh HOME — nothing but a program that asks for a password
mkdir -p "$1/bin" "$1/Proyectos/Sitio web" "$1/Proyectos/Facturas"
# what asks for a password, as ssh does: the program's name and its arguments are ssh's, and the password it gets goes to a file
cat >"$1/bin/ask" <<'END'
exec 3>>"$HOME/got"
read -rs -p "$0's password: " p; echo; echo "$p" >&3
echo "Welcome to web-01"; sleep ${ASK_SLEEP:-600}
END
cat >"$1/bin/go" <<'END'
#!/bin/bash
cd "$HOME/bin" && cp ask "$1" && exec -a ssh bash "$1"
END
chmod 755 "$1/bin/go"
printf 'PS1="ana@laptop:~$ "\n' >"$1/.bashrc"; cp "$1/.bashrc" "$1/.bash_profile"
