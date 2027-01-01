package com.tabkeypad

import android.graphics.Color
import org.json.JSONArray
import org.json.JSONObject

/** ボタンの押下をPCへ送らず、タブレット側で始める動作 */
enum class LocalAction { TURN_OFF, SLEEP, OPEN_KEYBOARD, CLOSE_KEYBOARD }

/** 押せるボタン1個の表示内容。キーの割り当てはPC側だけが持つ */
class PadKey(
    val id: String, val label: String, val color: Int, val modifier: String?,
    val image: Int?, val isIcon: Boolean, val showsLabel: Boolean, val action: LocalAction?,
    val shifted: String?, val notch: Int
)

/** マス目に置くパーツ。UP/DOWN組はkeysが2個になる */
class PadCell(
    val x: Int, val y: Int, val w: Int, val h: Int,
    val keys: List<PadKey>, val isVertical: Boolean
)

/** 全画面のキーボード。座標はwidthとheightに対する割合 */
class Keyboard(val width: Int, val height: Int, val cells: List<PadCell>)

class PadPage(val name: String, val cells: List<PadCell>)

class Pad(
    val cellSize: Int, val columns: Int, val rows: Int,
    val hasFixedRow: Boolean, val fixed: List<PadCell>, val pages: List<PadPage>,
    val keyboard: Keyboard?
) {
    /** 固定列の表示中は、ページ側の最上段を隠す */
    fun visibleCells(page: Int): List<PadCell> {
        val cells = pages[page].cells
        return if (hasFixedRow) fixed + cells.filter { it.y > 0 } else cells
    }

    companion object {
        private val DEFAULT_COLOR = Color.rgb(0x2b, 0x2b, 0x2e)

        fun parse(json: JSONObject) = Pad(
            json.getInt("cell"), json.getInt("columns"), json.getInt("rows"),
            json.getBoolean("fixedRow"), parseCells(json.getJSONArray("fixed")),
            json.getJSONArray("pages").objects().map { PadPage(it.getString("name"), parseCells(it.getJSONArray("buttons"))) },
            json.optJSONObject("keyboard")?.let { Keyboard(it.getInt("w"), it.getInt("h"), parseCells(it.getJSONArray("keys"))) }
        )

        private fun parseCells(array: JSONArray) = array.objects().map {
            val parts = it.optJSONArray("parts")
            PadCell(
                it.getInt("x"), it.getInt("y"), it.getInt("w"), it.getInt("h"),
                parts?.objects()?.map(::parseKey) ?: listOf(parseKey(it)), it.optBoolean("vertical")
            )
        }

        private fun parseKey(json: JSONObject) = PadKey(
            json.getString("id"), json.getString("label"), parseColor(json.getString("color")),
            if (json.has("mod")) json.getString("mod") else null,
            if (json.has("image")) json.getInt("image") else null,
            json.optBoolean("icon"), json.optBoolean("showLabel"), parseAction(json),
            if (json.has("shift")) json.getString("shift") else null, json.optInt("notch")
        )

        private fun parseAction(json: JSONObject) = when {
            json.optBoolean("off") -> LocalAction.TURN_OFF
            json.optBoolean("sleep") -> LocalAction.SLEEP
            json.optBoolean("openKeyboard") -> LocalAction.OPEN_KEYBOARD
            json.optBoolean("back") -> LocalAction.CLOSE_KEYBOARD
            else -> null
        }

        private fun parseColor(text: String) = try {
            Color.parseColor(text)
        } catch (_: IllegalArgumentException) {
            DEFAULT_COLOR
        }
    }
}

fun JSONArray.objects(): List<JSONObject> = List(length()) { getJSONObject(it) }

fun JSONArray.strings(): Set<String> = List(length()) { getString(it) }.toSet()
