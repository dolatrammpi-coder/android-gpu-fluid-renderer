package com.shivakashyap.prismrender

import org.junit.Assert.*
import org.junit.Test

class EditorSliderRangeTest {
    @Test fun signedWindowAndEndpoints() {
        val range=EditorSliderRange.Spec(-10000.0,10000.0,5.0).around(-12.0)
        assertEquals(-17.0,range.value(0),0.0)
        assertEquals(-12.0,range.value(500),0.0)
        assertEquals(-7.0,range.value(1000),0.0)
        assertEquals(500,range.progress(-12.0))
        assertEquals(-17.0,range.value(-10),0.0)
        assertEquals(-7.0,range.value(1100),0.0)
    }
    @Test fun scaleNeverReachesZeroAndLargeTypedValuesRemainInRange() {
        val scale=EditorSliderRange.Spec(.001,1000.0,1.0)
        val nearZero=scale.around(.001)
        for(p in 0..1000)assertTrue(scale.quantize(nearZero.value(p))>=.001)
        val large=scale.around(500.123456)
        // Building a slider window does not round the manually entered number.
        assertTrue(large.minimum<500.123456 && large.maximum>500.123456)
        assertEquals(999.0,scale.around(1000.0).minimum,0.0)
        assertEquals(1000.0,scale.around(1000.0).maximum,0.0)
    }
    @Test fun lensBoundsAndOrthoGap() {
        val fov=EditorSliderRange.Spec(2.0,178.0,88.0)
        for(anchor in listOf(2.0,42.0,178.0)) {
            val range=fov.around(anchor)
            for(p in 0..1000)assertTrue(fov.quantize(range.value(p)) in 2.0..178.0)
        }
        val ortho=EditorSliderRange.Spec(0.0,1000.0,5.0,.01)
        assertEquals(0.0,ortho.quantize(0.0),0.0)
        assertEquals(.01,ortho.quantize(.005),0.0)
        for(p in 0..1000) {
            val value=ortho.quantize(ortho.around(0.0).value(p))
            assertTrue(value==0.0 || value>=.01)
        }
    }
    @Test fun recenterAllowsRepeatedDraggingAndRejectsInvalidAnchors() {
        val spec=EditorSliderRange.Spec(-10000.0,10000.0,5.0)
        val first=spec.around(0.0).value(1000)
        assertEquals(10.0,spec.around(first).value(1000),0.0)
        for(value in listOf(Double.NaN,Double.POSITIVE_INFINITY,-10001.0,10001.0)) {
            try {spec.around(value);fail("Invalid anchor accepted")}catch(expected:IllegalArgumentException){}
        }
    }
}
