package com.tmnt2007.port

import org.junit.Assert.assertEquals
import org.junit.Test

class Ps2LoadDefaultsTest {
    @Test
    fun firstMapBootUsesDocumentedCandidates() {
        assertEquals(1245, Ps2LoadDefaults.FIRST_MAP_RESOURCE_CANDIDATE)
        assertEquals(35, Ps2LoadDefaults.TURTLE_RESOURCE_CANDIDATE)
        assertEquals(0x890008d1L, Ps2LoadDefaults.TURTLE_GEO_KEY_CANDIDATE)
    }
}
