#!/bin/zsh
# Launch the original game (the oracle) under Wine Stable, from its own folder so its relative reads
# (aiprefs.txt, Civilwar.ini) resolve. The paths are this machine's; setup: docs/oracle/setup.md.
# Extra arguments are passed to Cwg2.exe.
export WINEPREFIX="$HOME/.wine-cwg2-whq"
cd "$WINEPREFIX/drive_c/game" || exit 1
exec "$HOME/oracle-wine/Wine Stable.app/Contents/Resources/wine/bin/wine" Cwg2.exe "$@"
