#!/bin/sh
# setup.sh HOME — tests/app_scene_headless.sh greeter_scene: the computer's language the made-up lord-sessiond reports
# (GREETER_LANG, default pt_BR.UTF-8). The runner writes the screen's saved language itself (its 4th argument), the way
# an older version left it: {"language": "en"} and no pick.
printf '%s\n' "${GREETER_LANG:-pt_BR.UTF-8}" > "$1/scene-lang"
