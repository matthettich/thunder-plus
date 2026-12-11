package app.thunderplus.nativetest

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File
import java.util.Base64

private typealias K = DriveAuthModel.Redirect.Kind

// n1/android-drive-oauth: the pure parts of the Drive sign-in (DriveAuth.kt): PKCE, the consent URL, the redirect, the token exchange body and answer.
class DriveAuthTest {
    private fun src(name: String): String = listOf("src/main/$name", "app/src/main/$name").map { File(it) }.first { it.exists() }.readText()
    private val id = "1234567890-abcdefg.apps.googleusercontent.com"
    private val scheme = "com.googleusercontent.apps.1234567890-abcdefg"

    @Test fun pkceMatchesTheRfc7636Vector() {
        val bytes = Base64.getUrlDecoder().decode("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk")
        val p = DriveAuthModel.pkceFrom(bytes)
        assertEquals("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk", p.verifier)
        assertEquals("E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM", p.challenge)
    }

    @Test fun aRandomVerifierIs43UrlSafeCharsAndDiffersEachTime() {
        val a = DriveAuthModel.pkceFrom(DriveAuthModel.randomBytes(32)); val b = DriveAuthModel.pkceFrom(DriveAuthModel.randomBytes(32))
        assertEquals(43, a.verifier.length)
        assertTrue(a.verifier.all { it.isLetterOrDigit() || it == '-' || it == '_' })
        assertTrue(a.verifier != b.verifier)
    }

    @Test fun theRedirectSchemeIsTheReversedClientId() {
        assertEquals(scheme, DriveAuthModel.redirectScheme(id))
        assertEquals("$scheme:/oauth2redirect", DriveAuthModel.redirectUri(id))
        assertEquals(scheme, DriveAuthModel.redirectScheme("  $id \n"))
    }

    @Test fun anEmptyOrMalformedClientIdTurnsTheFeatureOff() {
        assertNull(DriveAuthModel.redirectScheme(""))
        assertNull(DriveAuthModel.redirectScheme("1234.example.com"))
        assertNull(DriveAuthModel.redirectScheme(".apps.googleusercontent.com"))
        assertNull(DriveAuthModel.redirectScheme("a b.apps.googleusercontent.com"))
        assertNull(DriveAuthModel.redirectUri(""))
    }

    @Test fun theAuthUrlCarriesEverythingGoogleChecks() {
        val u = DriveAuthModel.buildAuthUrl(id, "$scheme:/oauth2redirect", "CHAL", "ST4TE")
        assertTrue(u.startsWith("https://accounts.google.com/o/oauth2/v2/auth?"))
        assertTrue(u.contains("client_id=1234567890-abcdefg.apps.googleusercontent.com"))
        assertTrue(u.contains("redirect_uri=com.googleusercontent.apps.1234567890-abcdefg%3A%2Foauth2redirect"))
        assertTrue(u.contains("response_type=code"))
        assertTrue(u.contains("scope=https%3A%2F%2Fwww.googleapis.com%2Fauth%2Fdrive"))
        assertTrue(u.contains("code_challenge=CHAL&code_challenge_method=S256"))
        assertTrue(u.contains("state=ST4TE"))
    }

    @Test fun theScopeEqualsThePagesDriveScopes() {
        assertEquals("https://www.googleapis.com/auth/drive", DriveAuthModel.SCOPE)
    }

    private fun red(path: String?, q: Map<String, String>, state: String = "S", sch: String? = scheme) = DriveAuthModel.parseRedirectParts(sch, path, { q[it] }, scheme, state)

    @Test fun aCodeWithTheRightStateIsTaken() {
        val r = red("/oauth2redirect", mapOf("code" to "4/abc", "state" to "S"))
        assertEquals(K.CODE, r.kind); assertEquals("4/abc", r.code)
    }

    @Test fun aWrongOrMissingStateIsIgnoredNotAnAnswer() {
        assertEquals(K.MISMATCH, red("/oauth2redirect", mapOf("code" to "x", "state" to "other")).kind)
        assertEquals(K.MISMATCH, red("/oauth2redirect", mapOf("code" to "x")).kind)
        assertEquals(K.MISMATCH, red("/oauth2redirect", mapOf("code" to "x", "state" to ""), state = "").kind)   // no sign-in is pending
    }

    @Test fun googleSayingNoIsAnError() {
        val r = red("/oauth2redirect", mapOf("error" to "access_denied", "state" to "S"))
        assertEquals(K.ERROR, r.kind); assertEquals("access_denied", r.error)
        assertEquals("no_code", red("/oauth2redirect", mapOf("state" to "S")).error)
    }

    @Test fun anotherSchemeOrPathIsNotTheCallback() {
        assertEquals(K.NOT_CALLBACK, red("/other", mapOf("code" to "x", "state" to "S")).kind)
        assertEquals(K.NOT_CALLBACK, red("/oauth2redirect", mapOf("code" to "x", "state" to "S"), sch = "content").kind)
        assertEquals(K.NOT_CALLBACK, red("/oauth2redirect", emptyMap(), sch = null).kind)
        assertEquals(K.CODE, red("/oauth2redirect", mapOf("code" to "x", "state" to "S"), sch = scheme.uppercase()).kind)   // a scheme compares case-insensitively
    }

    @Test fun theTokenBodyHasThePkceVerifierAndNoSecret() {
        val b = DriveAuthModel.tokenRequestBody(id, "4/a b", "VER", "$scheme:/oauth2redirect")
        assertTrue(b.contains("code=4%2Fa%20b")); assertTrue(b.contains("code_verifier=VER")); assertTrue(b.contains("grant_type=authorization_code"))
        assertTrue(b.contains("redirect_uri=com.googleusercontent.apps.1234567890-abcdefg%3A%2Foauth2redirect"))
        assertFalse(b.contains("client_secret"))
    }

    @Test fun aTokenAnswerBecomesThePush() {
        val t = DriveAuthModel.parseTokenResponse("""{"access_token":"ya29.x","expires_in":3599,"token_type":"Bearer","scope":"s"}""")
        assertTrue(t.ok); assertEquals("ya29.x", t.accessToken); assertEquals(3599L, t.expiresIn)
        val j = org.json.JSONObject(DriveAuthModel.tokenPushJson(t))
        assertEquals("ya29.x", j.getString("access_token")); assertEquals(3599L, j.getLong("expires_in"))
    }

    @Test fun anErrorAnswerAndGarbageBecomeAnErrorPush() {
        val t = DriveAuthModel.parseTokenResponse("""{"error":"invalid_grant","error_description":"Bad Request"}""")
        assertFalse(t.ok); assertEquals("invalid_grant", t.error)
        assertEquals("invalid_grant", org.json.JSONObject(DriveAuthModel.tokenPushJson(t)).getString("error"))
        assertEquals("bad_response", DriveAuthModel.parseTokenResponse("<html>").error)
        assertEquals("no_token", DriveAuthModel.parseTokenResponse("{}").error)
    }

    @Test fun thePushScriptQuotesTheJson() {
        val s = DriveAuthModel.pushScript("""{"access_token":"a'b"}""")
        assertTrue(s.startsWith("try{window.__tpDriveToken&&window.__tpDriveToken(\"")); assertTrue(s.contains("\\\"access_token\\\""))
    }

    @Test fun theFeatureIsOffWithoutAnIdAndTheShellWiringIsThere() {
        val gradle = src("../../build.gradle.kts")
        assertTrue(gradle.contains("THUNDER_DRIVE_ANDROID_CLIENT_ID")); assertTrue(gradle.contains("\"DRIVE_CLIENT_ID\""))
        assertTrue(src("AndroidManifest.xml").contains("\${driveRedirectScheme}"))
        val da = src("java/app/thunderplus/nativetest/DriveAuth.kt")
        assertTrue(da.contains("if (!enabled) return"))   // install() adds nothing without an id
        val ma = src("java/app/thunderplus/nativetest/MainActivity.kt")
        assertTrue(ma.contains("DriveAuth.install(this, webView)")); assertEquals(2, Regex("DriveAuth\\.onIntent\\(").findAll(ma).count())
    }
}
