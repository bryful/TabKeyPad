package com.tabkeypad

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Path
import android.graphics.Rect
import android.graphics.RectF
import android.graphics.Typeface
import android.view.MotionEvent
import android.view.View
import org.json.JSONObject
import kotlin.math.max
import kotlin.math.min

/** タブとボタンを描き、指ごとの押下と解放を送る。寸法はモックと同じdp */
@SuppressLint("ViewConstructor")
class PadView(
    context: Context, private val send: (JSONObject) -> Unit, private val turnOff: () -> Unit,
    private val sleep: () -> Unit, private val giveFeedback: () -> Unit
) : View(context) {
    /** 消灯中は真っ黒にする */
    var isBlank = false
        set(value) {
            if (field != value) {
                field = value
                invalidate()
            }
        }

    /** lowerはEnterの下段。上段より左端が内側にある */
    private class Target(val key: PadKey, val rect: RectF, val lower: RectF? = null) {
        fun contains(x: Float, y: Float) = rect.contains(x, y) || lower?.contains(x, y) == true
    }

    private class Frame(val rect: RectF)
    private class Tab(val page: Int, val name: String, val rect: RectF)

    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val stroke = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE }
    private val text = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        textAlign = Paint.Align.CENTER
        typeface = Typeface.DEFAULT_BOLD
    }
    private val rect = RectF()
    private val source = Rect()
    private val clip = Path()
    private val joined = Path()
    private val imagePaint = Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG)
    private val images = HashMap<Int, Bitmap>()

    private var pad: Pad? = null
    private var page = 0
    private var isConnected = false
    private var isKeyboardShown = false
    private var isPagePending = false // ページの切り替えを要求し、PCの応答を待っている
    private var pageRequest = 0 // 最後に送ったページ要求の番号
    private var pageVersion = 0 // 表示中のページの番号。PCが切り替えるたびに変わり、0はまだ届いていない
    private var onceKeys = emptySet<String>()
    private var lockedKeys = emptySet<String>()

    private var unit = 1f // 1dpに相当する画素数。画面に収まらない場合は縮める
    private var targets = emptyList<Target>()
    private var frames = emptyList<Frame>()
    private var tabs = emptyList<Tab>()
    private val touches = HashMap<Int, PadKey>()

    fun showPad(newPad: Pad) {
        pad = newPad
        images.clear()
        page = page.coerceIn(newPad.pages.indices)
        isKeyboardShown = isKeyboardShown && newPad.keyboard != null
        isConnected = true
        pageVersion = 0 // 続けて届くpageで決まる。別のPCの番号を持ち越さない
        arrange()
    }

    fun showImage(index: Int, image: Bitmap) {
        images[index] = image
        invalidate()
    }

    /** requestはPCが最後に処理したページ要求の番号。番号を送らない旧版のPCではnull */
    fun showPage(index: Int, request: Int?, version: Int) {
        pageVersion = version
        // 連続で切り替えたときは、最後の要求が処理されるまで待つ
        if (request == null || request == pageRequest) {
            isPagePending = false
        }
        val count = pad?.pages?.size ?: return
        if (index in 0 until count) {
            page = index
            cancelTouches()
            arrange()
        }
    }

    /** PCが全キーを離した後に押下が届いていることがあるため、記録を消す前に取り消しを送る */
    private fun cancelTouches() {
        for ((pointer, key) in touches) {
            if (key.action == null) {
                send(JSONObject().put("t", "cancel").put("p", pointer))
            }
        }
        touches.clear()
    }

    private fun requestPage(index: Int) {
        if (!isConnected) {
            return // 切断時にPC側の状態は戻っており、応答も届かない
        }
        isPagePending = true
        pageRequest++
        send(JSONObject().put("t", "page").put("i", index).put("n", pageRequest))
    }

    fun showModifiers(once: Set<String>, locked: Set<String>) {
        onceKeys = once
        lockedKeys = locked
        invalidate()
    }

    fun showDisconnected() {
        isConnected = false
        isPagePending = false
        touches.clear()
        showModifiers(emptySet(), emptySet())
    }

    override fun onSizeChanged(width: Int, height: Int, oldWidth: Int, oldHeight: Int) {
        arrange()
    }

    private fun arrange() {
        val current = pad ?: return invalidate()
        if (isKeyboardShown && current.keyboard != null) {
            return arrangeKeyboard(current.keyboard)
        }
        val pitch = current.cellSize + GAP
        val density = resources.displayMetrics.density
        unit = min(density, min(width / (current.columns * pitch - GAP + MARGIN * 2), height / (current.rows * pitch - GAP + TOP + MARGIN)))

        val newTargets = ArrayList<Target>()
        val newFrames = ArrayList<Frame>()
        for (cell in current.visibleCells(page)) {
            val left = (MARGIN + cell.x * pitch) * unit
            val top = (TOP + cell.y * pitch) * unit
            val outer = RectF(left, top, left + (cell.w * pitch - GAP) * unit, top + (cell.h * pitch - GAP) * unit)
            if (cell.keys.size == 1) {
                newTargets += Target(cell.keys[0], outer)
                continue
            }
            newFrames += Frame(outer)
            val inset = PAIR_GAP * unit
            val inner = RectF(outer).apply { inset(inset, inset) }
            cell.keys.forEachIndexed { index, key ->
                val part = RectF(inner)
                if (cell.isVertical) {
                    val size = (inner.height() - inset) / 2
                    part.top = inner.top + index * (size + inset)
                    part.bottom = part.top + size
                } else {
                    val size = (inner.width() - inset) / 2
                    part.left = inner.left + index * (size + inset)
                    part.right = part.left + size
                }
                newTargets += Target(key, part)
            }
        }
        targets = newTargets
        frames = newFrames

        text.textSize = TAB_TEXT * unit
        var x = MARGIN * unit
        tabs = current.pages.mapIndexed { index, item ->
            val width = text.measureText(item.name) + TAB_PADDING * 2 * unit
            val area = RectF(x, 4 * unit, x + width, 44 * unit)
            x += width + 4 * unit
            Tab(index, item.name, area)
        }
        invalidate()
    }

    private fun arrangeKeyboard(keyboard: Keyboard) {
        unit = min(width / KEYBOARD_WIDTH, height / KEYBOARD_HEIGHT)
        val margin = KEYBOARD_MARGIN * unit
        val scaleX = (width - margin * 2) / keyboard.width
        val scaleY = (height - margin * 2) / keyboard.height
        fun area(x: Int, y: Int, w: Int, h: Int) = RectF(
            margin + x * scaleX, margin + y * scaleY, margin + (x + w) * scaleX, margin + (y + h) * scaleY
        ).apply { inset(KEYBOARD_GAP / 2 * unit, KEYBOARD_GAP / 2 * unit) }

        targets = keyboard.cells.map {
            val key = it.keys[0]
            if (key.notch == 0) {
                Target(key, area(it.x, it.y, it.w, it.h))
            } else {
                val upper = area(it.x, it.y, it.w, it.h / 2)
                val lower = area(it.x + key.notch, it.y, it.w - key.notch, it.h)
                Target(key, upper, lower)
            }
        }
        frames = emptyList()
        tabs = emptyList()
        invalidate()
    }

    private fun showKeyboard(isShown: Boolean) {
        isKeyboardShown = isShown && pad?.keyboard != null
        // 固定したままの修飾キーが見えない画面へ残らないよう、PC側の状態も戻す
        requestPage(page)
        cancelTouches()
        arrange()
    }

    override fun onDraw(canvas: Canvas) {
        if (isBlank) {
            canvas.drawColor(Color.BLACK)
            return
        }
        canvas.drawColor(BACKGROUND)
        val current = pad
        if (current == null) {
            text.color = Color.WHITE
            text.textSize = 24 * resources.displayMetrics.density
            canvas.drawText(context.getString(R.string.waiting), width / 2f, height / 2f, text)
            return
        }
        if (isKeyboardShown) {
            val isShifted = SHIFT in onceKeys || SHIFT in lockedKeys || touches.values.any { it.modifier == SHIFT }
            targets.forEach { drawKeyboardKey(canvas, it, isShifted) }
            shadeIfDisconnected(canvas)
            return
        }
        for (tab in tabs) {
            if (tab.page == page) {
                fill.color = TAB_SELECTED
                canvas.drawRoundRect(tab.rect, 6 * unit, 6 * unit, fill)
            }
            text.color = if (tab.page == page) Color.WHITE else SUB_TEXT
            drawLines(canvas, listOf(tab.name), tab.rect, TAB_TEXT * unit)
        }
        val status = context.getString(if (isConnected) R.string.connected else R.string.disconnected)
        text.textSize = 14 * unit
        text.color = if (isConnected) SUB_TEXT else ACCENT
        canvas.drawText(status, width - MARGIN * unit - text.measureText(status) / 2, 29 * unit, text)

        if (current.hasFixedRow) {
            val pitch = current.cellSize + GAP
            fill.color = FIXED_ROW
            rect.set((MARGIN - 6) * unit, (TOP - 5) * unit, (MARGIN + current.columns * pitch - GAP + 6) * unit, (TOP + current.cellSize + 5) * unit)
            canvas.drawRoundRect(rect, 12 * unit, 12 * unit, fill)
        }
        fill.color = PAIR_FRAME
        for (frame in frames) {
            canvas.drawRoundRect(frame.rect, 11 * unit, 11 * unit, fill)
        }
        for (target in targets) {
            drawKey(canvas, target, current.cellSize)
        }
        shadeIfDisconnected(canvas)
    }

    private fun shadeIfDisconnected(canvas: Canvas) {
        if (!isConnected) {
            canvas.drawColor(Color.argb(150, 0, 0, 0))
        }
    }

    private fun drawKeyboardKey(canvas: Canvas, target: Target, isShifted: Boolean) {
        val key = target.key
        val isPressed = touches.containsValue(key)
        val isLocked = key.modifier in lockedKeys
        val radius = 9 * unit
        clip.rewind()
        clip.addRoundRect(target.rect, radius, radius, Path.Direction.CW)
        target.lower?.let {
            joined.rewind()
            joined.addRoundRect(it, radius, radius, Path.Direction.CW)
            clip.op(joined, Path.Op.UNION)
        }
        fill.color = if (isLocked) ACCENT else if (isPressed) brighten(key.color) else key.color
        canvas.drawPath(clip, fill)
        if (isPressed || key.modifier in onceKeys) {
            stroke.color = if (isPressed) Color.WHITE else ACCENT
            stroke.strokeWidth = 4 * unit
            canvas.drawPath(clip, stroke)
        }
        val label = if (isShifted && key.shifted != null) key.shifted else key.label
        text.color = if (isLocked) Color.BLACK else Color.WHITE
        drawLines(canvas, label.split(' '), target.lower ?: target.rect, (if (label.length == 1) KEYBOARD_LETTER else KEYBOARD_NAME) * unit)
        // 大文字は自明なので、記号だけを右上に添える
        if (!isShifted && key.shifted != null && !key.shifted[0].isLetter()) {
            text.color = SUB_TEXT
            text.textSize = KEYBOARD_SYMBOL * unit
            canvas.drawText(key.shifted, target.rect.right - 17 * unit, target.rect.top + 25 * unit, text)
        }
    }

    private fun drawKey(canvas: Canvas, target: Target, cellSize: Int) {
        val key = target.key
        val isPressed = touches.containsValue(key)
        val isLocked = key.modifier in lockedKeys
        val radius = 9 * unit
        fill.color = if (isLocked) ACCENT else if (isPressed) brighten(key.color) else key.color
        canvas.drawRoundRect(target.rect, radius, radius, fill)
        val image = key.image?.let(images::get)
        if (image != null) {
            drawImage(canvas, key, image, target.rect, radius)
        }
        if (isPressed || key.modifier in onceKeys) {
            stroke.color = if (isPressed) Color.WHITE else ACCENT
            stroke.strokeWidth = 4 * unit
            rect.set(target.rect)
            rect.inset(2 * unit, 2 * unit)
            canvas.drawRoundRect(rect, radius, radius, stroke)
        }
        if (image != null) {
            return
        }
        text.color = if (isLocked) Color.BLACK else Color.WHITE
        drawLines(canvas, key.label.split(' '), target.rect, cellSize * 0.27f * unit)
    }

    /** アイコンは余白を残して全体を、画像はボタンいっぱいに描く */
    private fun drawImage(canvas: Canvas, key: PadKey, image: Bitmap, area: RectF, radius: Float) {
        val labelHeight = if (key.showsLabel) LABEL_HEIGHT * unit else 0f
        if (key.isIcon) {
            val size = min(area.width(), area.height() - labelHeight) - ICON_MARGIN * 2 * unit
            val left = area.centerX() - size / 2
            val top = area.top + (area.height() - labelHeight - size) / 2
            rect.set(left, top, left + size, top + size)
            canvas.drawBitmap(image, null, rect, imagePaint)
        } else {
            val scale = max(area.width() / image.width, area.height() / image.height)
            val width = (area.width() / scale).toInt()
            val height = (area.height() / scale).toInt()
            source.set(0, 0, width, height)
            source.offset((image.width - width) / 2, (image.height - height) / 2)
            clip.rewind()
            clip.addRoundRect(area, radius, radius, Path.Direction.CW)
            canvas.save()
            canvas.clipPath(clip)
            canvas.drawBitmap(image, source, area, imagePaint)
            if (key.showsLabel) {
                fill.color = Color.argb(170, 0, 0, 0)
                canvas.drawRect(area.left, area.bottom - labelHeight, area.right, area.bottom, fill)
            }
            canvas.restore()
        }
        if (key.showsLabel) {
            text.color = Color.WHITE
            val labelArea = RectF(area.left, area.bottom - labelHeight, area.right, area.bottom)
            drawLines(canvas, listOf(key.label), labelArea, LABEL_TEXT * unit)
        }
    }

    /** 空白で区切った行を中央に描く。幅に収まらなければ文字を縮める */
    private fun drawLines(canvas: Canvas, lines: List<String>, area: RectF, maximumSize: Float) {
        text.textSize = maximumSize
        val widest = lines.maxOf(text::measureText)
        val available = area.width() - 10 * unit
        if (widest > available) {
            text.textSize = maximumSize * max(available, 1f) / widest
        }
        val lineHeight = text.textSize * 1.15f
        val metrics = text.fontMetrics
        var y = area.centerY() - (metrics.ascent + metrics.descent) / 2 - lineHeight * (lines.size - 1) / 2
        for (line in lines) {
            canvas.drawText(line, area.centerX(), y, text)
            y += lineHeight
        }
    }

    private fun brighten(color: Int): Int {
        fun up(value: Int) = min(255, value + 50)
        return Color.rgb(up(Color.red(color)), up(Color.green(color)), up(Color.blue(color)))
    }

    @SuppressLint("ClickableViewAccessibility")
    override fun onTouchEvent(event: MotionEvent): Boolean {
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                // 描画の周期まで待たずに受け取り、遅れを減らす
                requestUnbufferedDispatch(event)
                press(event, event.actionIndex)
            }
            MotionEvent.ACTION_POINTER_DOWN -> press(event, event.actionIndex)
            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> release(event.getPointerId(event.actionIndex), "up")
            MotionEvent.ACTION_CANCEL -> touches.keys.toList().forEach { release(it, "cancel") }
        }
        return true
    }

    private fun press(event: MotionEvent, index: Int) {
        val x = event.getX(index)
        val y = event.getY(index)
        // タブレット側で始める動作は、PCにつながっていなくても使える
        if (!isConnected && targets.none { it.key.action != null && it.contains(x, y) }) {
            return
        }
        tabs.find { it.rect.contains(x, y) }?.let {
            requestPage(it.page)
            giveFeedback()
            return
        }
        val key = targets.find { it.contains(x, y) }?.key ?: return
        if (isPagePending && key.action == null) {
            return // 前のページのキーを、切り替え後のPCへ送らない
        }
        val pointer = event.getPointerId(index)
        touches[pointer] = key
        if (key.action == null) {
            send(JSONObject().put("t", "down").put("p", pointer).put("id", key.id).put("v", pageVersion))
        }
        giveFeedback()
        invalidate()
    }

    private fun release(pointer: Int, type: String) {
        val key = touches.remove(pointer) ?: return
        if (key.action == null) {
            send(JSONObject().put("t", type).put("p", pointer))
        } else if (type == "up") {
            when (key.action) {
                LocalAction.TURN_OFF -> turnOff()
                LocalAction.SLEEP -> sleep()
                LocalAction.OPEN_KEYBOARD -> showKeyboard(true)
                LocalAction.CLOSE_KEYBOARD -> showKeyboard(false)
            }
        }
        invalidate()
    }

    private companion object {
        const val GAP = 8f
        const val MARGIN = 12f
        const val TOP = 60f
        const val PAIR_GAP = 3f
        const val TAB_TEXT = 16f
        const val LABEL_HEIGHT = 20f
        const val LABEL_TEXT = 13f
        const val ICON_MARGIN = 7f
        const val TAB_PADDING = 18f
        const val KEYBOARD_WIDTH = 1280f
        const val KEYBOARD_HEIGHT = 800f
        const val KEYBOARD_MARGIN = 4f
        const val KEYBOARD_GAP = 6f
        const val KEYBOARD_LETTER = 30f
        const val KEYBOARD_NAME = 20f
        const val KEYBOARD_SYMBOL = 19f
        const val SHIFT = "Shift"
        val BACKGROUND = Color.rgb(0x0c, 0x0c, 0x0d)
        val FIXED_ROW = Color.rgb(0x21, 0x21, 0x24)
        val PAIR_FRAME = Color.rgb(0x4b, 0x4b, 0x4f)
        val TAB_SELECTED = Color.rgb(0x30, 0x30, 0x33)
        val SUB_TEXT = Color.rgb(0xae, 0xae, 0xaa)
        val ACCENT = Color.rgb(0xff, 0x5a, 0x36)
    }
}
