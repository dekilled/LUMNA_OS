package os.lumna.droid

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class ModesTest {
    private val jogo = AppEntry("Jogo", "a.b", "a.b.Main", AppEntry.CATEGORY_GAME)
    private val video = AppEntry("Vídeo", "c.d", "c.d.Main", AppEntry.CATEGORY_VIDEO)
    private val outro = AppEntry("Notas", "e.f", "e.f.Main")

    @Test fun trocaDeModoDaVolta() {
        assertEquals(Mode.GAMING, Mode.DESKTOP.next())
        assertEquals(Mode.MEDIA, Mode.GAMING.next())
        assertEquals(Mode.DESKTOP, Mode.MEDIA.next())
    }

    @Test fun filtraPorModo() {
        assertTrue(Mode.DESKTOP.accepts(outro))
        assertTrue(Mode.GAMING.accepts(jogo))
        assertFalse(Mode.GAMING.accepts(video))
        assertTrue(Mode.MEDIA.accepts(video))
        assertFalse(Mode.MEDIA.accepts(outro))
    }

    @Test fun nomeInvalidoCaiNoDesktop() {
        assertEquals(Mode.DESKTOP, Mode.fromName("xyz"))
        assertEquals(Mode.MEDIA, Mode.fromName("MEDIA"))
    }
}
