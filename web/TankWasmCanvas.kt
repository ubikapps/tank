// Reference snippet for embedding tank.wasm inside a Kotlin Multiplatform WASM
// (Compose Multiplatform for Web / wasmJs) app, fetching the .wasm URL from WordPress.

@file:OptIn(ExperimentalWasmJsInterop::class)

package com.example.tank

import androidx.compose.foundation.Image
import androidx.compose.foundation.focusable
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.toComposeImageBitmap
import androidx.compose.ui.input.key.*
import kotlinx.coroutines.await
import org.jetbrains.skia.ColorAlphaType
import org.jetbrains.skia.ColorType
import org.jetbrains.skia.Image as SkiaImage
import org.jetbrains.skia.ImageInfo
import kotlin.js.Promise

// JS bridge to load the standalone C-compiled tank.wasm (zero WASM imports needed)
@JsFun("""
(url) => fetch(url)
  .then(r => r.arrayBuffer())
  .then(b => WebAssembly.instantiate(b, {}))
  .then(({ instance }) => {
    const e = instance.exports;
    if (typeof e._initialize === 'function') e._initialize();
    e.tank_init();
    return e;
  })
""")
private external fun loadTankWasm(url: String): Promise<JsAny>

@JsFun("(w, code) => w.tank_key(code)")
private external fun wasmTankKey(w: JsAny, code: Int): Int

@JsFun("(w) => w.tank_get_width()")
private external fun wasmTankWidth(w: JsAny): Int

@JsFun("(w) => w.tank_get_height()")
private external fun wasmTankHeight(w: JsAny): Int

@JsFun("""
(w) => {
  const ptr = w.tank_get_framebuffer();
  const len = w.tank_get_width() * w.tank_get_height() * 4;
  return new Int8Array(w.memory.buffer, ptr, len);
}
""")
private external fun wasmFramebufferBytes(w: JsAny): JsAny

@JsFun("(arr, i) => arr[i]")
private external fun byteAt(arr: JsAny, i: Int): Byte

@JsFun("(arr) => arr.length")
private external fun byteLen(arr: JsAny): Int

private fun readFramebufferAsBitmap(wasm: JsAny): ImageBitmap {
    val w = wasmTankWidth(wasm)
    val h = wasmTankHeight(wasm)
    val jsBytes = wasmFramebufferBytes(wasm)
    val len = byteLen(jsBytes)
    val bytes = ByteArray(len) { i -> byteAt(jsBytes, i) }
    val info = ImageInfo(w, h, ColorType.RGBA_8888, ColorAlphaType.OPAQUE)
    return SkiaImage.makeRaster(info, bytes, w * 4).toComposeImageBitmap()
}

/**
 * Drop this composable anywhere in your KMP WASM site, passing the tank.wasm URL
 * returned by your WordPress REST API (e.g. "https://cms.yoursite.com/wp-content/uploads/tank.wasm").
 */
@Composable
fun SphigsTankViewer(
    wasmUrl: String,
    modifier: Modifier = Modifier
) {
    var wasmExports by remember(wasmUrl) { mutableStateOf<JsAny?>(null) }
    var frame by remember { mutableStateOf<ImageBitmap?>(null) }
    val focusRequester = remember { FocusRequester() }

    LaunchedEffect(wasmUrl) {
        val exports = loadTankWasm(wasmUrl).await<JsAny>()
        wasmExports = exports
        frame = readFramebufferAsBitmap(exports)
        focusRequester.requestFocus()
    }

    val currentFrame = frame ?: return
    Image(
        bitmap = currentFrame,
        contentDescription = "Interactive 3D SPHIGS Tank",
        modifier = modifier
            .fillMaxWidth()
            .aspectRatio(750f / 500f)
            .focusRequester(focusRequester)
            .focusable()
            .onPreviewKeyEvent { event ->
                if (event.type != KeyEventType.KeyDown) return@onPreviewKeyEvent false
                val exports = wasmExports ?: return@onPreviewKeyEvent false
                val ch = when (event.key) {
                    Key.DirectionUp, Key.W    -> 'w'
                    Key.DirectionDown, Key.S  -> 's'
                    Key.DirectionLeft, Key.A  -> 'a'
                    Key.DirectionRight, Key.D -> 'd'
                    Key.Comma                 -> ','
                    Key.Period                -> '.'
                    else -> null
                } ?: return@onPreviewKeyEvent false

                if (wasmTankKey(exports, ch.code) != 0) {
                    frame = readFramebufferAsBitmap(exports)
                }
                true
            }
    )
}
