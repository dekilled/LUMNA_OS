package os.lumna.droid

import android.app.Activity
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.Gravity
import android.view.KeyEvent
import android.view.View
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/**
 * O desktop do LUMNA no monitor do dock (SECONDARY_HOME): topbar, área central e dock.
 * Super+Tab troca de modo, como no LUMNA desktop. Os apps abrem neste mesmo display.
 */
class DesktopActivity : Activity() {
    private lateinit var store: Store
    private lateinit var clock: TextView
    private val handler = Handler(Looper.getMainLooper())
    private val tick = object : Runnable {
        override fun run() {
            clock.text = SimpleDateFormat("EEE d MMM  HH:mm", Locale.getDefault()).format(Date())
            handler.postDelayed(this, 15_000)
        }
    }
    private var launcherOpen = false

    private val displayId get() = display?.displayId

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        store = Store(this)
        render()
    }

    override fun onResume() {
        super.onResume()
        render()
        handler.post(tick)
    }

    override fun onPause() {
        handler.removeCallbacks(tick)
        super.onPause()
    }

    override fun onKeyDown(keyCode: Int, event: KeyEvent): Boolean {
        if (keyCode == KeyEvent.KEYCODE_TAB && event.isMetaPressed) {
            store.mode = store.mode.next()
            render()
            return true
        }
        if (keyCode == KeyEvent.KEYCODE_ESCAPE && launcherOpen) {
            launcherOpen = false
            render()
            return true
        }
        return super.onKeyDown(keyCode, event)
    }

    private fun render() {
        val mode = store.mode
        val apps = Apps.list(this)
        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(Ui.WINDOW)
        }
        root.addView(topbar(mode))
        root.addView(center(apps, mode), LinearLayout.LayoutParams(-1, 0, 1f))
        root.addView(dock(apps))
        setContentView(root)
    }

    private fun topbar(mode: Mode): View = FrameLayout(this).apply {
        setBackgroundColor(Ui.BAR)
        setPadding(Ui.dp(context, 16), Ui.dp(context, 6), Ui.dp(context, 16), Ui.dp(context, 6))
        addView(Ui.modeSwitcher(context, mode) { store.mode = it; render() },
            FrameLayout.LayoutParams(-2, -2, Gravity.START or Gravity.CENTER_VERTICAL))
        clock = Ui.text(context, "", 13f, Ui.MUTED)
        addView(clock, FrameLayout.LayoutParams(-2, -2, Gravity.END or Gravity.CENTER_VERTICAL))
    }

    /** Desktop: vazio (os apps abrem em janelas por cima). Com o launcher aberto, a grade. */
    private fun center(apps: List<AppEntry>, mode: Mode): View {
        val show = launcherOpen || mode != Mode.DESKTOP
        if (!show) return View(this)
        val list = apps.filter(mode::accepts)
        return ScrollView(this).apply {
            setPadding(Ui.dp(context, 32), Ui.dp(context, 24), Ui.dp(context, 32), 0)
            addView(Ui.grid(context, list, 8, { open(it) }, { store.togglePin(it.packageName); render() }))
        }
    }

    private fun dock(apps: List<AppEntry>): View = LinearLayout(this).apply {
        orientation = LinearLayout.HORIZONTAL
        gravity = Gravity.CENTER
        setBackgroundColor(Ui.BAR)
        setPadding(0, Ui.dp(context, 4), 0, Ui.dp(context, 4))
        addView(Ui.text(context, if (launcherOpen) "Fechar" else "Apps", 13f).apply {
            setPadding(Ui.dp(context, 14), Ui.dp(context, 8), Ui.dp(context, 14), Ui.dp(context, 8))
            background = Ui.rounded(context, Ui.ACCENT, 10)
            setOnClickListener { launcherOpen = !launcherOpen; render() }
        })
        val byPackage = apps.associateBy { it.packageName }
        store.pinned.mapNotNull(byPackage::get).forEach { app ->
            addView(Ui.appTile(context, app, false, { open(app) }, { store.togglePin(app.packageName); render() }))
        }
    }

    private fun open(app: AppEntry) {
        launcherOpen = false
        Apps.launch(this, app, displayId)
        render()
    }
}
