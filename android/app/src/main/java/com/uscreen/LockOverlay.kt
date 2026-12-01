package com.uscreen

import android.content.Context
import android.content.Intent
import android.graphics.Color
import android.graphics.PixelFormat
import android.os.Build
import android.provider.Settings
import android.view.Gravity
import android.view.WindowManager
import android.widget.Button
import android.widget.LinearLayout
import android.widget.TextView

/**
 * A full-screen cover drawn over every other app while the PC is locked.
 *
 * The activity cannot be brought to the front from the background on its
 * own, so this window does the covering: it sits above whatever app is in
 * front, swallows every touch and key, and its Unlock button brings UScreen
 * back to ask for the tablet's pattern or fingerprint. It needs the user's
 * "Display over other apps" permission.
 */
object LockOverlay {
    /** Intent extra: open the app and go straight to the unlock prompt. */
    const val EXTRA_REQUEST_UNLOCK = "request_unlock"

    private var view: LinearLayout? = null

    fun canShow(context: Context): Boolean = Settings.canDrawOverlays(context)

    fun show(context: Context) {
        if (view != null || !canShow(context)) return
        val app = context.applicationContext

        val root = LinearLayout(app).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER
            setBackgroundColor(Color.BLACK)
            // Clickable makes the cover take the touches instead of letting
            // them fall through to the app beneath.
            isClickable = true
            setPadding(48, 48, 48, 48)
        }
        val title = TextView(app).apply {
            text = "UScreen is locked"
            setTextColor(Color.WHITE)
            textSize = 24f
            gravity = Gravity.CENTER
        }
        val message = TextView(app).apply {
            text = "The computer's screen is locked. Unlock to continue."
            setTextColor(0xB3FFFFFF.toInt())
            textSize = 16f
            gravity = Gravity.CENTER
            setPadding(0, 16, 0, 32)
        }
        val button = Button(app).apply {
            text = "Unlock"
            setOnClickListener { openForUnlock(app) }
        }
        root.addView(title)
        root.addView(message)
        root.addView(button)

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
    }

    fun hide(context: Context) {
        val v = view ?: return
        view = null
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
