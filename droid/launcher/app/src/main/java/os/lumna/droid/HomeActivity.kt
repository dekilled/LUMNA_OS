package os.lumna.droid

import android.app.Activity
import android.os.Bundle
import android.widget.LinearLayout
import android.widget.ScrollView

/**
 * Tela do celular. Sem monitor: grade de apps do modo atual. Com monitor (docado): o desktop
 * mora na tela externa e aqui só ficam o status e a troca de modo.
 */
class HomeActivity : Activity() {
    private lateinit var store: Store
    private lateinit var monitor: DockMonitor
    private var layout: Layout = Layout.Phone

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        store = Store(this)
        monitor = DockMonitor(this) { layout = it; render() }
    }

    override fun onResume() {
        super.onResume()
        monitor.start()
    }

    override fun onPause() {
        monitor.stop()
        super.onPause()
    }

    private fun render() {
        val docked = layout as? Layout.Desktop
        val mode = store.mode
        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(Ui.WINDOW)
            setPadding(Ui.dp(this@HomeActivity, 16), Ui.dp(this@HomeActivity, 32), Ui.dp(this@HomeActivity, 16), 0)
        }
        root.addView(Ui.text(this, if (docked != null) "Docado: desktop no monitor" else "LUMNA", 22f))
        root.addView(Ui.modeSwitcher(this, mode) { store.mode = it; render() })
        if (docked == null) {
            val apps = Apps.list(this).filter(mode::accepts)
            root.addView(ScrollView(this).apply {
                addView(Ui.grid(this@HomeActivity, apps, 4, { Apps.launch(this@HomeActivity, it) }))
            })
        } else {
            root.addView(Ui.text(this, "Os apps abrem no monitor (display ${docked.displayId}).", 14f, Ui.MUTED))
        }
        setContentView(root)
    }
}
