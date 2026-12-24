#!/bin/bash
# PORTMASTER: trialsfrontier.zip, Trials Frontier.sh
XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}
if [ -d "/opt/system/Tools/PortMaster/" ]; then controlfolder="/opt/system/Tools/PortMaster"
elif [ -d "/opt/tools/PortMaster/" ]; then controlfolder="/opt/tools/PortMaster"
elif [ -d "$XDG_DATA_HOME/PortMaster/" ]; then controlfolder="$XDG_DATA_HOME/PortMaster"
else controlfolder="/roms/ports/PortMaster"; fi
source $controlfolder/control.txt
[ -f "${controlfolder}/mod_${CFW_NAME}.txt" ] && source "${controlfolder}/mod_${CFW_NAME}.txt"
get_controls

GAMEDIR="/$directory/ports/trialsfrontier"
cd "$GAMEDIR" || exit 1
> "$GAMEDIR/log.txt" && exec > >(tee "$GAMEDIR/log.txt") 2>&1

die() { pm_message "$1"; echo "$1"; sleep 8; pm_finish; exit 1; }
[ "$(uname -m)" = aarch64 ] || die "Port ini butuh sistem 64-bit ARM."

APK=$(ls -1t "$GAMEDIR"/gamedata/*.apk 2>/dev/null | head -1)
OBB=$(ls -1t "$GAMEDIR"/gamedata/*.obb 2>/dev/null | head -1)
if [ -n "$APK" ] && [ -n "$OBB" ] && { [ ! -f .setup_ok ] || [ "$APK" -nt .setup_ok ] || [ "$OBB" -nt .setup_ok ]; }; then
  pm_message "Menyiapkan file game, tunggu sebentar..."
  rm -rf .setup_ok .x gamelib apk; mkdir -p .x gamelib apk save
  unzip -o -q "$APK" 'lib/arm64-v8a/*.so' -d .x && mv .x/lib/arm64-v8a/*.so gamelib/ || die "APK rusak atau tidak ada arm64."
  unzip -o -q "$APK" 'assets/fonts/*' -d apk || die "Font tidak ada di APK."
  unzip -o -q "$OBB" -d save || die "OBB rusak atau kartu penuh."
  rm -rf .x; touch .setup_ok; sync
fi
[ -f .setup_ok ] || die "Taruh APK dan OBB di ports/trialsfrontier/gamedata dulu."

export SDL_GAMECONTROLLERCONFIG="${SDL_GAMECONTROLLERCONFIG:-$sdl_controllerconfig}"
[ -f port.env ] && source ./port.env

$ESUDO chmod +x ./tfhost
$GPTOKEYB "tfhost" -c "$GAMEDIR/trialsfrontier.gptk" &
pm_platform_helper "$GAMEDIR/tfhost"
./tfhost "$GAMEDIR"
echo "selesai ($?)"
pm_finish
