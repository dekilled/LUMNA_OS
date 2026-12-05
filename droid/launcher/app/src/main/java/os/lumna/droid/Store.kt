package os.lumna.droid

import android.content.Context

/** Preferências do launcher: modo atual e apps fixados no dock. */
class Store(context: Context) {
    private val prefs = context.applicationContext.getSharedPreferences("lumna", Context.MODE_PRIVATE)

    var mode: Mode
        get() = Mode.fromName(prefs.getString("mode", null))
        set(value) = prefs.edit().putString("mode", value.name).apply()

    /** Pacotes fixados, na ordem em que aparecem no dock. */
    var pinned: List<String>
        get() = prefs.getString("pinned", "").orEmpty().split(',').filter { it.isNotBlank() }
        set(value) = prefs.edit().putString("pinned", value.joinToString(",")).apply()

    fun togglePin(packageName: String) {
        val now = pinned
        pinned = if (packageName in now) now - packageName else now + packageName
    }
}
