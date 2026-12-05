# Fase 0 e 1: backup e primeiro flash

> Confira cada passo na wiki do LineageOS e na página do `d2s` antes de rodar. Comandos mudam
> entre versões, e um erro no EFS (IMEI/modem) é difícil de desfazer.

## 1. Coletar informações (sem risco)

No Android atual, com depuração USB ligada:

```sh
adb shell getprop ro.product.model          # esperado: SM-N975F
adb shell getprop ro.boot.bootloader        # versão do bootloader (a "revisão" N975FXXU...)
adb shell getprop ro.build.version.release  # Android atual
adb shell getprop ro.boot.em.status         # 0x0 = Knox intacto, 0x1 = queimado
```

Me mande a saída: ela decide qual build serve.

## 2. Backup (antes de qualquer flash)

1. **Firmware stock** completo (Frija/SamFW), para voltar com o Odin se algo der errado.
2. **EFS** (IMEI, modem, sensores): pelo recovery (TWRP, opção EFS) ou com root:
   `dd if=/dev/block/by-name/efs of=/sdcard/efs.img`. Copie para o PC e confira o tamanho.
3. Fotos e dados: o flash apaga tudo.

Guarde em `droid/backup/` (já está no `.gitignore`: nunca suba EFS no repositório).

## 3. Flash do Lineage (quando houver build para o `d2s`)

Resumo: destravar o OEM no menu de desenvolvedor → modo download → flashar o recovery com
Odin/Heimdall → recovery → `adb sideload` do zip do Lineage (e dos GApps, se quiser). O passo a
passo oficial do aparelho na wiki manda: siga ele, não este resumo.

## 4. Depois do primeiro boot

1. Preencher `CHECKLIST.md`.
2. Rodar `droid/scripts/dock-spike.sh` com o monitor ligado.
3. Instalar o APK do launcher (CI do GitHub gera em *Actions → LUMNA Droid Launcher*):
   `adb install -r app-debug.apk`
4. Em *Configurações → Apps → Apps padrão → Home*, escolher **LUMNA Desktop**.
