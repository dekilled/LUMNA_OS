package os.lumna.droid

import org.junit.Assert.assertEquals
import org.junit.Test

class DockPolicyTest {
    private val phone = DisplayInfo(0, isDefault = true, isPrivate = false, isPresentation = false, widthPx = 1440, heightPx = 3040)
    private fun monitor(id: Int, w: Int, h: Int) =
        DisplayInfo(id, isDefault = false, isPrivate = false, isPresentation = true, widthPx = w, heightPx = h)

    @Test fun semMonitorFicaNoCelular() {
        assertEquals(Layout.Phone, DockPolicy.decide(listOf(phone)))
    }

    @Test fun monitorExternoViraDesktop() {
        assertEquals(Layout.Desktop(2), DockPolicy.decide(listOf(phone, monitor(2, 1920, 1080))))
    }

    @Test fun ignoraDisplayPrivadoOuVirtual() {
        val privado = monitor(3, 1920, 1080).copy(isPrivate = true)
        val virtual = monitor(4, 1920, 1080).copy(isPresentation = false)
        assertEquals(Layout.Phone, DockPolicy.decide(listOf(phone, privado, virtual)))
    }

    @Test fun comVariosMonitoresEscolheOMaior() {
        val l = DockPolicy.decide(listOf(phone, monitor(2, 1280, 720), monitor(5, 3840, 2160)))
        assertEquals(Layout.Desktop(5), l)
    }
}
