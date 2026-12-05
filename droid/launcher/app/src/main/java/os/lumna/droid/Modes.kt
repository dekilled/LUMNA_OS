package os.lumna.droid

/** Um app que dá para abrir. [category] usa os mesmos números de ApplicationInfo.CATEGORY_*. */
data class AppEntry(
    val label: String,
    val packageName: String,
    val activity: String,
    val category: Int = CATEGORY_UNDEFINED,
) {
    companion object {
        const val CATEGORY_UNDEFINED = -1
        const val CATEGORY_GAME = 0
        const val CATEGORY_AUDIO = 1
        const val CATEGORY_VIDEO = 2
    }
}

/** Os três modos do LUMNA (mesmos do desktop). Lógica pura: não depende do Android. */
enum class Mode(val label: String) {
    DESKTOP("Desktop"),
    GAMING("Gaming"),
    MEDIA("Mídia");

    fun next(): Mode = entries[(ordinal + 1) % entries.size]

    /** Desktop mostra tudo; Gaming e Mídia mostram só o que combina com o modo. */
    fun accepts(app: AppEntry): Boolean = when (this) {
        DESKTOP -> true
        GAMING -> app.category == AppEntry.CATEGORY_GAME
        MEDIA -> app.category == AppEntry.CATEGORY_VIDEO || app.category == AppEntry.CATEGORY_AUDIO
    }

    companion object {
        fun fromName(name: String?): Mode = entries.firstOrNull { it.name == name } ?: DESKTOP
    }
}
