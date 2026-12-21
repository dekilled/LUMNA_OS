# Plano guardado: base CachyOS e kernel próprio

Escrito em 2026-12-20 a pedido do Eric, **guardado para depois** (2026-12-21: antes vêm as pontas soltas, ver `docs/areas/PONTAS-SOLTAS.md`).
Nada disto foi feito: é só o levantamento. Os tempos são estimativas da Claudia; o gargalo é o Eric dar o boot (não há KVM nos chats).

## A ideia

CachyOS = Arch + repositórios próprios (pacotes recompilados por nível de CPU) + kernel próprio + ajustes de sistema. O LUMNA já usa pacman, archiso, o
`[lumna]` e Btrfs + GRUB: migrar é trocar a **fonte** dos pacotes e do kernel, não reescrever o sistema.

## Fatos do CachyOS (pesquisa de 2026-12-20; o que não foi verificado está marcado)

- Repositórios `[cachyos]` (genérico), v3, v4 e znver4; o script `cachyos-repo.sh` (do `cachyos-repo.tar.xz`) detecta a CPU e faz backup do `pacman.conf`;
  `--remove` volta, mas depois é preciso reinstalar o pacman do Arch. https://wiki.cachyos.org/features/optimized_repos e
  https://wiki.cachyos.org/cachyos_repositories/how_to_add_cachyos_repo/
- Kernel `linux-cachyos`: EEVDF + BORE, Clang ThinLTO e AutoFDO, sched-ext (`scx-scheds`); variantes bore, eevdf, rt-bore, server, deckify, bmq.
  As fontes divergem em quais têm sched-ext: conferir o PKGBUILD. https://www.github.com/CachyOS/linux-cachyos
- ISO deles: CachyOS-Live-ISO (`buildiso.sh`, archiso). Docker Hub: `cachyos/cachyos`, `-v3`, `-v4` (tags não confirmadas).
- **Não verificado:** nomes dos pacotes NVIDIA que casam com o `linux-cachyos`; o atraso do CachyOS para recompilar depois do Arch; regras de marca
  para redistribuir uma ISO.

## O que muda no código do LUMNA

| Onde | Problema | Conserto |
|---|---|---|
| `session/lumna-install` (~240-251) | nome do kernel fixo: `vmlinuz-linux`, `linux.preset`, `initramfs-linux.img` | descobrir o nome do kernel |
| `packages/lumna-boot/lumna-boot.hook` | só observa `linux`, `-lts`, `-zen`, `-hardened` | incluir `linux-cachyos*` (senão repete o menu sem entrada de 15/11) |
| `gravity/servicos/loja_hw.c` | só conhece 4 kernels; NVIDIA pré-compilada só serve ao `linux` | reconhecer o kernel Cachy e as regras da NVIDIA dele, com testes |
| `iso/builder/Dockerfile`, `iso/build.sh` | `archlinux:latest` e `releng` | container CachyOS e `pacman.conf` do perfil com os repositórios Cachy |
| `iso/packages.x86_64` | só pacotes do Arch | chaveiro e mirrorlist do Cachy, kernel novo |
| `.github/workflows/iso.yml`, `scripts/publica-repo.sh` | compilam o `[lumna]` no Arch | compilar no container CachyOS (os `soname` têm que casar com o PC instalado) |
| `session/pacotes-base.txt` | `linux-*` já cobre o kernel | acrescentar chaveiro e mirrorlist do Cachy |
| `session/lumna-pkg` | simula atualizações contra o resto do sistema | retestar com os repositórios v3 |

O **celular não é afetado**: o OnePlus 6T roda Arch Linux ARM com kernel mainline sdm845 (aarch64) e o CachyOS só existe para x86-64.

## Três níveis

1. Kernel e repositório CachyOS no Arch atual (menor risco; o `linux` fica de plano B no GRUB).
2. Repositórios v3 (todo o sistema recompilado): exige CPU com AVX2 (Haswell/Zen 1 em diante); a ISO deixa de bootar em PC antigo.
3. Kernel próprio (`linux-lumna`, derivado do PKGBUILD aberto do `linux-cachyos`).

## Fases e tempo (estimativa)

| Fase | O quê | Tempo |
|---|---|---|
| 0 | decisões (perguntas abaixo) | 1 conversa |
| 1 | no PC do Eric: `[cachyos]` + `linux-cachyos` ao lado do `linux`, medir jogos antes e depois | 1 a 2 dias |
| 2 | ajustes no código (tabela acima), com controle negativo | 2 a 4 dias de trabalho |
| 3 | ISO e CI (3 a 6 rodadas de 45 a 90 min), instalar numa VM | 3 a 5 dias corridos |
| 4 | repositórios v3, retestar `lumna-pkg` e desempenho | 1 a 2 dias |
| 5 | kernel próprio (config, CI de kernel com Clang + LTO leva horas, `linux-lumna` + headers + módulos no `[lumna]`) | 1 a 2 semanas até estável |

Total: base (fases 0 a 4) 1 a 2 semanas corridas; com kernel próprio, 3 a 5 semanas.

## Riscos

CPU sem v3; NVIDIA (módulos pré-compilados casando com o kernel; DKMS de plano B); descompasso de versão entre Arch e CachyOS quebrando o `[lumna]`;
volta difícil (reinstalar o pacman do Arch); **ganho incerto**: benchmarks de kernel e de v3/v4 costumam mostrar ganho pequeno e variável (impressão
da Claudia, https://phoronix.com/review/cachyos-x86-64-v3-v4): **medir no PC do Eric antes e depois**; regras de marca antes de distribuir ISO.

## Perguntas em aberto para o Eric

1. CPU e placa de vídeo do PC (aguenta v3? é NVIDIA?). 2. Os outros PCs de teste são recentes? 3. Mantém GRUB e Btrfs? 4. Kernel próprio já no plano ou só
depois da base estável?

## Onde isto vive

Quando for feito, vira uma área nova **"Base e Kernel"** (chat e arquivo próprios), porque kernel, ISO e instalador são da área Hardware e não cabem no
Desktop. Decisão estrutural: perguntar ao Eric antes de abrir.
