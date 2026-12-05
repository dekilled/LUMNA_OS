#!/usr/bin/env bash
# Spike do dock (Fase 2): liga o desktop mode do AOSP e mostra o que o sistema vê do monitor.
# Uso: com o celular em modo depuração USB e o monitor no adaptador USB-C → HDMI:
#   droid/scripts/dock-spike.sh        # liga as opções e mostra os displays
#   droid/scripts/dock-spike.sh off    # desliga tudo
set -euo pipefail
command -v adb >/dev/null || { echo "adb não encontrado (instale android-tools)"; exit 1; }
adb get-state >/dev/null || { echo "Nenhum aparelho autorizado no adb"; exit 1; }

if [ "${1:-on}" = "off" ]; then
  v=0
else
  v=1
fi
adb shell settings put global force_desktop_mode_on_external_displays "$v"
adb shell settings put global enable_freeform_support "$v"
adb shell settings put global force_resizable_activities "$v"
echo "Opções de desktop mode = $v. Freeform só pega depois de reiniciar: adb reboot"

echo; echo "== Displays que o sistema enxerga =="
adb shell dumpsys display | grep -E "Display [0-9]+:|mDisplayInfos|DisplayDeviceInfo|FLAG_PRESENTATION|PRESENTATION" || true
echo; echo "== Launchers SECONDARY_HOME registrados =="
adb shell cmd package query-activities --brief -a android.intent.action.MAIN -c android.intent.category.SECONDARY_HOME || true
