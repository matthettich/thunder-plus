package app.thunderplus.nativetest

import org.junit.Assert.assertEquals
import org.junit.Test

class FoldPostureTest {
    @Test fun halfHorizontalIsWebViewRelativeCssPx() {
        // hinge 1000..1100 px in the window, the WebView starts 80 px down, density 2.5
        assertEquals("{\"posture\":\"half\",\"orientation\":\"horizontal\",\"top\":368.0,\"bottom\":408.0}", FoldPosture.json(true, true, 1000, 1100, 80, 2.5f))
    }
    @Test fun flatVertical() {
        assertEquals("{\"posture\":\"flat\",\"orientation\":\"vertical\",\"top\":0.0,\"bottom\":10.0}", FoldPosture.json(false, false, 0, 10, 0, 1f))
    }
    @Test fun noFeatureIsNull() { assertEquals("null", FoldPosture.json(null, true, 0, 0, 0, 2f)) }
    @Test fun badDensityFallsBackToOne() { assertEquals("{\"posture\":\"flat\",\"orientation\":\"horizontal\",\"top\":5.0,\"bottom\":15.0}", FoldPosture.json(false, true, 5, 15, 0, 0f)) }
}
