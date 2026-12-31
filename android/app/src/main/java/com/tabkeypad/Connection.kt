package com.tabkeypad

import android.os.Handler
import android.os.Looper
import android.util.Log
import org.json.JSONException
import org.json.JSONObject
import java.io.IOException
import java.net.InetSocketAddress
import java.net.Socket
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit

/** PCとの1行1JSONの通信。切れたら自動でつなぎ直す。通知はUIスレッドで届く */
class Connection(
    private val token: String,
    private val onMessage: (JSONObject) -> Unit,
    private val onDisconnected: () -> Unit
) {
    private val handler = Handler(Looper.getMainLooper())
    private val writer = Executors.newSingleThreadScheduledExecutor()

    @Volatile
    private var socket: Socket? = null

    @Volatile
    private var isClosed = false

    init {
        Thread(::run, "connection").start()
        writer.scheduleWithFixedDelay({ write(PING) }, PING_INTERVAL, PING_INTERVAL, TimeUnit.MILLISECONDS)
    }

    fun send(message: JSONObject) {
        if (!isClosed) {
            writer.execute { write(message.toString()) }
        }
    }

    fun close() {
        isClosed = true
        handler.removeCallbacksAndMessages(null)
        writer.shutdownNow()
        closeSocket()
    }

    private fun run() {
        while (!isClosed) {
            try {
                Socket().use { connect(it) }
            } catch (error: IOException) {
                Log.d(TAG, "接続できません: ${error.message}")
            } catch (error: JSONException) {
                Log.w(TAG, "不正な受信データ", error)
            }
            socket = null
            if (!isClosed) {
                handler.post(onDisconnected)
                Thread.sleep(RETRY_INTERVAL)
            }
        }
    }

    private fun connect(newSocket: Socket) {
        newSocket.connect(InetSocketAddress("127.0.0.1", PORT), TIMEOUT)
        newSocket.tcpNoDelay = true
        // PCが応答しなくなったら切断とみなす
        newSocket.soTimeout = TIMEOUT
        val hello = JSONObject().put("t", "hello").put("token", token).toString()
        newSocket.getOutputStream().write((hello + "\n").toByteArray())
        socket = newSocket
        if (isClosed) {
            return
        }
        val reader = newSocket.getInputStream().bufferedReader()
        while (!isClosed) {
            val message = JSONObject(reader.readLine() ?: return)
            if (message.getString("t") != "pong") {
                handler.post { if (!isClosed) onMessage(message) }
            }
        }
    }

    private fun write(line: String) {
        val target = socket ?: return
        try {
            target.getOutputStream().write((line + "\n").toByteArray())
        } catch (error: IOException) {
            Log.d(TAG, "送信できません: ${error.message}")
            closeSocket()
        }
    }

    private fun closeSocket() {
        try {
            socket?.close()
        } catch (error: IOException) {
            Log.d(TAG, "切断時のエラー: ${error.message}")
        }
    }

    private companion object {
        const val TAG = "TabKeyPad"
        const val PORT = 49731
        const val TIMEOUT = 2000
        const val RETRY_INTERVAL = 1000L
        const val PING_INTERVAL = 500L
        const val PING = "{\"t\":\"ping\"}"
    }
}
