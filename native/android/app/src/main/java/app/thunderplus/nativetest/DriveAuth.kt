package app.thunderplus.nativetest

import android.app.Activity
import android.content.Intent
import android.net.Uri
import android.util.Log
import android.webkit.JavascriptInterface
import android.webkit.WebView
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL
import java.security.MessageDigest
import java.security.SecureRandom
import java.util.Base64

/**
 * n1/android-drive-oauth (PARITY-AUDIT 11, Drive on Android): Google Drive sign-in for the Android app, Google's "installed app" OAuth flow (RFC 8252 + RFC 7636 PKCE), the same shape as the desktop shells'
 * `native/desktop/shared/drive_auth.h`: the consent page opens in a Custom Tab (the browser, not the WebView: Google refuses OAuth in embedded web views, "disallowed_useragent"), Google redirects to the app's
 * custom scheme `com.googleusercontent.apps.<client id prefix>:/oauth2redirect` (an intent-filter on MainActivity, singleTask so onNewIntent gets it), the code is exchanged over HTTPS with the PKCE verifier,
 * and the token goes to the page as `window.thunderDrive` (`auth`, `signIn()`, `onToken(cb)`), the same shape as the desktop's `thunderDesktop.drive`.
 * Why the custom scheme and not a 127.0.0.1 loopback (the desktop's choice): a Google "Android" client (package name + signing key SHA-1, NO client secret) is the client type for an app on a phone, and Google allows
 * loopback redirects only for Desktop clients (which need a client secret in the app); the reverse-client-id scheme is what Google documents for Android / iOS installed apps and AppAuth uses it. The scheme is
 * claimed by this app alone (the client id is unique), so another app cannot take the code, and the PKCE verifier never leaves the process anyway.
 * The client id is a BUILD setting (BuildConfig.DRIVE_CLIENT_ID, from THUNDER_DRIVE_ANDROID_CLIENT_ID); empty = the whole feature is OFF: no JS object, no interface, the page keeps its Google script as before.
 * Pure parts (PKCE, URLs, redirect and token parsing) are in [DriveAuthModel] and unit-tested (DriveAuthTest); the Custom Tab, the HTTPS call and the page hand-off are in [DriveAuth] and device-only.
 */
object DriveAuthModel {
    const val AUTH_ENDPOINT = "https://accounts.google.com/o/oauth2/v2/auth"
    const val TOKEN_ENDPOINT = "https://oauth2.googleapis.com/token"
    const val SCOPE = "https://www.googleapis.com/auth/drive"   // the page's DRIVE_SCOPES (index.html): keep the two equal
    const val REDIRECT_PATH = "/oauth2redirect"
    private const val ID_SUFFIX = ".apps.googleusercontent.com"
    const val OFF_SCHEME = "thunderplus-drive-off"              // the manifest scheme when no client id is set (matches no redirect)

    /** "123-abc.apps.googleusercontent.com" -> "com.googleusercontent.apps.123-abc"; a malformed or empty id -> null (feature off). */
    fun redirectScheme(clientId: String): String? {
        val id = clientId.trim()
        if (!id.endsWith(ID_SUFFIX)) return null
        val prefix = id.removeSuffix(ID_SUFFIX)
        if (prefix.isEmpty() || !prefix.all { it.isLetterOrDigit() || it == '-' || it == '_' }) return null
        return "com.googleusercontent.apps.$prefix"
    }
    fun redirectUri(clientId: String): String? = redirectScheme(clientId)?.let { "$it:$REDIRECT_PATH" }

    fun sha256(b: ByteArray): ByteArray = MessageDigest.getInstance("SHA-256").digest(b)
    fun base64url(b: ByteArray): String = Base64.getUrlEncoder().withoutPadding().encodeToString(b)
    fun randomBytes(n: Int): ByteArray = ByteArray(n).also { SecureRandom().nextBytes(it) }

    class Pkce(val verifier: String, val challenge: String)
    /** verifier = base64url(32 random bytes) (43 chars), challenge = base64url(sha256(verifier)), method S256. Deterministic from the bytes, for the tests. */
    fun pkceFrom(bytes32: ByteArray): Pkce {
        val v = base64url(bytes32)
        return Pkce(v, base64url(sha256(v.toByteArray(Charsets.US_ASCII))))
    }

    fun urlEncode(s: String): String = java.net.URLEncoder.encode(s, "UTF-8").replace("+", "%20").replace("*", "%2A").replace("%7E", "~")

    fun buildAuthUrl(clientId: String, redirectUri: String, challenge: String, state: String): String =
        AUTH_ENDPOINT + "?client_id=" + urlEncode(clientId) + "&redirect_uri=" + urlEncode(redirectUri) + "&response_type=code" +
            "&scope=" + urlEncode(SCOPE) + "&code_challenge=" + urlEncode(challenge) + "&code_challenge_method=S256" +
            "&state=" + urlEncode(state) + "&prompt=select_account"

    /** NotCallback: another URI; Mismatch: ours but no / wrong state (ignored: a stray link must not end a sign-in); Code; Error: Google said no (access_denied ...). */
    class Redirect(val kind: Kind, val code: String = "", val error: String = "") { enum class Kind { NOT_CALLBACK, MISMATCH, CODE, ERROR } }
    fun parseRedirect(uri: Uri?, scheme: String, expectedState: String): Redirect = parseRedirectParts(uri?.scheme, uri?.path, { k -> uri?.getQueryParameter(k) }, scheme, expectedState)
    /** The same on plain parts, so the JVM tests need no Uri (the android.jar stub does nothing). */
    fun parseRedirectParts(uriScheme: String?, path: String?, param: (String) -> String?, scheme: String, expectedState: String): Redirect {
        if (uriScheme == null || !uriScheme.equals(scheme, ignoreCase = true) || path != REDIRECT_PATH) return Redirect(Redirect.Kind.NOT_CALLBACK)
        if (expectedState.isEmpty() || param("state") != expectedState) return Redirect(Redirect.Kind.MISMATCH)
        val err = param("error")
        if (!err.isNullOrEmpty()) return Redirect(Redirect.Kind.ERROR, error = err)
        val code = param("code")
        return if (code.isNullOrEmpty()) Redirect(Redirect.Kind.ERROR, error = "no_code") else Redirect(Redirect.Kind.CODE, code = code)
    }

    /** Form body of the token POST. No client secret: an Android client has none. */
    fun tokenRequestBody(clientId: String, code: String, verifier: String, redirectUri: String): String =
        "client_id=" + urlEncode(clientId) + "&code=" + urlEncode(code) + "&code_verifier=" + urlEncode(verifier) +
            "&grant_type=authorization_code&redirect_uri=" + urlEncode(redirectUri)

    class Token(val ok: Boolean, val accessToken: String = "", val expiresIn: Long = 0, val error: String = "")
    fun parseTokenResponse(json: String): Token {
        val o = try { JSONObject(json) } catch (e: Exception) { return Token(false, error = "bad_response") }
        val at = o.optString("access_token", "")
        if (at.isNotEmpty()) return Token(true, at, o.optLong("expires_in", 3600))
        val e = o.optString("error", "")
        return Token(false, error = if (e.isNotEmpty()) e else "no_token")
    }
    /** What the page's onToken gets: {"access_token":..,"expires_in":N} or {"error":".."}. */
    fun tokenPushJson(t: Token): String = (if (t.ok) JSONObject().put("access_token", t.accessToken).put("expires_in", t.expiresIn) else JSONObject().put("error", t.error)).toString()
    /** The JS line that hands a push to the page (a missing hook is ignored). */
    fun pushScript(json: String): String = "try{window.__tpDriveToken&&window.__tpDriveToken(" + JSONObject.quote(json) + ")}catch(e){}"

    /** The page side, injected at document start only when the build has a client id: the same names as the desktop's thunderDesktop.drive, as window.thunderDrive. */
    const val PAGE_JS = "(function(){if(window.thunderDrive)return;var hs=[];" +
        "window.__tpDriveToken=function(s){var r;try{r=JSON.parse(s)}catch(e){r={error:'bad_push'}}hs.slice().forEach(function(h){try{h(r)}catch(e){}})};" +
        "window.thunderDrive={auth:true,signIn:function(){return new Promise(function(res){var a;try{a=JSON.parse(ThunderDriveNative.signIn())}catch(e){a={error:'no_bridge'}}res(a)})}," +
        "onToken:function(cb){hs.push(cb);return function(){hs=hs.filter(function(h){return h!==cb})}}}})();"
}

/** The impure half: one sign-in at a time, state in memory only (a process killed during sign-in loses it: the redirect is then a MISMATCH and the page times out). */
object DriveAuth {
    private const val TAG = "ThunderDrive"
    val clientId: String get() = BuildConfig.DRIVE_CLIENT_ID
    val enabled: Boolean get() = DriveAuthModel.redirectScheme(clientId) != null

    private class Pending(val state: String, val verifier: String)
    @Volatile private var pending: Pending? = null
    @Volatile private var web: WebView? = null
    private var activity: Activity? = null

    /** Registers the page's native side (only with a client id; otherwise nothing is added and the page is as before). Before the first page load. */
    fun install(act: Activity, w: WebView) {
        if (!enabled) return
        activity = act; web = w
        w.addJavascriptInterface(Receiver(), "ThunderDriveNative")
        try {
            if (androidx.webkit.WebViewFeature.isFeatureSupported(androidx.webkit.WebViewFeature.DOCUMENT_START_SCRIPT))
                androidx.webkit.WebViewCompat.addDocumentStartJavaScript(w, DriveAuthModel.PAGE_JS, setOf("https://appassets.androidplatform.net"))
            else Log.i(TAG, "no document-start scripts on this WebView: Drive sign-in stays the page's own")
        } catch (t: Throwable) { Log.i(TAG, "doc-start: $t") }
    }
    fun detach() { activity = null; web = null; pending = null }

    /** The only object the page can call: signIn() (a click's worth of work on the main thread). */
    class Receiver {
        @JavascriptInterface fun signIn(): String {
            val a = activity ?: return "{\"error\":\"no_activity\"}"
            var r = "{\"error\":\"not_started\"}"
            val lock = Object()
            var done = false
            a.runOnUiThread { r = try { start(a) } catch (t: Throwable) { Log.i(TAG, "start: $t"); "{\"error\":\"open_failed\"}" }; synchronized(lock) { done = true; lock.notifyAll() } }
            synchronized(lock) { val end = System.currentTimeMillis() + 3000; while (!done && System.currentTimeMillis() < end) lock.wait(100) }
            return r
        }
    }

    /** Main thread. Returns "{}" when the browser opened (the token comes through the push), else {"error":..}. A running sign-in is replaced. */
    private fun start(a: Activity): String {
        val ru = DriveAuthModel.redirectUri(clientId) ?: return "{\"error\":\"not_configured\"}"
        val p = DriveAuthModel.pkceFrom(DriveAuthModel.randomBytes(32))
        val st = DriveAuthModel.base64url(DriveAuthModel.randomBytes(16))
        val url = DriveAuthModel.buildAuthUrl(clientId, ru, p.challenge, st)
        pending = Pending(st, p.verifier)
        try {
            val tab = try { androidx.browser.customtabs.CustomTabsIntent.Builder().build().also { it.launchUrl(a, Uri.parse(url)) }; true } catch (e: Exception) { false }
            if (!tab) a.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(url)))   // no Custom Tabs provider: the default browser
        } catch (e: Exception) { pending = null; return "{\"error\":\"no_browser\"}" }
        return "{}"
    }

    /** Main thread (onCreate / onNewIntent): true when the intent was this flow's redirect (then nothing else may treat it as a file to open). */
    fun onIntent(intent: Intent?): Boolean {
        val i = intent ?: return false
        val d = i.data ?: return false
        val scheme = DriveAuthModel.redirectScheme(clientId) ?: return false
        if (!scheme.equals(d.scheme, ignoreCase = true)) return false
        val p = pending
        val r = DriveAuthModel.parseRedirect(d, scheme, p?.state ?: "")
        i.data = null   // not handled again when the activity is recreated
        when (r.kind) {
            DriveAuthModel.Redirect.Kind.CODE -> { pending = null; exchange(r.code, p!!.verifier) }
            DriveAuthModel.Redirect.Kind.ERROR -> { pending = null; push(DriveAuthModel.Token(false, error = r.error)) }
            else -> Log.i(TAG, "redirect ignored (${r.kind})")   // stray / stale: the sign-in on screen (if any) goes on
        }
        return true
    }

    private fun exchange(code: String, verifier: String) {
        val ru = DriveAuthModel.redirectUri(clientId) ?: return
        Thread {
            val tok = try {
                val c = URL(DriveAuthModel.TOKEN_ENDPOINT).openConnection() as HttpURLConnection
                c.requestMethod = "POST"; c.connectTimeout = 15000; c.readTimeout = 20000; c.doOutput = true
                c.setRequestProperty("Content-Type", "application/x-www-form-urlencoded")
                c.outputStream.use { it.write(DriveAuthModel.tokenRequestBody(clientId, code, verifier, ru).toByteArray(Charsets.UTF_8)) }
                val body = (if (c.responseCode in 200..299) c.inputStream else c.errorStream)?.bufferedReader()?.use { it.readText() } ?: ""
                c.disconnect()
                DriveAuthModel.parseTokenResponse(body)
            } catch (e: Exception) { Log.i(TAG, "token: $e"); DriveAuthModel.Token(false, error = "network") }
            push(tok)
        }.start()
    }

    private fun push(t: DriveAuthModel.Token) {
        val js = DriveAuthModel.pushScript(DriveAuthModel.tokenPushJson(t))
        val w = web ?: return
        w.post { try { w.evaluateJavascript(js, null) } catch (e: Throwable) { Log.i(TAG, "push: $e") } }
    }
}
