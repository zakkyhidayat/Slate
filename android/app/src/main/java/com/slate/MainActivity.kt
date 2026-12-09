package com.slate

import android.Manifest
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.Intent
import android.content.pm.PackageManager
import android.widget.Toast
import androidx.activity.OnBackPressedCallback
import androidx.biometric.BiometricManager
import androidx.biometric.BiometricPrompt
import androidx.core.content.ContextCompat
import androidx.fragment.app.FragmentActivity
import android.os.Build
import android.os.Bundle
import android.util.Log
import android.view.SurfaceView
import android.view.View
import android.view.WindowInsetsController
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.compose.animation.*
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.ui.layout.boundsInRoot
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.graphics.TransformOrigin
import androidx.compose.ui.util.lerp
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.Image
import androidx.compose.ui.res.painterResource
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.animation.core.tween
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.Spring
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.animateDpAsState
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Draw
import androidx.compose.material.icons.filled.Remove
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.TouchApp
import androidx.compose.material.icons.filled.DesktopWindows
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.role
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.foundation.border
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.unit.dp
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import kotlinx.coroutines.delay
import kotlin.math.roundToInt

private const val LOCK_CHANNEL = "slate_lock"
private const val LOCK_NOTIFICATION_ID = 4242

/// Screen pinning makes Android show an "App pinned" notice. The lock overlay already
/// covers other apps, so pinning is off.
private const val PINNING_FEATURE = false

/// Automatic rotation is hidden for now.
private const val ROTATE_FEATURE = false

/// The touchpad mode is switched off for now: no segment, and never active.
private const val TOUCHPAD_FEATURE = true

class MainActivity : FragmentActivity() {
    /// Mirrors the host's mode so the UI can say what is going on.
    private var penOnlyMode by mutableStateOf(false)
    private var hostSettings by mutableStateOf<HostSettings?>(null)

    /// The activity follows the rotation choice. Phones honour this; large tablets ignore it and
    /// show the picture in the way the tablet is held, which is still right for the host's stream.
    private fun applyDisplayRotation(mode: String) {
        requestedOrientation = when (mode) {
            "portrait" -> android.content.pm.ActivityInfo.SCREEN_ORIENTATION_PORTRAIT
            "auto" -> android.content.pm.ActivityInfo.SCREEN_ORIENTATION_FULL_SENSOR
            else -> android.content.pm.ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
        }
    }
    private var showThanks by mutableStateOf(false)
    /// True while the computer's screen is locked, and until this tablet's own
    /// fingerprint or screen PIN has been checked after that.
    private var appLocked by mutableStateOf(false)
    private var resumed = false
    private var backWhileLocked: OnBackPressedCallback? = null
    /// Set when the overlay's Unlock button brought us here: show the prompt
    /// once we are resumed in front.
    private var pendingUnlockRequest = false
    private var videoReceiver: VideoReceiver? = null
    private var touchCapture: TouchCapture? = null
    private lateinit var prefs: Prefs

    override fun onResume() {
        super.onResume()
        resumed = true
        // Came back to the front while locked (for example from the lock
        // notification or the overlay): pin again, and ask for the unlock if
        // that is why we came.
        if (appLocked) startPinning()
        if (pendingUnlockRequest) {
            pendingUnlockRequest = false
            if (appLocked) requestUnlock()
        }
        // Without notifications the lock cannot bring the app back when it is
        // in the background, so say so while the user is here to fix it.
        if (!getSystemService(NotificationManager::class.java).areNotificationsEnabled()) {
            Toast.makeText(
                this,
                "Turn on notifications for Slate so it can lock when the PC locks while the app is in the background.",
                Toast.LENGTH_LONG
            ).show()
        }
    }

    override fun onPause() {
        resumed = false
        super.onPause()
    }

    /// What unlocking asks for: a fingerprint, or the tablet's screen lock PIN,
    /// pattern or password. The same check the phone already uses.
    private val unlockAuthenticators =
        BiometricManager.Authenticators.BIOMETRIC_STRONG or
            BiometricManager.Authenticators.DEVICE_CREDENTIAL

    /// Locks the app when the computer locks. Only possible when this tablet
    /// has a screen lock to check against; with none set up there is nothing
    /// to unlock with, so the app stays open rather than trapping the user.
    private fun lockForPc() {
        val can = BiometricManager.from(this).canAuthenticate(unlockAuthenticators)
        if (can != BiometricManager.BIOMETRIC_SUCCESS) {
            Log.i("Slate", "PC locked, but no tablet screen lock is set up: not locking the app")
            return
        }
        appLocked = true
        backWhileLocked?.isEnabled = true
        Log.i("Slate", "App locked: PC is locked (resumed=$resumed)")
        if (resumed) startPinning()
        if (LockOverlay.canShow(this)) {
            // Covers whatever app is in front, including this one.
            LockOverlay.show(this)
        } else {
            // Without the overlay permission the best we can do is a
            // notification that opens the app.
            Log.w("Slate", "No 'Display over other apps' permission: showing a notification instead")
            showLockNotification()
        }
    }

    /// Screen pinning: while on, Home and Recents do nothing and leaving the
    /// app needs the tablet's own PIN, pattern or password.
    private fun startPinning() {
        if (!PINNING_FEATURE) return
        try {
            startLockTask()
        } catch (e: Exception) {
            Log.w("Slate", "Could not pin the screen: ${e.message}")
        }
    }

    private fun stopPinning() {
        if (!PINNING_FEATURE) return
        try {
            stopLockTask()
        } catch (_: Exception) {
            // Not pinned: nothing to undo.
        }
    }

    private fun showLockNotification() {
        val nm = getSystemService(NotificationManager::class.java)
        nm.createNotificationChannel(
            NotificationChannel(LOCK_CHANNEL, "PC lock", NotificationManager.IMPORTANCE_HIGH)
        )
        val open = PendingIntent.getActivity(
            this, 0,
            Intent(this, MainActivity::class.java)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_SINGLE_TOP),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT
        )
        val note = Notification.Builder(this, LOCK_CHANNEL)
            .setSmallIcon(android.R.drawable.ic_lock_idle_lock)
            .setContentTitle("Slate is locked")
            .setContentText("The computer's screen is locked. Unlock to continue.")
            .setCategory(Notification.CATEGORY_ALARM)
            .setFullScreenIntent(open, true)
            .setContentIntent(open)
            .setAutoCancel(true)
            .build()
        nm.notify(LOCK_NOTIFICATION_ID, note)
    }

    /// The computer's screen was unlocked: the tablet opens with it, without a
    /// separate prompt. Any prompt still on screen is dismissed.
    private fun unlockForPc() {
        if (!appLocked) return
        Log.i("Slate", "Unlocked with the PC")
        unlockPrompt?.cancelAuthentication()
        appLocked = false
        backWhileLocked?.isEnabled = false
        LockOverlay.hide(this)
        stopPinning()
        getSystemService(NotificationManager::class.java).cancel(LOCK_NOTIFICATION_ID)
    }

    private var unlockPrompt: BiometricPrompt? = null

    private fun requestUnlock() {
        // One prompt at a time: repeated taps while it is up do nothing.
        if (unlockPrompt != null) return
        Log.i("Slate", "Unlock requested")
        val prompt = BiometricPrompt(
            this,
            ContextCompat.getMainExecutor(this),
            object : BiometricPrompt.AuthenticationCallback() {
                override fun onAuthenticationError(errorCode: Int, errString: CharSequence) {
                    Log.w("Slate", "Unlock error $errorCode: $errString")
                    unlockPrompt = null
                }

                override fun onAuthenticationSucceeded(result: BiometricPrompt.AuthenticationResult) {
                    Log.i("Slate", "Unlocked")
                    unlockPrompt = null
                    appLocked = false
                    backWhileLocked?.isEnabled = false
                    LockOverlay.hide(this@MainActivity)
                    stopPinning()
                    getSystemService(NotificationManager::class.java).cancel(LOCK_NOTIFICATION_ID)
                }
            }
        )
        val info = BiometricPrompt.PromptInfo.Builder()
            .setTitle("Unlock Slate")
            .setSubtitle("The computer's screen is locked")
            .setAllowedAuthenticators(unlockAuthenticators)
            .build()
        unlockPrompt = prompt
        prompt.authenticate(info)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        // Keep screen on while streaming
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)

        requestHighestRefreshRate()

        prefs = Prefs(this)
        applyOrientation()
        videoReceiver = VideoReceiver()
        touchCapture = TouchCapture().also {
            it.setTouchEnabled(prefs.touchEnabled)
            it.setLeaveCursor(prefs.leaveCursorWherePenLifts)
            // Applied once the host says which mode it is in (onModeKnown).
            it.setTouchpadMode(false)
            it.setTouchpadSpeed(prefs.touchpadSpeed)
            it.onHostSettings = { s -> runOnUiThread { hostSettings = s } }
        }
        applyToken(intent, restart = false)

        // The computer locks its screen: lock here too, without turning the
        // tablet's own screen off.
        touchCapture?.onPcLockKnown = { pcLocked ->
            // Called from the websocket thread; everything below touches UI state.
            runOnUiThread {
                Log.i("Slate", "PC lock event: pc_locked=$pcLocked")
                if (pcLocked) lockForPc() else unlockForPc()
            }
        }
        // Back does nothing while the PC is locked.
        backWhileLocked = object : OnBackPressedCallback(false) {
            override fun handleOnBackPressed() {}
        }.also { onBackPressedDispatcher.addCallback(this, it) }

        // Notifications are needed for the lock notification on Android 13+.
        if (Build.VERSION.SDK_INT >= 33 &&
            checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED
        ) {
            requestPermissions(arrayOf(Manifest.permission.POST_NOTIFICATIONS), 1)
        }

        // Close the host's latency measurement loop: every acknowledged frame
        // lets the host time capture→display on its own clock.
        videoReceiver?.onFrameRendered = { seq, decodeUs ->
            touchCapture?.sendRendered(seq, decodeUs)
            // First frame ever on screen: say thanks once, then never again.
            if (!prefs.thankedOnce) {
                prefs.thankedOnce = true
                runOnUiThread { showThanks = true }
            }
        }
        videoReceiver?.streamFps = prefs.fps
        // The computer's own fps and bitrate, sent on connect and whenever they
        // change there. The settings sheet shows these, and nothing is sent
        // back until the user presses Apply: the tablet used to re-send its
        // remembered copy on every connect and overwrite config.toml (#37).
        touchCapture?.onSettingsKnown = { fps, kbps ->
            prefs.fps = fps
            prefs.bitrateKbps = kbps
            videoReceiver?.streamFps = fps
        }
        touchCapture?.onCodecKnown = { codec ->
            val mime = if (codec == "hevc") VideoReceiver.MIME_TYPE_HEVC
                       else VideoReceiver.MIME_TYPE
            val vr = videoReceiver
            if (vr != null && vr.mimeType != mime) {
                runOnUiThread {
                    // The decoder is built once per streaming session, so a
                    // codec change has to restart it. This normally fires
                    // before the first frame and costs nothing; it only
                    // restarts anything if the host switched codec while
                    // connected.
                    Log.i("Slate", "Host is sending $codec — rebuilding the decoder")
                    val wasRunning = !penOnlyMode
                    if (wasRunning) vr.stop()
                    vr.mimeType = mime
                    if (wasRunning) vr.start()
                }
            }
        }
        touchCapture?.onModeKnown = { penOnly ->
            runOnUiThread {
                penOnlyMode = penOnly
                if (penOnly) videoReceiver?.stop() else videoReceiver?.start()
            }
        }

        // Report the real screen size (landscape-oriented) so the host can
        // size the virtual display to match this tablet exactly.
        @Suppress("DEPRECATION")
        val size = android.graphics.Point().also {
            windowManager.defaultDisplay.getRealSize(it)
        }
        if (size.x > 0 && size.y > 0) {
            val w = maxOf(size.x, size.y)
            val h = minOf(size.x, size.y)
            // Physical size too: the host puts it in the EDID, and the desktop
            // derives its DPI — and therefore its default scale — from that.
            // Paired long-edge-to-long-edge so it matches the w/h above
            // regardless of the panel's natural orientation.
            val dm = resources.displayMetrics
            val mmA = if (dm.xdpi > 1f) size.x / dm.xdpi * 25.4f else 0f
            val mmB = if (dm.ydpi > 1f) size.y / dm.ydpi * 25.4f else 0f
            val wMm = maxOf(mmA, mmB).roundToInt()
            val hMm = minOf(mmA, mmB).roundToInt()
            touchCapture?.setNativeResolution(w, h, wMm, hMm)
            videoReceiver?.formatWidth = w
            videoReceiver?.formatHeight = h
        }

        setContent {
            SlateTheme {
                SlateMain(
                    penOnly = penOnlyMode,
                    showThanks = showThanks,
                    onDismissThanks = { showThanks = false },
                    videoReceiver = videoReceiver,
                    touchCapture = touchCapture,
                    prefs = prefs,
                    hostSettings = hostSettings,
                    onDisplayRotation = { applyDisplayRotation(it) },
                    onSurfaceReady = { surfaceView ->
                        videoReceiver?.setSurface(surfaceView)
                        touchCapture?.setSurfaceView(surfaceView)
                    },
                    onSurfaceDestroyed = { videoReceiver?.onSurfaceDestroyed() },
                    onOrientationChange = { choice ->
                        prefs.orientation = choice
                        applyOrientation()
                    }
                )
                if (appLocked) {
                    LockScreen(onUnlock = { requestUnlock() })
                }
            }
        }

        // Start foreground service to prevent Samsung from killing us
        val serviceIntent = Intent(this, StreamingService::class.java)
        startForegroundService(serviceIntent)

        // Enable fullscreen AFTER setContent so DecorView exists
        window.decorView.post {
            enableImmersiveMode()
        }
    }

    /**
     * Ask for the panel's fastest mode.
     *
     * Refresh rate is a direct latency cost, not just a smoothness one: a
     * decoded frame waits for the next vsync before it is visible, so 60Hz adds
     * up to 16.7ms (~8ms on average) versus 8.3ms (~4ms) at 120Hz. Measured
     * decode+render was ~14.8ms with the panel at 60Hz.
     *
     * This can only ask. Samsung's "Motion smoothness: Standard" setting
     * (`secure refresh_rate_mode = 0`) caps the panel at 60Hz system-wide and
     * overrides any app request — switching it to Adaptive is the user's call,
     * and is worth more latency than any change on the host side.
     */
    private fun requestHighestRefreshRate() {
        try {
            @Suppress("DEPRECATION")
            val disp = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) display
                else windowManager.defaultDisplay
            val best = disp?.supportedModes?.maxByOrNull { it.refreshRate } ?: return

            // Reassigning the same LayoutParams instance can be ignored, so
            // apply the change through an explicit set.
            val lp = window.attributes
            lp.preferredDisplayModeId = best.modeId
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                lp.preferredRefreshRate = best.refreshRate
            }
            window.attributes = lp

            android.util.Log.i(
                "Slate",
                "Requested display mode ${best.modeId} @ ${best.refreshRate}Hz " +
                    "(current ${disp.refreshRate}Hz)"
            )
        } catch (e: Exception) {
            android.util.Log.w("Slate", "Could not request a refresh rate: ${e.message}")
        }
    }

    /**
     * Which way round the tablet is held.
     *
     * The manifest's sensorLandscape ought to flip between the two landscape
     * directions on its own, but on the reference tablet (Tab S9 Ultra, One
     * UI, auto-rotate on) it never left "camera up". So the automatic mode
     * reads the tilt sensor itself and pins the direction explicitly, which
     * the system does honour; the manual modes pin it and ignore the sensor.
     */
    private var tiltListener: android.view.OrientationEventListener? = null

    private fun applyOrientation() {
        when (prefs.orientation) {
            Prefs.ORIENTATION_CAMERA_UP -> {
                stopTiltListener()
                requestedOrientation = android.content.pm.ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE
            }
            Prefs.ORIENTATION_CAMERA_DOWN -> {
                stopTiltListener()
                requestedOrientation = android.content.pm.ActivityInfo.SCREEN_ORIENTATION_REVERSE_LANDSCAPE
            }
            else -> {
                requestedOrientation = android.content.pm.ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
                startTiltListener()
            }
        }
    }

    @Suppress("DEPRECATION")
    private fun startTiltListener() {
        if (tiltListener != null) return
        // Whether the panel is naturally landscape decides how the sensor's
        // angles read; see OrientationPolicy.
        val display = windowManager.defaultDisplay
        val size = android.graphics.Point().also { display.getRealSize(it) }
        val naturalLandscape = OrientationPolicy.naturallyLandscape(size.x, size.y, display.rotation)
        tiltListener = object : android.view.OrientationEventListener(this) {
            override fun onOrientationChanged(orientation: Int) {
                val want = OrientationPolicy.landscapeForSensor(orientation, naturalLandscape) ?: return
                if (requestedOrientation != want) requestedOrientation = want
            }
        }.also { if (it.canDetectOrientation()) it.enable() else tiltListener = null }
    }

    private fun stopTiltListener() {
        tiltListener?.disable()
        tiltListener = null
    }

    private fun enableImmersiveMode() {
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                window.setDecorFitsSystemWindows(false)
                window.insetsController?.let { controller ->
                    controller.hide(
                        android.view.WindowInsets.Type.statusBars() or
                        android.view.WindowInsets.Type.navigationBars()
                    )
                    controller.systemBarsBehavior =
                        WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
                }
            } else {
                @Suppress("DEPRECATION")
                window.decorView.systemUiVisibility = (
                    View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY or
                    View.SYSTEM_UI_FLAG_FULLSCREEN or
                    View.SYSTEM_UI_FLAG_HIDE_NAVIGATION or
                    View.SYSTEM_UI_FLAG_LAYOUT_STABLE or
                    View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION or
                    View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                )
            }
        } catch (e: Exception) {
            // Fallback: some Samsung firmwares have issues with insetsController
            android.util.Log.w("Slate", "Immersive mode failed: ${e.message}")
        }
    }

    /**
     * Stylus hover, caught at the activity rather than on the SurfaceView.
     *
     * A hover listener on the SurfaceView does not reliably receive stylus
     * hover once Compose is in the picture — anything drawn over the surface
     * sits between the pointer and that listener. Hover is what moves the
     * cursor on the host, so without it there is no way to see where the pen
     * is pointing before it touches down, which matters most in graphics
     * tablet mode where the host's screen is all you are looking at.
     *
     * Safe to take at this level precisely because hover is not a click: it
     * cannot steal taps from the settings button the way intercepting touch
     * would.
     */
    /**
     * The daemon launches us with `am start --es token <hex>`; because the
     * activity is singleTask, a running app receives that here rather than
     * being recreated. A changed token means a new daemon run, so both
     * connections are torn down and rebuilt with it.
     */
    override fun onNewIntent(intent: android.content.Intent) {
        super.onNewIntent(intent)
        // The lock overlay's Unlock button brings us here to show the prompt.
        pendingUnlockRequest = intent.getBooleanExtra(LockOverlay.EXTRA_REQUEST_UNLOCK, false)
        applyToken(intent, restart = true)
    }

    private fun applyToken(intent: android.content.Intent, restart: Boolean) {
        val fromIntent = intent.getStringExtra("token")
        if (fromIntent != null) prefs.hostToken = fromIntent
        val token = prefs.hostToken ?: return
        val changed = touchCapture?.token != token
        touchCapture?.token = token
        videoReceiver?.token = token
        // Only rebuild live connections. If we are in the background, onStart
        // will connect with the new token anyway; reconnecting here as well
        // would leave a second socket behind.
        if (restart && changed && touchCapture?.isControlConnected() == true) {
            Log.i("Slate", "New session token — reconnecting")
            touchCapture?.disconnect()
            touchCapture?.connect()
            if (!penOnlyMode) {
                videoReceiver?.stop()
                videoReceiver?.start()
            }
        }
    }

    override fun onGenericMotionEvent(event: android.view.MotionEvent): Boolean {
        val w = window.decorView.width
        val h = window.decorView.height
        if (w > 0 && h > 0 && touchCapture?.handleHoverEvent(event, w, h) == true) {
            return true
        }
        return super.onGenericMotionEvent(event)
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) {
            enableImmersiveMode()
            // Re-assert once the window is actually attached: a request made in
            // onCreate can be dropped before the window exists.
            requestHighestRefreshRate()
        }
    }

    override fun onStart() {
        super.onStart()
        // The video receiver is started only once the host says it is actually
        // sending a display. In pen-only mode there is nothing to receive and
        // spinning up a decoder would waste power for no picture.
        touchCapture?.connect()
    }

    override fun onStop() {
        super.onStop()
        videoReceiver?.stop()
        touchCapture?.disconnect()
    }

    override fun onDestroy() {
        super.onDestroy()
        stopTiltListener()
        stopService(Intent(this, StreamingService::class.java))
    }
}


// Type roles. The sizes are the ones the screens already use, so the layout
// does not change; the screens now name a role instead of a raw size.
private val AppTypography = Typography(
    displayMedium = TextStyle(fontSize = 42.sp, lineHeight = 48.sp),
    headlineLarge = TextStyle(fontSize = 34.sp, lineHeight = 40.sp),
    headlineSmall = TextStyle(fontSize = 20.sp, lineHeight = 26.sp),
    titleLarge = TextStyle(fontSize = 18.sp, lineHeight = 24.sp),
    titleMedium = TextStyle(fontSize = 16.sp, lineHeight = 22.sp, fontWeight = FontWeight.Medium),
    bodyLarge = TextStyle(fontSize = 16.sp, lineHeight = 24.sp),
    bodyMedium = TextStyle(fontSize = 14.sp, lineHeight = 20.sp),
    bodySmall = TextStyle(fontSize = 12.sp, lineHeight = 16.sp),
    labelMedium = TextStyle(fontSize = 12.sp, lineHeight = 16.sp, fontWeight = FontWeight.SemiBold),
    labelSmall = TextStyle(fontSize = 11.sp, lineHeight = 14.sp, fontWeight = FontWeight.SemiBold),
)

// Mainly neutral, light or dark by the system setting. Green is the accent only:
// primary, its containers, and the selected states that use them.
private val SlateDarkScheme = darkColorScheme(
        primary = Color(0xFF3DDC84),
        onPrimary = Color(0xFF003919),
        primaryContainer = Color(0xFF0B5C36),
        onPrimaryContainer = Color(0xFFA8EFC7),
        secondary = Color(0xFFC4C7C5),
        onSecondary = Color(0xFF2D3130),
        secondaryContainer = Color(0xFF353937),
        onSecondaryContainer = Color(0xFFE0E3E0),
        tertiary = Color(0xFF7FD6C6),
        onTertiary = Color(0xFF00382F),
        background = Color(0xFF121212),
        onBackground = Color(0xFFE6E6E6),
        surface = Color(0xFF121212),
        onSurface = Color(0xFFE6E6E6),
        surfaceVariant = Color(0xFF3A3D3B),
        onSurfaceVariant = Color(0xFFC4C7C5),
        surfaceContainerLowest = Color(0xFF0D0D0D),
        surfaceContainerLow = Color(0xFF1A1A1A),
        surfaceContainer = Color(0xFF1E1E1E),
        surfaceContainerHigh = Color(0xFF282828),
        surfaceContainerHighest = Color(0xFF333333),
        outline = Color(0xFF8E918F),
        outlineVariant = Color(0xFF444746),
        scrim = Color.Black,
    )

// Material 3 Expressive: the expressive motion scheme (springier, more
// characterful transitions) on top of the same dark palette.
@OptIn(ExperimentalMaterial3ExpressiveApi::class)
@Composable
fun SlateTheme(content: @Composable () -> Unit) {
    val lightScheme = lightColorScheme(
            primary = Color(0xFF1B6D3F),
            onPrimary = Color.White,
            primaryContainer = Color(0xFFA8EFC7),
            onPrimaryContainer = Color(0xFF00210F),
            secondary = Color(0xFF575E58),
            onSecondary = Color.White,
            secondaryContainer = Color(0xFFDDE3DE),
            onSecondaryContainer = Color(0xFF191D1A),
            tertiary = Color(0xFF276658),
            onTertiary = Color.White,
            background = Color(0xFFFAFAFA),
            onBackground = Color(0xFF1B1B1B),
            surface = Color(0xFFFAFAFA),
            onSurface = Color(0xFF1B1B1B),
            surfaceVariant = Color(0xFFE1E3E0),
            onSurfaceVariant = Color(0xFF444746),
            surfaceContainerLowest = Color(0xFFFFFFFF),
            surfaceContainerLow = Color(0xFFF5F5F5),
            surfaceContainer = Color(0xFFEFEFEF),
            surfaceContainerHigh = Color(0xFFE9E9E9),
            surfaceContainerHighest = Color(0xFFE3E3E3),
            outline = Color(0xFF747775),
            outlineVariant = Color(0xFFC4C7C5),
            scrim = Color.Black,
        )
    MaterialExpressiveTheme(
        colorScheme = if (isSystemInDarkTheme()) SlateDarkScheme else lightScheme,
        typography = AppTypography,
        motionScheme = MotionScheme.expressive(),
    ) {
        content()
    }
}

@OptIn(ExperimentalMaterial3Api::class, ExperimentalMaterial3ExpressiveApi::class)
@Composable
fun SlateMain(
    onSurfaceReady: (SurfaceView) -> Unit,
    penOnly: Boolean = false,
    showThanks: Boolean = false,
    onDismissThanks: () -> Unit = {},
    onSurfaceDestroyed: () -> Unit = {},
    videoReceiver: VideoReceiver? = null,
    touchCapture: TouchCapture? = null,
    onOrientationChange: (Int) -> Unit = {},
    prefs: Prefs? = null,
    hostSettings: HostSettings? = null,
    onDisplayRotation: (String) -> Unit = {},
) {
    var isConnected by remember { mutableStateOf(false) }
    // The picture's own size. The video view keeps its aspect, so a turn never stretches the picture.
    var streamSize by remember { mutableStateOf<Pair<Int, Int>?>(null) }
    var fps by remember { mutableStateOf(0f) }
    var mbps by remember { mutableStateOf(0f) }
    // The settings panel floats under the gear, top right. The gear and Back toggle it.
    var showPanel by remember { mutableStateOf(false) }
    var showAbout by remember { mutableStateOf(false) }
    val appVersion = LocalContext.current.let { ctx ->
        remember { try { ctx.packageManager.getPackageInfo(ctx.packageName, 0).versionName } catch (e: Exception) { "" } }
    }
    // Back toggles the panel, so the back gesture never leaves the app by accident.
    BackHandler { showPanel = !showPanel }
    var bitrateMbps by remember {
        mutableStateOf((prefs?.bitrateKbps ?: Prefs.DEFAULT_BITRATE_KBPS) / 1000f)
    }
    var fpsChoice by remember { mutableStateOf(prefs?.fps ?: Prefs.DEFAULT_FPS) }
    // The picture the host renders: sharpness, stream detail, rotation and the virtual display's size.
    var quality by remember { mutableIntStateOf(prefs?.hostQuality ?: Prefs.DEFAULT_QUALITY) }
    var streamScale by remember { mutableIntStateOf(prefs?.hostStreamScale ?: 1) }
    var rotation by remember { mutableStateOf(prefs?.hostRotation ?: "landscape") }
    LaunchedEffect(rotation) { onDisplayRotation(rotation) }
    // 0 x 0 is the tablet's native size.
    var displayChoice by remember {
        mutableStateOf((prefs?.hostDisplayWidth ?: 0) to (prefs?.hostDisplayHeight ?: 0))
    }
    // What the stream is running with, so a change is sent only when it differs.
    var appliedKbps by remember { mutableIntStateOf(prefs?.bitrateKbps ?: Prefs.DEFAULT_BITRATE_KBPS) }
    var appliedFps by remember { mutableIntStateOf(prefs?.fps ?: Prefs.DEFAULT_FPS) }
    var appliedPicture by remember { mutableStateOf(PictureSettings(quality, streamScale, rotation)) }
    // Settings apply by themselves. A change is sent once the controls have been
    // still for a moment, so dragging the bitrate or sharpness causes one restart, not many.
    val applyNow = {
        val kbps = (bitrateMbps * 1000).roundToInt()
        val picture = PictureSettings(quality, streamScale, rotation)
        prefs?.bitrateKbps = kbps
        prefs?.fps = fpsChoice
        prefs?.hostQuality = picture.quality
        prefs?.hostStreamScale = picture.streamScale
        prefs?.hostRotation = picture.rotation
        appliedKbps = kbps
        appliedFps = fpsChoice
        appliedPicture = picture
        touchCapture?.sendConfig(kbps, fpsChoice, picture.quality, picture.streamScale, picture.rotation)
    }
    LaunchedEffect(bitrateMbps, fpsChoice, quality, streamScale, rotation) {
        val picture = PictureSettings(quality, streamScale, rotation)
        if ((bitrateMbps * 1000).roundToInt() == appliedKbps && fpsChoice == appliedFps && picture == appliedPicture) {
            return@LaunchedEffect
        }
        kotlinx.coroutines.delay(600)
        applyNow()
    }
    // The host reports what it is running with on connect. The picture follows it, so the panel never
    // shows a value the stream is not using. Bitrate and frame rate stay the tablet's to choose.
    LaunchedEffect(hostSettings) {
        val hs = hostSettings ?: return@LaunchedEffect
        val picture = PictureSettings(hs.quality, hs.streamScale, hs.rotation)
        quality = picture.quality
        streamScale = picture.streamScale
        rotation = picture.rotation
        appliedPicture = picture
        val native = touchCapture?.nativeSize() ?: (0 to 0)
        val choice = if (hs.width == native.first && hs.height == native.second) 0 to 0 else hs.width to hs.height
        displayChoice = choice
        prefs?.hostQuality = picture.quality
        prefs?.hostStreamScale = picture.streamScale
        prefs?.hostRotation = picture.rotation
        prefs?.hostDisplayWidth = choice.first
        prefs?.hostDisplayHeight = choice.second
    }
    var showStats by remember { mutableStateOf(prefs?.showStats ?: false) }
    // The three switches. The host's pen-only state is the truth for Screen: pen-only means the screen is off.
    var screenOn by remember { mutableStateOf(prefs?.screenOn ?: true) }
    var penOn by remember { mutableStateOf(prefs?.penOn ?: true) }
    var touchOn by remember { mutableStateOf(prefs?.touchEnabled ?: true) }
    var openOnPlug by remember { mutableStateOf(prefs?.openWhenPluggedIn ?: true) }
    var leaveCursor by remember { mutableStateOf(prefs?.leaveCursorWherePenLifts ?: true) }
    LaunchedEffect(penOnly) {
        screenOn = !penOnly
        if (!screenOn) touchOn = false
        prefs?.screenOn = screenOn
    }
    LaunchedEffect(screenOn, penOn, touchOn) { applyInputs(touchCapture, screenOn, penOn, touchOn) }
    var touchpadSpeedPct by remember { mutableStateOf(prefs?.touchpadSpeed ?: 100) }

    val context = LocalContext.current

    // Report the tablet's rotation whenever it changes, so auto display rotation on the host can follow it.
    val orientationKey = LocalConfiguration.current.orientation
    LaunchedEffect(orientationKey) {
        // The turn of the picture, not of the panel: the host only needs to know upright or on its side.
        // The panel's own rotation is measured from its natural position, which is portrait on some tablets.
        // A turn is sent once it has settled, so a quick flick does not restart the stream twice.
        kotlinx.coroutines.delay(500)
        val onItsSide = orientationKey == android.content.res.Configuration.ORIENTATION_PORTRAIT
        touchCapture?.sendOrientation(if (onItsSide) 90 else 0)
    }

    LaunchedEffect(videoReceiver) {
        videoReceiver?.onConnected = {
            (context as? ComponentActivity)?.runOnUiThread { isConnected = true }
        }
        videoReceiver?.onDisconnected = {
            (context as? ComponentActivity)?.runOnUiThread { isConnected = false }
        }
        videoReceiver?.onStreamSize = { w, h ->
            (context as? ComponentActivity)?.runOnUiThread { streamSize = w to h }
        }
    }

    LaunchedEffect(isConnected, showStats) {
        while (isConnected) {
            delay(1000)
            fps = videoReceiver?.getFps() ?: 0f
            mbps = videoReceiver?.getMbps() ?: 0f
        }
    }

    val videoIn by animateFloatAsState(
        targetValue = if (isConnected) 1f else 0f,
        animationSpec = tween(durationMillis = 500),
        label = "videoIn"
    )
    // The gear is dimmer while streaming and in graphics-tablet mode: it is the one
    // thing left lit on an OLED panel.

    Box(
        modifier = Modifier
            .fillMaxSize()
            .background(Color.Black)
    ) {
        // Video surface: fills the whole screen.
        AndroidView(
            factory = { ctx ->
                SurfaceView(ctx).apply {
                    holder.setFormat(android.graphics.PixelFormat.OPAQUE)
                    holder.addCallback(
                        object : android.view.SurfaceHolder.Callback {
                            override fun surfaceCreated(holder: android.view.SurfaceHolder) {
                                onSurfaceReady(this@apply)
                            }
                            override fun surfaceChanged(
                                holder: android.view.SurfaceHolder,
                                format: Int, width: Int, height: Int
                            ) {
                                onSurfaceReady(this@apply)
                            }
                            override fun surfaceDestroyed(holder: android.view.SurfaceHolder) {
                                onSurfaceDestroyed()
                            }
                        }
                    )
                }
            },
            // Fit the picture's aspect inside the screen, centred, with black where it does not reach.
            modifier = (streamSize?.let { (w, h) ->
                Modifier.aspectRatio(w.toFloat() / h.coerceAtLeast(1).toFloat())
            } ?: Modifier.fillMaxSize())
                .align(Alignment.Center)
                .graphicsLayer { alpha = videoIn }
        )

        // What fills the screen: the graphics tablet, the wait for the PC, or the picture.
        // Coming from graphics-tablet mode the stream needs a moment to start. The waiting
        // screen is held back for that moment, so it does not flash between the two.
        var starting by remember { mutableStateOf(false) }
        LaunchedEffect(penOnly) {
            if (penOnly) {
                starting = true
            } else {
                delay(1500)
                starting = false
            }
        }
        val view = when {
            penOnly -> ScreenView.Graphics
            isConnected -> ScreenView.Picture
            starting -> ScreenView.Starting
            else -> ScreenView.Waiting
        }
        // Black behind the two text screens. It fades over the picture when the view changes,
        // and stays solid between the two of them.
        val cover by animateFloatAsState(
            targetValue = if (view == ScreenView.Picture) 0f else 1f,
            // The connection is reported before the first frame is on screen, so the black
            // waits a moment and the picture fades in instead of appearing at once.
            animationSpec = if (view == ScreenView.Picture) tween(durationMillis = 400, delayMillis = 350)
                else tween(durationMillis = 300),
            label = "cover",
        )
        Box(modifier = Modifier.fillMaxSize().graphicsLayer { alpha = cover }.background(Color.Black))
        // M3 fade through: the old content fades out, then the new one fades and grows in.
        // None of this takes pointer input, so touches and the pen still reach the surface.
        AnimatedContent(
            targetState = view,
            transitionSpec = {
                (fadeIn(tween(durationMillis = 300, delayMillis = 100)) +
                    scaleIn(tween(durationMillis = 300, delayMillis = 100), initialScale = 0.92f)) togetherWith
                    fadeOut(tween(durationMillis = 100))
            },
            modifier = Modifier.fillMaxSize(),
            label = "screenView",
        ) { target ->
            when (target) {
                ScreenView.Graphics -> BlackStateScreen(
                    icon = Icons.Filled.Draw,
                    title = "Draw here",
                    body = "It goes to the screen on your computer.",
                )
                ScreenView.Waiting -> BlackStateScreen(
                    icon = Icons.Filled.DesktopWindows,
                    title = "Waiting for your PC",
                    body = "Start Slate on the computer to connect.",
                )
                ScreenView.Starting, ScreenView.Picture -> Box(modifier = Modifier.fillMaxSize())
            }
        }

        // Stats chip, top left, only while streaming.
        AnimatedVisibility(
            visible = isConnected && showStats && !penOnly,
            enter = fadeIn(),
            exit = fadeOut(),
            modifier = Modifier.align(Alignment.TopStart),
        ) {
            Surface(
                color = MaterialTheme.colorScheme.scrim.copy(alpha = 0.6f),
                shape = MaterialTheme.shapes.small,
                modifier = Modifier.padding(12.dp)
            ) {
                Text(
                    text = "%.0f fps   %.1f Mbps".format(fps, mbps),
                    style = MaterialTheme.typography.labelMedium,
                    color = SlateDarkScheme.onSurface,
                    modifier = Modifier.padding(horizontal = 10.dp, vertical = 5.dp)
                )
            }
        }

        // Settings gear, top right. It sits above the video, so taps here are NOT forwarded to the Linux host.
        // A toggle: it takes the accent and changes shape while the panel is open.
        FilledTonalIconToggleButton(
            checked = showPanel,
            onCheckedChange = { showPanel = it },
            shapes = IconButtonDefaults.toggleableShapes(),
            colors = IconButtonDefaults.filledTonalIconToggleButtonColors(
                // Named in full: left out, the icon takes the black default content color here.
                containerColor = MaterialTheme.colorScheme.secondaryContainer,
                contentColor = MaterialTheme.colorScheme.onSecondaryContainer,
                checkedContainerColor = MaterialTheme.colorScheme.primary,
                checkedContentColor = MaterialTheme.colorScheme.onPrimary,
            ),
            modifier = Modifier
                .align(Alignment.TopEnd)
                .padding(16.dp)
                .size(48.dp),
        ) {
            Icon(Icons.Filled.Settings, contentDescription = "Settings", modifier = Modifier.size(24.dp))
        }

        // The settings panel floats under the gear, with no backdrop behind it.
        AnimatedVisibility(
            visible = showPanel,
            modifier = Modifier
                .align(Alignment.TopEnd)
                .padding(top = 72.dp, end = 16.dp, bottom = 16.dp),
            enter = fadeIn(MaterialTheme.motionScheme.defaultEffectsSpec()) +
                expandIn(MaterialTheme.motionScheme.defaultSpatialSpec(), expandFrom = Alignment.TopEnd),
            exit = fadeOut(MaterialTheme.motionScheme.fastEffectsSpec()) +
                shrinkOut(MaterialTheme.motionScheme.fastSpatialSpec(), shrinkTowards = Alignment.TopEnd),
        ) {
            SettingsPanel(
                screenOn = screenOn,
                onScreenChange = { on ->
                    screenOn = on
                    if (!on) touchOn = false
                    prefs?.screenOn = on
                    // Screen off is pen-only on the host; the host answers with the mode it is in.
                    touchCapture?.sendMode(!on)
                },
                penOn = penOn,
                onPenChange = { on ->
                    penOn = on
                    prefs?.penOn = on
                },
                touchOn = touchOn,
                onTouchChange = { on ->
                    touchOn = on
                    prefs?.touchEnabled = on
                },
                openOnPlug = openOnPlug,
                onOpenOnPlugChange = { on ->
                    openOnPlug = on
                    prefs?.openWhenPluggedIn = on
                },
                leaveCursor = leaveCursor,
                onLeaveCursorChange = { on ->
                    leaveCursor = on
                    prefs?.leaveCursorWherePenLifts = on
                    touchCapture?.setLeaveCursor(on)
                },
                showStats = showStats,
                onShowStatsChange = {
                    showStats = it
                    prefs?.showStats = it
                },
                touchpadSpeed = touchpadSpeedPct,
                onTouchpadSpeedChange = {
                    touchpadSpeedPct = it
                    prefs?.touchpadSpeed = it
                    touchCapture?.setTouchpadSpeed(it)
                },
                onAboutClick = { showAbout = true },
                bitrateMbps = bitrateMbps,
                onBitrateChange = { bitrateMbps = it },
                fpsChoice = fpsChoice,
                onFpsChange = { fpsChoice = it },
                displayOptions = displayOptionsFor(touchCapture?.nativeSize() ?: (0 to 0)),
                displayChoice = displayChoice,
                onDisplayChange = { choice ->
                    displayChoice = choice
                    prefs?.hostDisplayWidth = choice.first
                    prefs?.hostDisplayHeight = choice.second
                    touchCapture?.sendDisplay(choice.first, choice.second)
                },
                rotation = rotation,
                onRotationChange = { rotation = it },
                streamScale = streamScale,
                onStreamScaleChange = { streamScale = it },
                quality = quality,
                onQualityChange = { quality = it },
            )
        }

        if (showAbout) AlertDialog(
            onDismissRequest = { showAbout = false },
            // M3 dialog: extra-large corners on the surface-container-high layer. The app icon sits on a
            // cookie (one library shape for the app's identity), the name is the hero, and the facts
            // are one tonal card, not loose lines.
            shape = MaterialTheme.shapes.extraLarge,
            containerColor = MaterialTheme.colorScheme.surfaceContainerHigh,
            icon = {
                // The app icon on its own: no background shape. The launcher art has padding, so it is drawn larger.
                Image(
                    painter = painterResource(R.drawable.ic_launcher_foreground),
                    contentDescription = "Slate",
                    modifier = Modifier.size(96.dp),
                )
            },
            title = {
                Text(
                    "Slate",
                    style = MaterialTheme.typography.displaySmall,
                    color = MaterialTheme.colorScheme.onSurface,
                )
            },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(16.dp)) {
                    Text(
                        "Turn an Android tablet into a second display for your PC, with pen support.",
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                    Surface(
                        shape = MaterialTheme.shapes.large,
                        color = MaterialTheme.colorScheme.surfaceContainer,
                        modifier = Modifier.fillMaxWidth(),
                    ) {
                        Column(
                            modifier = Modifier.padding(horizontal = 16.dp, vertical = 12.dp),
                            verticalArrangement = Arrangement.spacedBy(8.dp),
                        ) {
                            AboutFact("Version", appVersion.orEmpty())
                            AboutFact("Built by", "zakky")
                        }
                    }
                }
            },
            confirmButton = {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    // The repository link: a tonal pill with the GitHub mark.
                    FilledTonalButton(onClick = {
                        context.startActivity(android.content.Intent(android.content.Intent.ACTION_VIEW,
                            android.net.Uri.parse("https://github.com/zakkyhidayat/Slate")))
                    }) {
                        Icon(
                            painterResource(R.drawable.ic_github),
                            contentDescription = "GitHub",
                            modifier = Modifier.size(20.dp),
                        )
                    }
                    FilledTonalButton(onClick = { showAbout = false }) {
                        Text("Close", style = MaterialTheme.typography.labelLarge)
                    }
                }
            },
        )

        // One-time note after the first successful picture. Dismissable, never
        // repeated: the point is one honest ask, not a nag.
        if (showThanks) {
            Box(
                modifier = Modifier
                    .align(Alignment.BottomCenter)
                    .padding(24.dp)
                    .clip(MaterialTheme.shapes.large)
                    .background(MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.9f))
                    .padding(16.dp)
            ) {
                Column {
                    Text("Slate is working.", style = MaterialTheme.typography.bodyLarge, color = MaterialTheme.colorScheme.onSurface, fontWeight = FontWeight.Bold)
                    Text(
                        "If it replaced a second monitor for you, a star on GitHub or a compatibility " +
                            "report helps other Linux users find it. This note appears only once.",
                        style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                    Row(modifier = Modifier.padding(top = 10.dp)) {
                        Text("Open GitHub", style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.primary,
                            modifier = Modifier.clickable {
                                context.startActivity(android.content.Intent(android.content.Intent.ACTION_VIEW,
                                    android.net.Uri.parse("https://github.com/zakkyhidayat/Slate")))
                                onDismissThanks()
                            }.semantics { role = Role.Button }.padding(end = 20.dp))
                        Text("Dismiss", style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
                            modifier = Modifier.clickable { onDismissThanks() }.semantics { role = Role.Button })
                    }
                }
            }
        }
    }
}


/// What the main area is showing.
private enum class ScreenView { Graphics, Starting, Waiting, Picture }

/// An icon, two lines of text and a loader. It sits on black in both themes (which spares
/// an OLED panel), so it always takes the dark colors.
@OptIn(ExperimentalMaterial3ExpressiveApi::class)
@Composable
private fun BlackStateScreen(icon: ImageVector, title: String, body: String) {
    MaterialTheme(colorScheme = SlateDarkScheme) {
        Column(
            modifier = Modifier.fillMaxSize(),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.Center
        ) {
            Icon(icon, contentDescription = null, modifier = Modifier.size(112.dp), tint = MaterialTheme.colorScheme.primary)
            Spacer(Modifier.height(16.dp))
            Text(title, style = MaterialTheme.typography.titleLarge, color = MaterialTheme.colorScheme.onSurface)
            Spacer(Modifier.height(8.dp))
            Text(
                body,
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                textAlign = TextAlign.Center
            )
            Spacer(Modifier.height(16.dp))
            LoadingIndicator(modifier = Modifier.size(48.dp), color = MaterialTheme.colorScheme.primary)
        }
    }
}

// The frame rates this tablet can show, from its own display modes. Capped at 90:
// the generated EDID caps the virtual mode there, so anything above would be
// duplicate frames.
private fun supportedFpsChoices(context: android.content.Context): List<Int> {
    val rates = try {
        @Suppress("DEPRECATION")
        val disp = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) context.display
            else (context.getSystemService(android.content.Context.WINDOW_SERVICE) as WindowManager).defaultDisplay
        disp?.supportedModes?.map { it.refreshRate.roundToInt() }?.distinct()
    } catch (e: Exception) {
        null
    }
    val list = rates?.filter { it in 30..90 }?.sorted().orEmpty()
    return if (list.isEmpty()) listOf(30, 60, 90) else list
}

/// What the tablet is doing, named from the three switches.
private enum class DisplayMode(val label: String, val description: String) {
    PenDisplay("Pen display", "The PC's screen is on the tablet, and the pen draws on it."),
    PenDisplayTouch("Pen display with touchscreen", "The pen draws on the picture, and fingers act on it too."),
    Monitor("Monitor mode", "The tablet is a second screen. The pen is off."),
    MonitorTouch("Monitor with touchscreen", "The tablet is a second screen that fingers can touch."),
    Graphics("Graphics tablet", "The tablet is dark, and the pen moves the PC's own screen."),
    Touchpad("Touchpad", "No picture and no pen: the tablet is a touchpad for the PC."),
}

private fun displayModeFor(screen: Boolean, pen: Boolean, touch: Boolean): DisplayMode = when {
    screen && pen && touch -> DisplayMode.PenDisplayTouch
    screen && pen -> DisplayMode.PenDisplay
    screen && touch -> DisplayMode.MonitorTouch
    screen -> DisplayMode.Monitor
    pen -> DisplayMode.Graphics
    else -> DisplayMode.Touchpad
}

/// Passes the three switches to the tablet's touch code. With no screen and no pen, the
/// fingers are a touchpad. Touchscreen only counts while the screen is on.
private fun applyInputs(tc: TouchCapture?, screen: Boolean, pen: Boolean, touch: Boolean) {
    tc ?: return
    val touchpad = !screen && !pen
    tc.setPenEnabled(pen)
    tc.setTouchEnabled((screen && touch) || touchpad)
    tc.setTouchpadMode(TOUCHPAD_FEATURE && touchpad)
}

/// The shape of one card in a group: large outer corners, small corners between the cards.
@Composable
private fun groupShape(index: Int, count: Int): androidx.compose.ui.graphics.Shape {
    val large = MaterialTheme.shapes.extraLarge
    val small = MaterialTheme.shapes.extraSmall
    return when {
        count == 1 -> large
        index == 0 -> large.copy(bottomStart = small.bottomStart, bottomEnd = small.bottomEnd)
        index == count - 1 -> large.copy(topStart = small.topStart, topEnd = small.topEnd)
        else -> small
    }
}

/// One card of a settings group.
@Composable
private fun SettingsCard(
    shape: androidx.compose.ui.graphics.Shape,
    modifier: Modifier = Modifier,
    content: @Composable ColumnScope.() -> Unit,
) {
    Surface(shape = shape, color = MaterialTheme.colorScheme.surfaceContainerHigh, modifier = Modifier.fillMaxWidth()) {
        Column(
            modifier = modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 12.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
            content = content,
        )
    }
}

/// Headline and optional supporting text on the left, the control on the right.
@Composable
private fun SettingsRow(headline: String, supporting: String? = null, trailing: @Composable () -> Unit) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Column(modifier = Modifier.weight(1f)) {
            SettingsTitle(headline, supporting)
        }
        trailing()
    }
}

/// A title with its info under it, always 4 dp apart. The card spaces this block from its control.
@Composable
private fun SettingsTitle(title: String, info: String? = null) {
    Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
        SettingsHeadline(title)
        if (info != null) SettingsSupporting(info)
    }
}

@Composable
private fun SettingsSupporting(text: String) {
    Text(
        text,
        style = MaterialTheme.typography.bodyMedium,
        color = MaterialTheme.colorScheme.onSurfaceVariant,
    )
}

@Composable
private fun SettingsHeadline(text: String) {
    Text(
        text,
        style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.SemiBold),
        color = MaterialTheme.colorScheme.onSurface,
    )
}

/// A card that is one switch: touching anywhere toggles it. Dimmed and inert when disabled.
@Composable
private fun SettingsSwitchCard(
    shape: androidx.compose.ui.graphics.Shape,
    headline: String,
    supporting: String,
    checked: Boolean,
    onCheckedChange: (Boolean) -> Unit,
    enabled: Boolean = true,
) {
    SettingsCard(
        shape,
        Modifier
            .alpha(if (enabled) 1f else 0.38f)
            .toggleable(value = checked, enabled = enabled, role = Role.Switch, onValueChange = onCheckedChange),
    ) {
        SettingsRow(headline, supporting) {
            Switch(
                checked = checked,
                onCheckedChange = null,
                enabled = enabled,
                thumbContent = {
                    if (checked) Icon(Icons.Filled.Check, contentDescription = null, modifier = Modifier.size(SwitchDefaults.IconSize))
                },
            )
        }
    }
}

/// M3 Expressive connected button group, single choice: the selected button is a pill in the
/// accent, and each button changes shape while pressed.
@OptIn(ExperimentalMaterial3ExpressiveApi::class)
@Composable
private fun <T> ConnectedChoice(
    options: List<T>,
    selected: T,
    label: (T) -> String,
    onSelect: (T) -> Unit,
    restingColor: Color,
    textStyle: TextStyle = MaterialTheme.typography.labelLarge,
) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(ButtonGroupDefaults.ConnectedSpaceBetween),
    ) {
        options.forEachIndexed { index, option ->
            ToggleButton(
                checked = option == selected,
                onCheckedChange = { onSelect(option) },
                modifier = Modifier.weight(1f).semantics { role = Role.RadioButton },
                shapes = when (index) {
                    0 -> ButtonGroupDefaults.connectedLeadingButtonShapes()
                    options.lastIndex -> ButtonGroupDefaults.connectedTrailingButtonShapes()
                    else -> ButtonGroupDefaults.connectedMiddleButtonShapes()
                },
                colors = ToggleButtonDefaults.colors(containerColor = restingColor),
                contentPadding = PaddingValues(horizontal = 4.dp),
            ) { Text(label(option), style = textStyle, maxLines = 1, softWrap = false) }
        }
    }
}

@OptIn(ExperimentalMaterial3ExpressiveApi::class)
@Composable
private fun SettingsPanel(
    screenOn: Boolean,
    onScreenChange: (Boolean) -> Unit,
    penOn: Boolean,
    onPenChange: (Boolean) -> Unit,
    touchOn: Boolean,
    onTouchChange: (Boolean) -> Unit,
    openOnPlug: Boolean,
    onOpenOnPlugChange: (Boolean) -> Unit,
    leaveCursor: Boolean,
    onLeaveCursorChange: (Boolean) -> Unit,
    showStats: Boolean,
    onShowStatsChange: (Boolean) -> Unit,
    touchpadSpeed: Int,
    onTouchpadSpeedChange: (Int) -> Unit,
    onAboutClick: () -> Unit,
    bitrateMbps: Float,
    onBitrateChange: (Float) -> Unit,
    fpsChoice: Int,
    onFpsChange: (Int) -> Unit,
    displayOptions: List<Pair<Int, Int>>,
    displayChoice: Pair<Int, Int>,
    onDisplayChange: (Pair<Int, Int>) -> Unit,
    rotation: String,
    onRotationChange: (String) -> Unit,
    streamScale: Int,
    onStreamScaleChange: (Int) -> Unit,
    quality: Int,
    onQualityChange: (Int) -> Unit,
) {
    val context = LocalContext.current
    val fpsChoices = remember { supportedFpsChoices(context) }
    val minMbps = Prefs.MIN_BITRATE_KBPS / 1000f
    val maxMbps = Prefs.MAX_BITRATE_KBPS / 1000f
    val mode = displayModeFor(screenOn, penOn, touchOn)
    val showSpeed = mode == DisplayMode.Touchpad

    Surface(
        shape = MaterialTheme.shapes.extraLarge,
        color = MaterialTheme.colorScheme.surfaceContainerLow,
        // It floats over the video, so a shadow keeps it apart from a busy picture.
        shadowElevation = 6.dp,
        modifier = Modifier.width(378.dp),
    ) {
        val scroll = androidx.compose.foundation.rememberScrollState()
        var viewportPx by remember { mutableIntStateOf(0) }
        Box(Modifier.onSizeChanged { viewportPx = it.height }) {
        Column(
            modifier = Modifier
                .verticalScroll(scroll)
                .padding(12.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            // The mode, named from the three switches below.
            SettingsCard(MaterialTheme.shapes.extraLarge) {
                Text(
                    mode.label,
                    style = MaterialTheme.typography.titleLarge,
                    color = MaterialTheme.colorScheme.primary,
                )
                Text(
                    mode.description,
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }

            // The three switches: Screen, Pen, Touchscreen. Touchscreen needs the screen.
            Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
                SettingsSwitchCard(
                    shape = groupShape(0, 3),
                    headline = "Screen",
                    supporting = "The tablet shows the PC's screen.",
                    checked = screenOn,
                    onCheckedChange = onScreenChange,
                )
                SettingsSwitchCard(
                    shape = groupShape(1, 3),
                    headline = "Pen",
                    supporting = "The pen draws on the picture, or moves the PC's screen when Screen is off.",
                    checked = penOn,
                    onCheckedChange = onPenChange,
                )
                SettingsSwitchCard(
                    shape = groupShape(2, 3),
                    headline = "Touchscreen",
                    supporting = "Fingers act on the screen. Needs Screen on.",
                    checked = touchOn,
                    onCheckedChange = onTouchChange,
                    enabled = screenOn,
                )
            }

            // Two switches as one group, spaced like the three above. Open app: the PC reads it before the app runs.
            Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
                SettingsSwitchCard(
                    shape = groupShape(0, 2),
                    headline = "Open app when plugged in",
                    supporting = "Open this app as soon as the PC sees the tablet.",
                    checked = openOnPlug,
                    onCheckedChange = onOpenOnPlugChange,
                )
                SettingsSwitchCard(
                    shape = groupShape(1, 2),
                    headline = "Leave cursor where pen lifts",
                    supporting = "On: the mouse cursor stays where the pen was lifted. Off: the mouse stays where it was.",
                    checked = leaveCursor,
                    onCheckedChange = onLeaveCursorChange,
                )
            }

            // What the PC sends: resolution, rotation, sharpness and stream detail. The host applies them as they change.
            Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
                SettingsCard(groupShape(0, 4)) {
                    SettingsTitle("Resolution", "Native matches the tablet. Smaller sizes need less bandwidth.")
                    ConnectedChoice(
                        options = displayOptions,
                        selected = displayChoice,
                        label = { if (it.first == 0) "Native" else "${it.first} × ${it.second}" },
                        onSelect = onDisplayChange,
                        restingColor = MaterialTheme.colorScheme.surfaceContainerLow,
                    )
                }
                SettingsCard(groupShape(1, 4)) {
                    SettingsTitle("Rotation", "Auto follows the tablet. Portrait: hold the tablet upright.")
                    ConnectedChoice(
                        options = rotationOptions,
                        selected = rotation,
                        label = { rotationLabel(it) },
                        onSelect = onRotationChange,
                        restingColor = MaterialTheme.colorScheme.surfaceContainerLow,
                    )
                }
                SettingsCard(groupShape(2, 4)) {
                    SettingsTitle("Sharpness", "How crisp text and edges look. Softer is lighter on a weak cable.")
                    Slider(
                        value = (Prefs.MAX_QUALITY - quality).toFloat(),
                        onValueChange = { onQualityChange(Prefs.MAX_QUALITY - it.roundToInt()) },
                        valueRange = 0f..(Prefs.MAX_QUALITY - Prefs.MIN_QUALITY).toFloat(),
                        steps = Prefs.MAX_QUALITY - Prefs.MIN_QUALITY - 1,
                        colors = SliderDefaults.colors(
                            thumbColor = MaterialTheme.colorScheme.primary,
                            activeTrackColor = MaterialTheme.colorScheme.primary,
                        ),
                    )
                }
                SettingsCard(groupShape(3, 4)) {
                    SettingsTitle("Stream detail", "Full sends every pixel. Half sends a quarter and the tablet scales it up: less lag, softer text.")
                    ConnectedChoice(
                        options = streamScaleOptions,
                        selected = streamScale,
                        label = { if (it == 1) "Full" else "Half" },
                        onSelect = onStreamScaleChange,
                        restingColor = MaterialTheme.colorScheme.surfaceContainerLow,
                    )
                }
            }

            // The picture: bitrate and frame rate, in every mode.
            Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
                SettingsCard(groupShape(0, 2)) {
                    SettingsRow(headline = "Bitrate", supporting = "Max data sent each second.") {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            FilledTonalIconButton(
                                onClick = {
                                    val next = ((bitrateMbps / 5f).roundToInt() * 5 - 5).toFloat()
                                    onBitrateChange(next.coerceIn(minMbps, maxMbps))
                                },
                                shapes = IconButtonDefaults.shapes(),
                                enabled = bitrateMbps > minMbps,
                            ) { Icon(Icons.Filled.Remove, contentDescription = "Lower bitrate") }
                            Text(
                                "${bitrateMbps.roundToInt()} Mbps",
                                style = MaterialTheme.typography.titleMedium,
                                color = MaterialTheme.colorScheme.onSurface,
                                textAlign = TextAlign.Center,
                                modifier = Modifier.width(80.dp),
                            )
                            FilledTonalIconButton(
                                onClick = {
                                    val next = ((bitrateMbps / 5f).roundToInt() * 5 + 5).toFloat()
                                    onBitrateChange(next.coerceIn(minMbps, maxMbps))
                                },
                                shapes = IconButtonDefaults.shapes(),
                                enabled = bitrateMbps < maxMbps,
                            ) { Icon(Icons.Filled.Add, contentDescription = "Raise bitrate") }
                        }
                    }
                }
                SettingsCard(groupShape(1, 2)) {
                    SettingsTitle("Frame rate", "Pictures per second. 60 suits most work; higher is smoother but heavier.")
                    ConnectedChoice(
                        options = fpsChoices,
                        selected = fpsChoice,
                        label = { "$it" },
                        onSelect = onFpsChange,
                        restingColor = MaterialTheme.colorScheme.surfaceContainerLow,
                    )
                }
            }

            // Touchpad speed, only in Touchpad mode, then the stats.
            Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
                val count = if (showSpeed) 2 else 1
                var index = 0
                if (showSpeed) {
                    SettingsCard(groupShape(index++, count)) {
                        Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.fillMaxWidth()) {
                            SettingsHeadline("Touchpad speed")
                            Spacer(Modifier.weight(1f))
                            Text(
                                "$touchpadSpeed%",
                                style = MaterialTheme.typography.titleMedium,
                                color = MaterialTheme.colorScheme.onSurface,
                            )
                        }
                        Slider(
                            value = touchpadSpeed.toFloat(),
                            onValueChange = { onTouchpadSpeedChange((it / 5f).roundToInt() * 5) },
                            valueRange = 25f..300f,
                            colors = SliderDefaults.colors(
                                thumbColor = MaterialTheme.colorScheme.primary,
                                activeTrackColor = MaterialTheme.colorScheme.primary,
                            ),
                        )
                    }
                }
                SettingsSwitchCard(
                    shape = groupShape(index, count),
                    headline = "Show stats overlay",
                    supporting = "Frame rate and bitrate in the corner while streaming.",
                    checked = showStats,
                    onCheckedChange = onShowStatsChange,
                )
            }

            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
                // A tonal button: it has its own container, so it reads as a button, not a label.
                FilledTonalButton(onClick = onAboutClick, shapes = ButtonDefaults.shapes()) {
                    Text("About", style = MaterialTheme.typography.labelLarge)
                }
            }
        }
        // The scrollbar: a thin thumb on the right edge, only while the panel has more than fits.
        if (scroll.maxValue > 0 && viewportPx > 0) {
            val density = LocalDensity.current
            val contentPx = viewportPx + scroll.maxValue
            val minThumbPx = with(density) { 32.dp.toPx() }.toInt()
            val thumbPx = maxOf(viewportPx * viewportPx / contentPx, minThumbPx)
            val offsetPx = (viewportPx - thumbPx) * scroll.value / scroll.maxValue
            Box(
                Modifier
                    .align(Alignment.TopEnd)
                    .padding(end = 4.dp)
                    .offset { IntOffset(0, offsetPx) }
                    .width(4.dp)
                    .height(with(density) { thumbPx.toDp() })
                    .clip(CircleShape)
                    .background(MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.5f)),
            )
        }
        }
    }
}

/// The picture the host renders, kept together so one change sends all of it.
private data class PictureSettings(val quality: Int, val streamScale: Int, val rotation: String)

/// The resolutions offered for the virtual display: the tablet's own size (0 x 0), then two smaller
/// sizes with the same aspect ratio, so a 16:10 tablet, a 16:9 one and a phone each get their own steps.
internal fun displayOptionsFor(native: Pair<Int, Int>): List<Pair<Int, Int>> {
    val long = maxOf(native.first, native.second)
    val short = minOf(native.first, native.second)
    if (long <= 0 || short <= 0) return listOf(0 to 0, 1920 to 1200, 1280 to 800)
    // Even sizes, which the encoder needs.
    fun step(numerator: Int, denominator: Int): Pair<Int, Int> =
        (long * numerator / denominator and 1.inv()) to (short * numerator / denominator and 1.inv())
    return listOf(0 to 0, step(3, 4), step(1, 2))
}

private val rotationOptions = listOf("auto", "landscape", "portrait")
private val streamScaleOptions = listOf(1, 2)

private fun rotationLabel(value: String): String = when (value) {
    "auto" -> "Auto"
    "portrait" -> "Portrait"
    else -> "Landscape"
}

/// One key and value on a line: the key muted, the value in the body colour. A value with an
/// action is a link: it takes the accent colour and a tap.
@Composable
private fun AboutFact(key: String, value: String, onClick: (() -> Unit)? = null) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(key, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
        Text(
            value,
            style = MaterialTheme.typography.titleSmall,
            color = if (onClick != null) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurface,
            modifier = if (onClick != null) Modifier.clickable(role = Role.Button, onClick = onClick) else Modifier,
        )
    }
}
