# LUMNA Droid OS

LUMNA sobre Android: uma ROM baseada em LineageOS com **modo dock** (desktop no monitor externo,
no estilo do Samsung DeX). Alvo inicial: **Galaxy Note 10+ Exynos** (SM-N975F, `d2s`).

Plano e viabilidade: [docs/DROID.md](../docs/DROID.md).

## Estado

- [ ] Fase 0: reconhecimento do aparelho ([docs/FASE0.md](docs/FASE0.md))
- [ ] Fase 1: Lineage rodando no `d2s` ([docs/CHECKLIST.md](docs/CHECKLIST.md))
- [ ] Fase 2: spike do dock (`scripts/dock-spike.sh`)
- [~] Fase 3: launcher **LUMNA Desktop** em `launcher/` (escrito, ainda sem teste em aparelho)
- [ ] Fase 4: ROM com `vendor/lumna`

## Launcher (`launcher/`)

App Kotlin (sem dependências, minSdk 30) que faz duas coisas:

- **`HomeActivity`**: launcher HOME da tela do celular. Sem monitor, grade de apps do modo atual.
  Docado, mostra só o status e a troca de modo.
- **`DesktopActivity`**: `SECONDARY_HOME`, aparece no monitor do dock. Topbar (modos e relógio),
  área central e dock com apps fixados. **Super+Tab** troca de modo. Pressão longa no ícone fixa
  ou desafixa. Os apps abrem no mesmo display (`setLaunchDisplayId`), e em janela flutuante quando o
  desktop mode do sistema está ligado.

Lógica testável sem aparelho: `Modes.kt` (modos e filtro por categoria) e `DockPolicy.kt`
(decide se está docado). Testes em `app/src/test`.

Build: o CI (`.github/workflows/droid.yml`) roda os testes e gera o APK debug. Local, com o
Android SDK instalado: `cd droid/launcher && ./gradlew testDebugUnitTest assembleDebug`.

### Ainda falta

- Trackpad e teclado na tela do celular quando docado.
- Lista de janelas abertas no dock e barra de título com fechar/minimizar (depende do desktop
  mode do sistema; na ROM, Fase 4).
- Telas de Gaming/Mídia além do filtro por categoria (Moonlight, Jellyfin).
- Emma.
- Visual completo de `docs/VISUAL.md` (ícones de traço, Nunito, wallpaper).
