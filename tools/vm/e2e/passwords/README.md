# Passwords on a .kdbx: against power cuts, kills and another program

Test only, on a throwaway machine: they make and break file systems on `/dev/sdb`. They drive the session `bea` of `../session.sh`
(`install`, `start bea`) as root, with a vault made there with the password `lordos-prueba-1`, and need Debian's `keepassxc`.

| | |
|---|---|
| `turns.py ROUNDS [SEED]` | the session and `keepassxc-cli` saving `~/Contraseñas/Contraseñas.kdbx` in turns and at once; nothing may be lost |
| `cuts.py FS 0`, then move the vault to `PEN/v.kdbx` in Passwords, then `cuts.py FS N [SEED]` | the disk copied at N random instants while saving; each copy has to open with everything answered as saved. With a fourth argument it makes the disk again with another FS (ext4, vfat, exfat, btrfs) and puts the vault back |
| `kills.py N [SEED]` | `lord-vault`, `lord-server` or both killed while saving |
