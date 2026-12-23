#!/bin/sh
# Coloca o LUMNA OS no aparelho (em modo fastboot)
#   ./flash.sh oneplus-fajita test      boot.img vai só pra RAM, nada é gravado
#   ./flash.sh oneplus-fajita slot      grava o boot.img no slot do LUMNA (o que não é o do Android) e liga nele;
#                                       o Android fica intacto. Pode repetir à vontade (ex.: boot de debug).
#   ./flash.sh oneplus-fajita voltar    volta pro slot do Android
#   ./flash.sh oneplus-fajita install   grava boot e rootfs (APAGA O ANDROID)
. "$(dirname "$0")/common.sh"
need fastboot
mode=${2:-test}
[ -f "$OUT/boot.img" ] || die "rode build-boot.sh $DEVICE primeiro"
case $mode in
    test)
        fastboot boot "$OUT/boot.img" ||
            die "o bootloader recusou o boot pela RAM (comum no OnePlus 6/6T). Use: $0 $DEVICE slot" ;;
    slot)
        [ -n "${BOOT_SLOTS:-}" ] || die "$DEVICE_NAME não tem slots A/B"
        atual=$(fastboot getvar current-slot 2>&1 | awk -F': *' '/current-slot/{print $2}')
        case $atual in a) outro=b ;; b) outro=a ;; *) die "não li o slot atual (fastboot getvar current-slot)" ;; esac
        # Qual slot tem o Android? Na 1ª vez é o atual. Depois da 1ª gravação o slot ATIVO já é o do LUMNA: sem este cuidado, gravar de novo
        # escreveria por cima do Android. O registro fica em out/<aparelho>/slot-android.
        if [ -f "$OUT/slot-android" ]; then
            android=$(cat "$OUT/slot-android")
        else
            echo "Não tenho o registro de qual slot tem o Android. O slot ativo agora é o $atual."
            echo "Se o LUMNA nunca foi gravado neste aparelho, o Android está no $atual."
            echo "Se já foi gravado antes, o slot ativo ($atual) é o do LUMNA e o Android está no $outro."
            echo "Em qual slot está o ANDROID? (a ou b; ENTER cancela):"
            read -r android
            case $android in a | b) ;; *) die "cancelado (sem saber o slot do Android não grava)" ;; esac
            echo "$android" > "$OUT/slot-android"
        fi
        if [ "$android" = "$atual" ]; then alvo=$outro; else alvo=$atual; fi
        [ "$alvo" != "$android" ] || die "o slot de destino ($alvo) é o do Android: cancelado"
        echo "Android está no slot $android. O boot.img do LUMNA vai pro slot $alvo (boot_$alvo e dtbo_$alvo são sobrescritos)."
        echo "O Android do slot $android e os seus dados não são tocados. Fez o backup? Digite SIM:"
        read -r ok
        [ "$ok" = SIM ] || die "cancelado"
        fastboot flash "boot_$alvo" "$OUT/boot.img"
        # o dtbo da OnePlus é pro kernel do Android e atrapalha o dtb do mainline
        fastboot erase "dtbo_$alvo"
        fastboot set_active "$alvo"
        fastboot reboot
        echo "Pra voltar ao Android: no fastboot (sudo systemctl reboot bootloader no Arch), rode $0 $DEVICE voltar" ;;
    voltar)
        [ -f "$OUT/slot-android" ] || die "não sei qual era o slot do Android; use fastboot set_active a (ou b)"
        fastboot set_active "$(cat "$OUT/slot-android")"
        fastboot reboot ;;
    install)
        [ -n "${ROOTFS_PARTITION:-}" ] || die "$DEVICE_NAME ainda não tem instalação (só o modo test)"
        [ -f "$OUT/rootfs.img" ] || die "rode build-rootfs.sh $DEVICE primeiro"
        echo "Isto APAGA o Android e todos os dados de $DEVICE_NAME."
        echo "Fez o backup (scripts/backup.sh)? Digite APAGAR para continuar:"
        read -r ok
        [ "$ok" = APAGAR ] || die "cancelado"
        fastboot flash boot "$OUT/boot.img"
        fastboot flash "$ROOTFS_PARTITION" "$OUT/rootfs.img"
        fastboot reboot ;;
    *) die "modo desconhecido: $mode (use test, slot, voltar ou install)" ;;
esac
