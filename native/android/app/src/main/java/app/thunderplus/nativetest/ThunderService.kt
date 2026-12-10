package app.thunderplus.nativetest

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.IBinder

/** Foreground service of type mediaPlayback: keeps playback alive with the screen off or the app in the background. */
class ThunderService : Service() {
    override fun onBind(intent: Intent?): IBinder? = null

    override fun onCreate() { super.onCreate(); instance = this }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        // P3-3: the intent names its mode; without the extra the live engine's state decides, as before
        if (ServiceMode.resolve(intent?.getStringExtra(ServiceMode.EXTRA), LiveEngine.active) == ServiceMode.LIVE) return onLiveCommand(intent?.action)
        if (intent?.action == ACTION_STOP) {
            ThunderHost.stop(this)
            stopForeground(STOP_FOREGROUND_REMOVE)
            stopSelf()
            return START_NOT_STICKY
        }
        val nm = getSystemService(NotificationManager::class.java)
        nm.createNotificationChannel(NotificationChannel(CHANNEL, "Playback", NotificationManager.IMPORTANCE_LOW))
        val open = PendingIntent.getActivity(this, RequestCodes.TEST_OPEN, Intent(this, MainActivity::class.java).putExtra(ServiceMode.EXTRA, ServiceMode.TEST.extra), PendingIntent.FLAG_IMMUTABLE)
        val stop = PendingIntent.getService(this, RequestCodes.TEST_STOP, modeIntent(ServiceMode.TEST).setAction(ACTION_STOP), PendingIntent.FLAG_IMMUTABLE)
        val n = Notification.Builder(this, CHANNEL)
            .setSmallIcon(android.R.drawable.ic_media_play)
            .setContentTitle("Thunder Plus (native test)")
            .setContentText("Playing")
            .setContentIntent(open)
            .addAction(Notification.Action.Builder(android.R.drawable.ic_media_pause, "Stop", stop).build())
            .setOngoing(true)
            .build()
        startForeground(NOTIF_ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK); heldType = ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK   // (the live path compares with it)
        return START_NOT_STICKY
    }

    /** N2 H1a: the live engine's notification. Play starts the loaded song, Stop stops the transport (the engine and this service stay until "Quit native" in the app). Engine calls block: off the main thread. */
    private fun onLiveCommand(action: String?): Int {
        val ctx = applicationContext
        postLive(ctx)   // startForegroundService needs startForeground soon: post first, update after the work
        LiveSession.attach(this)   // H1c: audio focus, headphones, device changes, media session, the 500 ms ticker (idempotent)
        LiveSession.refresh()
        when (action) {
            ACTION_PLAY -> LiveEngine.async { if (LiveButtons.canPlay(LiveEngine.status(), LiveEngine.loaded != null)) LiveSession.externalPlay("notification Play") else LiveSession.refresh() }
            ACTION_STOP -> LiveEngine.async { LiveSession.externalStop("notification Stop") }
            else -> {}
        }
        return START_NOT_STICKY
    }

    /** The live engine's notification (H1c): the song's name as the title, the app icon, Play and Stop, in the media style tied to the media session (lock screen and Android 13+ media controls). Main thread or any: it only posts. */
    fun postLive(ctx: Context) {
        val text = LiveButtons.notificationText(LiveEngine.status(), LiveEngine.loaded != null)
        val nm = getSystemService(NotificationManager::class.java)
        nm.createNotificationChannel(NotificationChannel(CHANNEL, "Playback", NotificationManager.IMPORTANCE_LOW))
        val open = PendingIntent.getActivity(this, RequestCodes.LIVE_OPEN, Intent(this, MainActivity::class.java).putExtra(ServiceMode.EXTRA, ServiceMode.LIVE.extra), PendingIntent.FLAG_IMMUTABLE)
        val play = PendingIntent.getService(this, RequestCodes.LIVE_PLAY, modeIntent(ServiceMode.LIVE).setAction(ACTION_PLAY), PendingIntent.FLAG_IMMUTABLE)
        val stop = PendingIntent.getService(this, RequestCodes.LIVE_STOP, modeIntent(ServiceMode.LIVE).setAction(ACTION_STOP), PendingIntent.FLAG_IMMUTABLE)
        val b = Notification.Builder(this, CHANNEL)
            .setSmallIcon(R.drawable.ic_stat_thunder)
            .setContentTitle(LiveEngine.songTitle)
            .setContentText(text)
            .setContentIntent(open)
            .addAction(Notification.Action.Builder(android.R.drawable.ic_media_play, "Play", play).build())
            .addAction(Notification.Action.Builder(android.R.drawable.ic_media_pause, "Stop", stop).build())
            .setOngoing(true)
            .setVisibility(Notification.VISIBILITY_PUBLIC)
        LiveSession.largeIcon()?.let { b.setLargeIcon(it) }
        LiveSession.session?.let { b.setStyle(Notification.MediaStyle().setMediaSession(it.sessionToken).setShowActionsInCompactView(0, 1)) }
        lastLive = b.build()
        startLive(lastLive!!)
    }

    /** startForeground for the live notification: mediaPlayback, plus microphone while an input is open with RECORD_AUDIO granted (REC (c)). The microphone type is refused when the app is not in the foreground (Android 14): then mediaPlayback alone. */
    private fun startLive(n: Notification) {
        val mic = RecInput.serviceWantsMic(this)
        val want = ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK or (if (mic) ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE else 0)
        if (want == heldType) { getSystemService(NotificationManager::class.java).notify(NOTIF_ID, n); return }   // content-only update: never re-ask for the type (a background re-ask can be refused on Android 14)
        if (mic) {
            try { startForeground(NOTIF_ID, n, want); heldType = want; return }
            catch (e: Exception) { android.util.Log.i("ThunderService", "microphone type refused: $e") }
        }
        val media = ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK
        if (heldType == media) { getSystemService(NotificationManager::class.java).notify(NOTIF_ID, n); return }
        startForeground(NOTIF_ID, n, media); heldType = media
    }

    private var heldType = 0   // the type last passed to startForeground (main thread / service thread only)

    @Volatile private var lastLive: Notification? = null

    /**
     * H5-1 (owner decision 3, 25 Nov): the owner swiped the app away from recents. The page is gone and Android shows no dialog, so nothing is asked of it: the shell writes the last song the page sent as a recovery copy
     * when it was not saved (Recovery.kt), then STOPS playback and shuts the engine down, then ends this service. All of it off the main thread (the engine's shutdown can sit behind a project load: the ANR fix).
     */
    override fun onTaskRemoved(rootIntent: Intent?) {
        val ctx = applicationContext
        Thread({
            Recovery.saveForTaskRemoved(ctx)   // BEFORE the engine goes: nothing here depends on it
            try { if (LiveEngine.active) { LiveEngine.stop(); LiveEngine.shutdown("app removed from recents") } else ThunderHost.stop(ctx) } catch (t: Throwable) { android.util.Log.i("ThunderService", "task removed: $t") }
            android.os.Handler(android.os.Looper.getMainLooper()).post { stopForeground(STOP_FOREGROUND_REMOVE); stopSelf() }
        }, "thunder-task-removed").start()
        super.onTaskRemoved(rootIntent)
    }

    override fun onDestroy() {
        if (instance === this) instance = null
        LiveSession.detach()
        RecInput.unwatch(this)
        RecInput.closeAll()   // REC (c): the service ends: no microphone stream stays open behind it (an engine rebuild alone does not close the input: the page still holds it)
        LiveEngine.shutdown("service destroyed", own = true)   // only counts when the engine was still running: after Quit / task removal / N0 it is already down
        ThunderHost.shutdown()
        super.onDestroy()
    }

    private fun modeIntent(m: ServiceMode) = Intent(this, ThunderService::class.java).putExtra(ServiceMode.EXTRA, m.extra)

    companion object {
        const val CHANNEL = "playback"
        const val NOTIF_ID = 1
        const val ACTION_STOP = "app.thunderplus.nativetest.STOP"
        @Volatile private var instance: ThunderService? = null
        /** RecInput opened or closed the input: the live service re-posts its notification with the right foreground type (main thread). No service, or not the live mode (no notification yet): nothing to do. */
        fun refreshType() {
            val s = instance ?: return
            android.os.Handler(android.os.Looper.getMainLooper()).post {
                try { if (instance === s && LiveEngine.active) { val n = s.lastLive; if (n != null) s.startLive(n) } } catch (e: Exception) { android.util.Log.i("ThunderService", "refreshType: $e") }
            }
        }
        const val ACTION_PLAY = "app.thunderplus.nativetest.PLAY"
    }
}
