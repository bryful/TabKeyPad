package com.tabkeypad

import android.app.Activity
import android.content.Intent
import android.graphics.BitmapFactory
import android.media.AudioManager
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.VibrationEffect
import android.os.Vibrator
import android.util.Base64
import android.util.Log
import android.view.MotionEvent
import android.view.View
import android.view.WindowManager
import org.json.JSONException
import org.json.JSONObject

class MainActivity : Activity() {
    private lateinit var view: PadView
    private var connection: Connection? = null
    private val handler = Handler(Looper.getMainLooper())
    private val dim = Runnable { setBrightness(DIM_BRIGHTNESS) }
    private val off = Runnable(::turnOff)
    private var dimMinutes = DEFAULT_DIM_MINUTES
    private var offMinutes = DEFAULT_OFF_MINUTES
    private var vibration = DEFAULT_VIBRATION
    private var sound = DEFAULT_SOUND
    private var isTouching = false
    private var isOff = false
    private var isIgnoringTouch = false

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        view = PadView(this, { connection?.send(it) }, ::turnOff, ::giveFeedback)
        setContentView(view)
        // 最初の1打から遅れずに鳴らす
        getSystemService(AudioManager::class.java).loadSoundEffects()
        saveToken(intent)
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        saveToken(intent)
    }

    override fun onResume() {
        super.onResume()
        val token = preferences().getString(TOKEN, "") ?: ""
        connection = Connection(token, ::handleMessage, view::showDisconnected)
        isTouching = false
        isIgnoringTouch = false
        wake()
    }

    override fun onPause() {
        // 切断するとPC側が押下中のキーをすべて解放する
        connection?.close()
        connection = null
        view.showDisconnected()
        handler.removeCallbacks(dim)
        handler.removeCallbacks(off)
        super.onPause()
    }

    override fun dispatchTouchEvent(event: MotionEvent): Boolean {
        // 暗いときの1打も捨てずに、そのままボタンへ渡す
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                isTouching = true
                // 消灯中はボタンが見えないので、最初の1打は画面を戻すだけにする
                isIgnoringTouch = isOff
                wake()
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                isTouching = false
                if (!isOff) {
                    wake()
                }
            }
        }
        return isIgnoringTouch || super.dispatchTouchEvent(event)
    }

    /** 明るさを戻し、触れていなければ暗くするまでの時間を数え直す */
    private fun wake() {
        isOff = false
        view.isBlank = false
        setBrightness(WindowManager.LayoutParams.BRIGHTNESS_OVERRIDE_NONE)
        handler.removeCallbacks(dim)
        handler.removeCallbacks(off)
        if (isTouching) {
            return
        }
        if (dimMinutes > 0) {
            handler.postDelayed(dim, dimMinutes * 60_000L)
        }
        if (offMinutes > 0) {
            handler.postDelayed(off, offMinutes * 60_000L)
        }
    }

    /** 見た目だけ消す。本当に消すと、触っても点かず、ロックの解除も必要になる */
    private fun turnOff() {
        handler.removeCallbacks(dim)
        handler.removeCallbacks(off)
        isOff = true
        view.isBlank = true
        setBrightness(WindowManager.LayoutParams.BRIGHTNESS_OVERRIDE_OFF)
    }

    /** 強弱を変えられない端末が多いため、長さで差をつける */
    private fun vibrate() {
        if (vibration > 0) {
            val duration = VIBRATION_TIMES[(vibration - 1).coerceIn(VIBRATION_TIMES.indices)]
            getSystemService(Vibrator::class.java).vibrate(VibrationEffect.createOneShot(duration, VibrationEffect.DEFAULT_AMPLITUDE))
        }
    }

    private fun playClick() {
        if (sound > 0) {
            // 音量を渡すと、端末の「タッチ操作音」がオフでも鳴る
            getSystemService(AudioManager::class.java).playSoundEffect(AudioManager.FX_KEY_CLICK, SOUND_VOLUMES[(sound - 1).coerceIn(SOUND_VOLUMES.indices)])
        }
    }

    private fun giveFeedback() {
        playClick()
        vibrate()
    }

    private fun wakeUnlessOff() {
        if (!isOff) {
            wake()
        }
    }

    private fun setBrightness(value: Float) {
        val attributes = window.attributes
        if (attributes.screenBrightness != value) {
            attributes.screenBrightness = value
            window.attributes = attributes
        }
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) {
            hideSystemBars()
        }
    }

    @Suppress("DEPRECATION") // Android 8から同じ方法で動くため、こちらを使う
    private fun hideSystemBars() {
        window.decorView.systemUiVisibility = View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY or
            View.SYSTEM_UI_FLAG_FULLSCREEN or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION or
            View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN or View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION or
            View.SYSTEM_UI_FLAG_LAYOUT_STABLE
    }

    private fun handleMessage(message: JSONObject) {
        try {
            when (message.getString("t")) {
                "layout" -> {
                    view.showPad(Pad.parse(message))
                    dimMinutes = message.optInt("dimMinutes", DEFAULT_DIM_MINUTES)
                    offMinutes = message.optInt("offMinutes", DEFAULT_OFF_MINUTES)
                    vibration = message.optInt("vibration", DEFAULT_VIBRATION)
                    sound = message.optInt("sound", DEFAULT_SOUND)
                    wakeUnlessOff()
                }
                "image" -> showImage(message)
                "page" -> {
                    view.showPage(message.getInt("i"))
                    wakeUnlessOff()
                }
                "screen" -> if (message.getBoolean("on")) wake() else turnOff()
                "mods" -> view.showModifiers(message.getJSONArray("once").strings(), message.getJSONArray("locked").strings())
            }
        } catch (error: JSONException) {
            Log.w("TabKeyPad", "不正な受信データ", error)
        }
    }

    private fun showImage(message: JSONObject) {
        val bytes = Base64.decode(message.getString("data"), Base64.DEFAULT)
        BitmapFactory.decodeByteArray(bytes, 0, bytes.size)?.let { view.showImage(message.getInt("i"), it) }
    }

    private fun saveToken(intent: Intent) {
        // PC側がadbで起動するときに渡す
        intent.getStringExtra(TOKEN)?.let { preferences().edit().putString(TOKEN, it).apply() }
    }

    private fun preferences() = getSharedPreferences("connection", MODE_PRIVATE)

    private companion object {
        const val TOKEN = "token"
        const val DEFAULT_DIM_MINUTES = 5
        const val DEFAULT_OFF_MINUTES = 10
        const val DEFAULT_VIBRATION = 2
        val VIBRATION_TIMES = longArrayOf(80, 120, 200)
        const val DEFAULT_SOUND = 2
        val SOUND_VOLUMES = floatArrayOf(0.15f, 0.4f, 1f)
        const val DIM_BRIGHTNESS = 0.03f // 暗い状態でもボタンの文字を読める明るさ
    }
}
