# /etc/profile.d/lordos-android.sh — LordOS's adb at the START of PATH (packaging/android-bin/adb: Debian's own, connected
# to LordOS's Android while Settings > Android > Debugging is on).
if [ -d /usr/lib/lordos/android-bin ]; then
    case ":$PATH:" in
        *":/usr/lib/lordos/android-bin:"*) ;;
        *) PATH="/usr/lib/lordos/android-bin${PATH:+:$PATH}"; export PATH ;;
    esac
fi
