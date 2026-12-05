# LUMNA DROID OS: viabilidade e plano

> O LUMNA em cima do Android, com modo dock (estilo Samsung DeX).
> Alvo inicial: **Galaxy Note 10+ Exynos** (SM-N975F, codinome `d2s`).

**Veredito curto: dá para fazer, em camadas.** A parte "sistema" (ROM) é viável mas depende de
árvores da comunidade e de blobs da Samsung. A parte "dock" é viável com o modo desktop que o
próprio AOSP já tem. O que **não** dá é copiar o DeX: ele é código fechado da Samsung. A gente
faz um equivalente com a cara do LUMNA.

Diferença para o resto do projeto: o LUMNA desktop é Arch + Hyprland + Tauri. O Droid **não**
reaproveita o shell Tauri/Wayland (Android não tem Wayland nem GTK). Reaproveita a **identidade**
(visual, modos, Emma) e o **backend da Emma**. O shell é refeito em Kotlin.

---

## 1. Viabilidade por parte

| Parte | Viabilidade | Observação |
|---|---|---|
| LineageOS no `d2s` | **Média** | Confirmar na wiki do LineageOS se o `d2s` tem build oficial. Se não tiver, existem árvores da comunidade (família Exynos 9820/9825). Último firmware da Samsung é Android 12, então o vendor é antigo e precisa de compatibilidade com a versão atual do Lineage |
| Hardware no Lineage (Wi-Fi, modem, câmera, áudio, S Pen) | **Média** | Câmera e S Pen são os pontos que mais quebram em ROM Exynos. Modem/RIL da Samsung costuma funcionar com blobs |
| Branding LUMNA na ROM (nome, wallpaper, boot animation, tema, apps padrão) | **Alta** | Overlays e produto próprio (`vendor/lumna`). Trabalho braçal, sem risco técnico |
| Modo dock: janelas flutuantes em tela externa | **Alta** | AOSP tem *freeform windows* e *desktop mode* para display externo (opção de desenvolvedor `force_desktop_mode_on_external_displays`). Versões novas (Android 15/16) já trazem desktop windowing nativo |
| Saída de vídeo USB-C (DisplayPort Alt Mode) do Note 10+ | **Média, é o maior risco do hardware** | O aparelho faz DeX por USB-C com adaptador/dock, então o hardware suporta. Falta provar que o kernel e o HAL de display do Lineage ligam a saída. Spike obrigatório antes de tudo |
| Shell de desktop (topbar, dock, launcher, janelas com título) | **Alta** | Launcher próprio em Kotlin + ajustes no SystemUI/WindowManager. Começa como app (rápido), depois integra na ROM |
| Mouse, teclado, atalhos (Super+Tab, Alt+Tab) | **Alta** | Android já trata mouse/teclado externo. Atalhos globais ficam no launcher/SystemUI |
| Modos Desktop / Gaming / Mídia | **Média/Alta** | Gaming e Mídia viram telas do launcher. Gaming: lista de jogos do Android + streaming (Steam Link, Moonlight). Mídia: Jellyfin/YouTube/mpv |
| Emma | **Alta** | App Android que fala com o mesmo backend (`127.0.0.1:8001` no desktop; no celular, rede ou serviço local) |
| S Pen | **Média** | Funciona como ponteiro/toque; recursos Air Actions da Samsung não vêm no Lineage |
| Apps Samsung (DeX, Samsung Pay, Pasta Segura) | **Fora** | Não existem em ROM custom. Knox é queimado ao destravar o bootloader |

## 2. Como o modo dock funciona

Três níveis, do mais barato ao mais profundo:

1. **Nível 1, só app (sem mexer na ROM).** Um launcher "LUMNA Desktop" que, ao detectar um
   display externo, abre a interface de desktop nele (API `Presentation`/`DisplayManager`) e
   o celular vira trackpad/teclado. Dá para testar já no Lineage puro ou até na ROM stock.
2. **Nível 2, ROM com desktop mode ligado.** Lineage com freeform windows e desktop mode no
   display externo por padrão, janelas com barra de título (minimizar/maximizar/fechar),
   redimensionar, vários apps lado a lado. O launcher do nível 1 vira o launcher padrão.
3. **Nível 3, SystemUI próprio.** Barra, dock e notificações do LUMNA dentro do SystemUI
   (patches no `frameworks/base`). É o que dá a sensação de "sistema único". Manutenção pesada a
   cada atualização do Lineage, então fica para depois.

Detalhes que o DeX faz e a gente precisa decidir:

- **Conectar o dock:** detectar display externo → trocar para o layout desktop. Desconectar →
  voltar ao layout do celular e manter os apps abertos.
- **Densidade e resolução:** DPI diferente no display externo (1080p/4K).
- **Telefone enquanto docado:** tela do celular livre (como o DeX) ou só trackpad. Display
  externo é independente do interno no Android (display 1 separado do display 0).
- **Apps que não redimensionam:** Android tem `resizeableActivity`; apps que não suportam
  caem em janela fixa ou *compat mode* (o DeX tem a mesma limitação).

## 3. Como entra no resto do LUMNA

- Mesma identidade: nome, paleta, ícones, wallpapers de `docs/VISUAL.md`.
- Mesmo conceito de **modos** (Desktop, Gaming, Mídia) com troca por atalho quando docado.
- **Emma** como app/serviço, mesmo backend e mesmas automações quando der.
- Pasta nova no repo: `droid/` (devices, vendor/lumna, launcher Kotlin, scripts de build), no
  mesmo estilo do `mobile/`. O app `remote/android` pode virar a base do launcher (já é Kotlin).

## 4. Riscos principais

1. **Vídeo USB-C no kernel/HAL do Lineage** (nível 1 e 2 dependem disso).
2. **Árvore do `d2s` desatualizada** ou sem manutenção: pode travar na versão do Lineage.
3. **Câmera / S Pen** no Exynos.
4. **Máquina de build:** AOSP pede algo como 32 GB de RAM e 300+ GB de disco. Não roda no
   container desta sessão. Precisa do PC do Luan ou de uma VM maior.
5. **Brick/Knox:** destravar o bootloader zera o Knox e apaga os dados. Fazer backup do EFS
   antes de qualquer coisa.
6. **Manter atualizado:** o Lineage muda a cada versão; patches próprios no framework custam
   caro. Por isso o nível 3 é opcional.

## 5. Plano por fases

**Fase 0: reconhecimento (1 a 2 dias, sem flashar nada)**
- Ver na wiki do LineageOS e nos fóruns se há build do `d2s` e qual versão/branch.
- Escolher a versão base (a mais recente que a árvore do `d2s` sustente).
- Confirmar o modelo exato do aparelho (SM-N975F, Exynos 9825) e a versão do bootloader.

**Fase 1: Lineage puro rodando (1 a 2 semanas)**
- Backup completo (EFS, firmware stock), destravar bootloader, flashar o Lineage existente.
- Checklist de hardware: Wi-Fi, Bluetooth, áudio, modem, câmera, sensores, S Pen, carga.
- Ambiente de build do Lineage montado, compilar o `d2s` do zero e flashar o próprio build.

**Fase 2: spike do dock (1 semana)**
- Testar saída USB-C → HDMI no Lineage puro.
- Ligar `force_desktop_mode_on_external_displays` e freeform windows, ver o que quebra.
- Resultado decide se o caminho é viável antes de investir em branding.

**Fase 3: LUMNA Desktop como app (2 a 4 semanas)**
- Launcher Kotlin: topbar, dock, launcher de apps, janelas flutuantes, modos.
- Detecção de dock, trackpad no celular, atalhos de teclado.
- Roda tanto no Lineage puro quanto na ROM LUMNA.

**Fase 4: ROM LUMNA Droid (2 a 3 semanas)**
- `vendor/lumna`: nome, boot animation, tema, wallpapers, launcher padrão, Emma pré-instalada.
- Desktop mode ligado por padrão, sem GApps no base (opcional via MindTheGapps).
- Builds noturnos e OTA próprio (opcional).

**Fase 5: polimento e níveis avançados**
- Gaming (Moonlight/Steam Link), Mídia (Jellyfin), integração fina com a Emma.
- Avaliar o nível 3 (SystemUI próprio) só se o app não bastar.

## 6. O que preciso de você para começar

- Confirmar o modelo exato (SM-N975F?) e se o aparelho pode ser formatado/flashado.
- Ter à mão: cabo/adaptador USB-C → HDMI (ou dock) para testar o vídeo.
- Dizer onde vai compilar (PC próprio com Linux, ou VM) e quanto de RAM/disco tem.
- Decidir se a Fase 0 já gera um `droid/README.md` no repo e a Fase 3 começa pelo app,
  que é a parte que dá para avançar aqui sem o aparelho.
