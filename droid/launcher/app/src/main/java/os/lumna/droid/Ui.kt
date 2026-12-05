package os.lumna.droid

import android.content.Context
import android.graphics.Color
import android.graphics.drawable.GradientDrawable
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.GridLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.TextView

/** Peças de interface em código (sem XML), com os tokens de docs/VISUAL.md. */
object Ui {
    val BAR = Color.parseColor("#15151D")
    val WINDOW = Color.parseColor("#1E1F23")
    val CARD = Color.parseColor("#222327")
    val SELECTED = Color.parseColor("#332F3D")
    val ACCENT = Color.parseColor("#8B5CF6")
    val TEXT = Color.parseColor("#ECECF1")
    val MUTED = Color.parseColor("#9A9AA5")

    fun dp(c: Context, v: Int) = (v * c.resources.displayMetrics.density).toInt()

    fun rounded(c: Context, color: Int, radiusDp: Int) = GradientDrawable().apply {
        setColor(color)
        cornerRadius = dp(c, radiusDp).toFloat()
    }

    fun text(c: Context, value: String, sizeSp: Float = 14f, color: Int = TEXT) = TextView(c).apply {
        text = value
        textSize = sizeSp
        setTextColor(color)
    }

    /** Ícone + nome, usado na grade e no dock. */
    fun appTile(
        c: Context,
        app: AppEntry,
        showLabel: Boolean,
        onClick: () -> Unit,
        onLongClick: (() -> Unit)? = null,
    ): View = LinearLayout(c).apply {
        orientation = LinearLayout.VERTICAL
        gravity = Gravity.CENTER_HORIZONTAL
        setPadding(dp(c, 8), dp(c, 8), dp(c, 8), dp(c, 8))
        addView(ImageView(c).apply {
            setImageDrawable(Apps.icon(c, app))
            layoutParams = LinearLayout.LayoutParams(dp(c, 48), dp(c, 48))
        })
        if (showLabel) {
            addView(text(c, app.label, 12f).apply {
                maxLines = 1
                gravity = Gravity.CENTER
                layoutParams = LinearLayout.LayoutParams(dp(c, 84), ViewGroup.LayoutParams.WRAP_CONTENT)
                    .apply { topMargin = dp(c, 4) }
            })
        }
        isClickable = true
        setOnClickListener { onClick() }
        onLongClick?.let { cb -> setOnLongClickListener { cb(); true } }
    }

    /** Grade de apps. */
    fun grid(
        c: Context,
        apps: List<AppEntry>,
        columns: Int,
        onClick: (AppEntry) -> Unit,
        onLongClick: ((AppEntry) -> Unit)? = null,
    ) = GridLayout(c).apply {
        columnCount = columns
        apps.forEach { app ->
            addView(appTile(c, app, true, { onClick(app) }, onLongClick?.let { { it(app) } }))
        }
    }

    /** Botões dos três modos; o ativo fica roxo. */
    fun modeSwitcher(c: Context, current: Mode, onPick: (Mode) -> Unit) = LinearLayout(c).apply {
        orientation = LinearLayout.HORIZONTAL
        Mode.entries.forEach { m ->
            addView(text(c, m.label, 13f, if (m == current) TEXT else MUTED).apply {
                setPadding(dp(c, 14), dp(c, 6), dp(c, 14), dp(c, 6))
                background = if (m == current) rounded(c, ACCENT, 10) else null
                setOnClickListener { onPick(m) }
            })
        }
    }
}
