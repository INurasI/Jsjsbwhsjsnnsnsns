package com.tmnt2007.port

/** Measures render callbacks per second; this is not a GPU timing or device-performance claim. */
internal class FrameRateSampler(private val reportIntervalNanos: Long = 1_000_000_000L) {
    init {
        require(reportIntervalNanos > 0L) { "report interval must be positive" }
    }

    private var startedAtNanos: Long? = null
    private var framesSinceStart = 0

    @Synchronized
    fun onFrame(frameTimeNanos: Long): Float? {
        val start = startedAtNanos
        if (start == null || frameTimeNanos <= start) {
            startedAtNanos = frameTimeNanos
            framesSinceStart = 0
            return null
        }

        framesSinceStart++
        val elapsed = frameTimeNanos - start
        if (elapsed < reportIntervalNanos) return null

        val framesPerSecond = framesSinceStart * 1_000_000_000.0 / elapsed
        startedAtNanos = frameTimeNanos
        framesSinceStart = 0
        return framesPerSecond.toFloat()
    }

    @Synchronized
    fun reset() {
        startedAtNanos = null
        framesSinceStart = 0
    }
}
