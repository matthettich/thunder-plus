package app.thunderplus.nativetest

import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

// P3-1: the bridge's hot paths (60 messages a second) must not compile a Regex per call: every Regex( in these files is a `val` initialiser, not a function body.
class RegexHygieneTest {
    private fun src(name: String): List<String> =
        listOf("src/main/java/app/thunderplus/nativetest/$name", "app/src/main/java/app/thunderplus/nativetest/$name").map { File(it) }.first { it.exists() }.readLines()

    @Test fun noRegexIsBuiltInsideAFunctionOfTheBridgeFiles() {
        for (name in listOf("BridgeTranslator.kt", "LiveBridge.kt")) {
            for ((i, line) in src(name).withIndex()) {
                if (!line.contains("Regex(")) continue
                val t = line.trim()
                assertTrue("$name:${i + 1} builds a Regex per call; hoist it to a private val: $t", Regex("^(private )?val [A-Za-z_]+ = Regex\\(").containsMatchIn(t))
            }
        }
    }
}
