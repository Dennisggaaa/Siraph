package com.suraph.loader

import android.animation.ObjectAnimator
import android.animation.ValueAnimator
import android.app.AlertDialog
import android.content.Intent
import android.content.pm.PackageManager
import android.graphics.Color
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.view.View
import android.view.animation.AccelerateDecelerateInterpolator
import android.widget.Button
import android.widget.TextView
import android.widget.Toast
import androidx.appcompat.app.AppCompatActivity

class MainActivity : AppCompatActivity() {

    companion object {
        private const val TAG       = "Suraph"
        private const val TARGET_PKG = "com.axlebolt.standoff2"

        init {
            try {
                System.loadLibrary("suraph")
                Log.d(TAG, "suraph.so loaded")
            } catch (e: UnsatisfiedLinkError) {
                Log.e(TAG, "suraph.so load failed: ${e.message}")
            }
        }

        @JvmStatic
        fun onInjectionStatus(status: String) {
            Log.d(TAG, "Injection status: $status")
        }
    }

    // ── JNI declarations ──────────────────────────────────────────────────
    private external fun nativeInit(): Boolean
    private external fun nativeInject(targetPid: Int): Boolean
    private external fun nativeGetVersion(): String
    private external fun nativeIsHookActive(): Boolean
    private external fun nativeIsCameraResolved(): Boolean

    private lateinit var btnStart:    Button
    private lateinit var tvStatus:    TextView
    private lateinit var tvVersion:   TextView
    private lateinit var tvRootStatus: TextView

    private val handler = Handler(Looper.getMainLooper())

    // Polls hook + camera state every second after injection.
    private val statusPoller = object : Runnable {
        override fun run() {
            if (nativeIsHookActive()) {
                val camOk = nativeIsCameraResolved()
                tvStatus.text = if (camOk) "✓ ACTIVE  |  CAMERA OK" else "✓ ACTIVE  |  CAMERA..."
                tvStatus.setTextColor(
                    if (camOk) Color.parseColor("#00FF9F") else Color.parseColor("#FFD700")
                )
                handler.postDelayed(this, 1000)
            }
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        if (!RootChecker.isRooted() && !RootChecker.isRootedForPackages(this)) {
            showNoRootDialog()
            return
        }

        setContentView(R.layout.activity_main)
        setupViews()
        startGlowAnimation()
        checkGameInstalled()
    }

    private fun setupViews() {
        btnStart     = findViewById(R.id.btnStart)
        tvStatus     = findViewById(R.id.tvStatus)
        tvVersion    = findViewById(R.id.tvVersion)
        tvRootStatus = findViewById(R.id.tvRootStatus)

        tvRootStatus.text = "✓ ROOT DETECTED"
        tvRootStatus.setTextColor(Color.parseColor("#00FF9F"))

        try {
            tvVersion.text = "v${nativeGetVersion()}"
        } catch (e: Exception) {
            tvVersion.text = "v1.0.0"
        }

        btnStart.setOnClickListener { onStartClicked() }
    }

    private fun onStartClicked() {
        btnStart.isEnabled = false
        tvStatus.text = "LAUNCHING..."
        tvStatus.setTextColor(Color.parseColor("#FFD700"))

        val gamePid = getGamePid()
        if (gamePid > 0) {
            performInjection(gamePid)
        } else {
            launchGame()
            handler.postDelayed({
                val pid = waitForGame()
                if (pid > 0) {
                    performInjection(pid)
                } else {
                    runOnUiThread {
                        tvStatus.text = "GAME NOT FOUND"
                        tvStatus.setTextColor(Color.parseColor("#FF4444"))
                        btnStart.isEnabled = true
                    }
                }
            }, 4000)
        }
    }

    private fun launchGame() {
        try {
            val intent = packageManager.getLaunchIntentForPackage(TARGET_PKG)
            if (intent != null) {
                intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
                startActivity(intent)
                tvStatus.text = "GAME LAUNCHING..."
            } else {
                tvStatus.text = "STANDOFF 2 NOT INSTALLED"
                tvStatus.setTextColor(Color.parseColor("#FF4444"))
                btnStart.isEnabled = true
            }
        } catch (e: Exception) {
            Log.e(TAG, "Launch failed: ${e.message}")
            tvStatus.text = "LAUNCH FAILED"
            tvStatus.setTextColor(Color.parseColor("#FF4444"))
            btnStart.isEnabled = true
        }
    }

    private fun getGamePid(): Int {
        return try {
            val proc = Runtime.getRuntime().exec(arrayOf("pgrep", "-f", TARGET_PKG))
            val pidStr = proc.inputStream.bufferedReader().readLine()?.trim()
            proc.destroy()
            pidStr?.toIntOrNull() ?: -1
        } catch (e: Exception) { -1 }
    }

    private fun waitForGame(): Int {
        for (i in 0..20) {
            val pid = getGamePid()
            if (pid > 0) return pid
            Thread.sleep(500)
        }
        return -1
    }

    private fun performInjection(pid: Int) {
        Thread {
            val success = try { nativeInject(pid) } catch (e: Exception) {
                Log.e(TAG, "Inject exception: ${e.message}"); false
            }
            runOnUiThread {
                if (success) {
                    tvStatus.text = "✓ INJECTED"
                    tvStatus.setTextColor(Color.parseColor("#00FF9F"))
                    Toast.makeText(this,
                        "Suraph active — double-tap center to open menu",
                        Toast.LENGTH_LONG).show()
                    // Start polling for hook + camera status
                    handler.postDelayed(statusPoller, 2000)
                } else {
                    tvStatus.text = "INJECTION FAILED"
                    tvStatus.setTextColor(Color.parseColor("#FF4444"))
                    btnStart.isEnabled = true
                }
            }
        }.start()
    }

    private fun checkGameInstalled() {
        val installed = try {
            packageManager.getPackageInfo(TARGET_PKG, 0); true
        } catch (_: PackageManager.NameNotFoundException) { false }

        if (!installed) {
            tvStatus.text = "STANDOFF 2 NOT INSTALLED"
            tvStatus.setTextColor(Color.parseColor("#FF6B6B"))
        } else {
            tvStatus.text = "READY"
            tvStatus.setTextColor(Color.parseColor("#00FF9F"))
        }
    }

    private fun startGlowAnimation() {
        ObjectAnimator.ofFloat(btnStart, "alpha", 0.70f, 1.00f).apply {
            duration = 1200
            repeatMode  = ValueAnimator.REVERSE
            repeatCount = ValueAnimator.INFINITE
            interpolator = AccelerateDecelerateInterpolator()
        }.start()
    }

    private fun showNoRootDialog() {
        AlertDialog.Builder(this)
            .setTitle("Root Required")
            .setMessage("Suraph requires root access (Magisk/Su).\n\nPlease root your device and try again.")
            .setPositiveButton("EXIT") { _, _ -> finish() }
            .setCancelable(false)
            .show()
    }

    override fun onDestroy() {
        super.onDestroy()
        handler.removeCallbacks(statusPoller)
    }
}
