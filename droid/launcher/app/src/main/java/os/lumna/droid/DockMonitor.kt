package os.lumna.droid

import android.content.Context
import android.hardware.display.DisplayManager
import android.view.Display

/** Avisa quando um monitor externo entra ou sai. Chame [start] no onResume e [stop] no onPause. */
class DockMonitor(context: Context, private val onChange: (Layout) -> Unit) {
    private val dm = context.getSystemService(Context.DISPLAY_SERVICE) as DisplayManager
    private var last: Layout? = null

    private val listener = object : DisplayManager.DisplayListener {
        override fun onDisplayAdded(displayId: Int) = refresh()
        override fun onDisplayRemoved(displayId: Int) = refresh()
        override fun onDisplayChanged(displayId: Int) = refresh()
    }

    fun start() {
        dm.registerDisplayListener(listener, null)
        refresh()
    }

    fun stop() = dm.unregisterDisplayListener(listener)

    fun current(): Layout = DockPolicy.decide(dm.displays.map(::describe))

    private fun refresh() {
        val now = current()
        if (now != last) {
            last = now
            onChange(now)
        }
    }

    private fun describe(d: Display): DisplayInfo {
        val size = android.graphics.Point().also { d.getRealSize(it) }
        return DisplayInfo(
            id = d.displayId,
            isDefault = d.displayId == Display.DEFAULT_DISPLAY,
            isPrivate = d.flags and Display.FLAG_PRIVATE != 0,
            isPresentation = d.flags and Display.FLAG_PRESENTATION != 0,
            widthPx = size.x,
            heightPx = size.y,
        )
    }
}
