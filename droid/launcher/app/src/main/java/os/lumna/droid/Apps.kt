package os.lumna.droid

import android.app.ActivityOptions
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.graphics.drawable.Drawable

object Apps {
    /** Todos os apps com ícone de launcher, em ordem alfabética (menos o próprio LUMNA). */
    fun list(context: Context): List<AppEntry> {
        val pm = context.packageManager
        val intent = Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER)
        return pm.queryIntentActivities(intent, 0)
            .filter { it.activityInfo.packageName != context.packageName }
            .map {
                val info = it.activityInfo
                AppEntry(
                    label = it.loadLabel(pm).toString(),
                    packageName = info.packageName,
                    activity = info.name,
                    category = info.applicationInfo.category,
                )
            }
            .sortedBy { it.label.lowercase() }
    }

    fun icon(context: Context, app: AppEntry): Drawable? = try {
        context.packageManager.getActivityIcon(ComponentName(app.packageName, app.activity))
    } catch (_: PackageManager.NameNotFoundException) {
        null
    }

    /**
     * Abre o app. Com [displayId], abre naquele display (o monitor do dock). Em ROM com
     * desktop mode ligado, o sistema já abre em janela flutuante lá.
     */
    fun launch(context: Context, app: AppEntry, displayId: Int? = null) {
        val intent = Intent(Intent.ACTION_MAIN)
            .addCategory(Intent.CATEGORY_LAUNCHER)
            .setComponent(ComponentName(app.packageName, app.activity))
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        val options = displayId?.let { ActivityOptions.makeBasic().setLaunchDisplayId(it).toBundle() }
        context.startActivity(intent, options)
    }
}
