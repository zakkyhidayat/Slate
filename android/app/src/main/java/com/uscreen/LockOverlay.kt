package com.uscreen

import android.content.Context
import android.content.Intent
import android.graphics.PixelFormat
import android.os.Build
import android.provider.Settings
import android.view.WindowManager
import androidx.compose.ui.platform.ComposeView
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleOwner
import androidx.lifecycle.LifecycleRegistry
import androidx.lifecycle.ViewModelStore
import androidx.lifecycle.ViewModelStoreOwner
import androidx.lifecycle.setViewTreeLifecycleOwner
import androidx.lifecycle.setViewTreeViewModelStoreOwner
import androidx.savedstate.SavedStateRegistry
import androidx.savedstate.SavedStateRegistryController
import androidx.savedstate.SavedStateRegistryOwner
import androidx.savedstate.setViewTreeSavedStateRegistryOwner

/**
 * A full-screen cover drawn over every other app while the PC is locked.
 *
 * The activity cannot be brought to the front from the background on its
 * own, so this window does the covering: it sits above whatever app is in
 * front, swallows every touch and key, and its Unlock button brings UScreen
 * back to ask for the tablet's pattern or fingerprint. It needs the user's
 * "Display over other apps" permission.
 *
 * It shows the same [LockScreen] as the app does, so the two never differ.
 */
object LockOverlay {
    /** Intent extra: open the app and go straight to the unlock prompt. */
    const val EXTRA_REQUEST_UNLOCK = "request_unlock"

    private var view: ComposeView? = null
    private var owner: OverlayOwner? = null

    fun canShow(context: Context): Boolean = Settings.canDrawOverlays(context)

    fun show(context: Context) {
        if (view != null || !canShow(context)) return
        val app = context.applicationContext

        // A window outside any Activity has no lifecycle or saved state of
        // its own, and Compose needs both: the owner supplies them.
        val lifecycleOwner = OverlayOwner().also { it.start() }
        val root = ComposeView(app).apply {
            setViewTreeLifecycleOwner(lifecycleOwner)
            setViewTreeSavedStateRegistryOwner(lifecycleOwner)
            setViewTreeViewModelStoreOwner(lifecycleOwner)
            setContent {
                UScreenTheme {
                    LockScreen(onUnlock = { openForUnlock(app) })
                }
            }
        }

        val params = WindowManager.LayoutParams(
            WindowManager.LayoutParams.MATCH_PARENT,
            WindowManager.LayoutParams.MATCH_PARENT,
            if (Build.VERSION.SDK_INT >= 26) {
                WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY
            } else {
                @Suppress("DEPRECATION")
                WindowManager.LayoutParams.TYPE_PHONE
            },
            WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN or
                WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS,
            PixelFormat.OPAQUE
        )
        app.getSystemService(WindowManager::class.java).addView(root, params)
        view = root
        owner = lifecycleOwner
    }

    fun hide(context: Context) {
        val v = view ?: return
        view = null
        owner?.stop()
        owner = null
        try {
            context.applicationContext.getSystemService(WindowManager::class.java).removeView(v)
        } catch (_: Exception) {
            // Already gone (the window was removed by the system).
        }
    }

    private fun openForUnlock(context: Context) {
        context.startActivity(
            Intent(context, MainActivity::class.java)
                .addFlags(
                    Intent.FLAG_ACTIVITY_NEW_TASK or
                        Intent.FLAG_ACTIVITY_SINGLE_TOP or
                        Intent.FLAG_ACTIVITY_REORDER_TO_FRONT
                )
                .putExtra(EXTRA_REQUEST_UNLOCK, true)
        )
    }
}

/** The lifecycle, saved state and view model the overlay's Compose content needs. */
private class OverlayOwner : LifecycleOwner, SavedStateRegistryOwner, ViewModelStoreOwner {
    private val registry = LifecycleRegistry(this)
    private val savedState = SavedStateRegistryController.create(this)
    private val store = ViewModelStore()

    override val lifecycle: Lifecycle get() = registry
    override val savedStateRegistry: SavedStateRegistry get() = savedState.savedStateRegistry
    override val viewModelStore: ViewModelStore get() = store

    fun start() {
        savedState.performAttach()
        savedState.performRestore(null)
        registry.currentState = Lifecycle.State.RESUMED
    }

    fun stop() {
        registry.currentState = Lifecycle.State.DESTROYED
        store.clear()
    }
}
