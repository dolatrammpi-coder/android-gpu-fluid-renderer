package com.shivakashyap.prismrender

import org.junit.Assert.*
import org.junit.Test

class EditorFrameTimeTest {
    @Test fun exactFrameSeeksAndStepsRemainStableAcrossRates() {
        for(fps in listOf(24,30,48,60,120)) {
            val clock=EditorFrameTime(7200.0,fps)
            for(n in listOf(0,1,7,31,61,999,10001,clock.count-1)) {
                assertEquals(n,clock.frame(clock.seconds(n)))
                assertEquals((n+1).coerceAtMost(clock.count-1),clock.frame(clock.step(clock.seconds(n),1)))
                assertEquals((n-1).coerceAtLeast(0),clock.frame(clock.step(clock.seconds(n),-1)))
            }
            assertEquals(clock.count-1,clock.frame(7200.0))
        }
    }
    @Test fun fractionalDurationsAndBoundsMatchExportFrameCounts() {
        val clock=EditorFrameTime(1.01,30)
        assertEquals(30,clock.count);assertEquals(29,clock.frame(1.009))
        assertEquals(0,clock.frame(-1.0));assertEquals(29,clock.frame(100.0))
        assertEquals(0.0,EditorFrameTime(.0001,120).step(0.0,1),0.0)
        assertEquals(5,clock.frame(5.2/30));assertEquals(4,clock.frame((5.0-1e-5)/30))
        for(bad in listOf(Double.NaN,Double.POSITIVE_INFINITY)) {
            try {clock.frame(bad);fail("Non-finite seek")}catch(expected:IllegalArgumentException){}
        }
    }
    @Test fun adjacentKeysSkipSameDisplayedFrameAndHandleEndpoints() {
        val clock=EditorFrameTime(2.0,30)
        val keys=listOf(0.0,.01,1.001,1.005,2.0)
        assertEquals(2,clock.adjacentKey(keys,0.0,1))
        assertEquals(4,clock.adjacentKey(keys,1.0,1))
        assertEquals(1,clock.adjacentKey(keys,1.0,-1))
        assertNull(clock.adjacentKey(keys,clock.seconds(59),1))
        assertNull(clock.adjacentKey(emptyList(),0.0,1))
        assertNull(clock.adjacentKey(keys,0.0,-1))
    }
}
