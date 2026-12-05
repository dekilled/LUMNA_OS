package os.lumna.droid

/** O que o sistema diz de um display (já traduzido de android.view.Display). */
data class DisplayInfo(
    val id: Int,
    val isDefault: Boolean,
    val isPrivate: Boolean,
    val isPresentation: Boolean,
    val widthPx: Int,
    val heightPx: Int,
)

sealed interface Layout {
    /** Sem monitor externo: só a tela do celular. */
    data object Phone : Layout

    /** Docado: o desktop do LUMNA aparece no display [displayId]. */
    data class Desktop(val displayId: Int) : Layout
}

/** Decide se estamos docados. Lógica pura, testável sem aparelho. */
object DockPolicy {
    /**
     * Monitor externo = display que não é o do celular, não é privado de outro app e foi
     * marcado como apresentação (HDMI/DisplayPort). Se houver vários, vale o maior.
     */
    fun decide(displays: List<DisplayInfo>): Layout {
        val external = displays
            .filter { !it.isDefault && !it.isPrivate && it.isPresentation }
            .maxByOrNull { it.widthPx.toLong() * it.heightPx }
        return if (external != null) Layout.Desktop(external.id) else Layout.Phone
    }
}
