package com.tmnt2007.port

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class FrameRateSamplerTest {
    @Test fun reportsFramesPerSecondOncePerWindow() {
        val sampler = FrameRateSampler()
        assertNull(sampler.onFrame(0L))
        for (frame in 1L..59L) {
            assertNull(sampler.onFrame(frame * (1_000_000_000L / 60L)))
        }
        assertEquals(60f, sampler.onFrame(1_000_000_000L)!!, 0.1f)
    }

    @Test fun resetStartsANewMeasurementWindow() {
        val sampler = FrameRateSampler(100L)
        assertNull(sampler.onFrame(0L))
        assertEquals(10_000_000f, sampler.onFrame(100L)!!, 1f)
        sampler.reset()
        assertNull(sampler.onFrame(10_000L))
    }

    @Test fun ignoresNonMonotonicTimestampsAndRestartsWindow() {
        val sampler = FrameRateSampler(100L)
        assertNull(sampler.onFrame(10L))
        assertNull(sampler.onFrame(9L))
        assertEquals(10_000_000f, sampler.onFrame(109L)!!, 1f)
    }
}
