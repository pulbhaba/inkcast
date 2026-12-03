package app.inkcast.capture

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.toSize

/**
 * Draws the page outline over the preview and, while `enabled`, lets each corner be dragged. The preview is
 * fitted to the view (PreviewView's FIT_CENTER), so the image sits in `fitted` and corners map onto that rectangle.
 */
@Composable
fun CornerOverlay(
    quad: PageQuad,
    imageAspect: Float,
    enabled: Boolean,
    onMove: (index: Int, to: Corner) -> Unit,
    modifier: Modifier = Modifier,
) {
    val currentQuad by rememberUpdatedState(quad)
    var dragging by remember { mutableIntStateOf(-1) }
    val color = if (enabled) Color(0xFF4FC3F7) else Color(0xFF81C784)
    Canvas(
        modifier.pointerInput(enabled, imageAspect) {
            if (!enabled) {
                return@pointerInput
            }
            val grabRadius = 48.dp.toPx()
            detectDragGestures(
                onDragStart = { start ->
                    val image = fitted(size.toSize(), imageAspect)
                    val nearest = currentQuad.corners.withIndex().minBy { (_, corner) -> (toOffset(corner, image) - start).getDistance() }
                    dragging = if ((toOffset(nearest.value, image) - start).getDistance() <= grabRadius) nearest.index else -1
                },
                onDragEnd = { dragging = -1 },
                onDragCancel = { dragging = -1 },
            ) { change, _ ->
                if (dragging >= 0) {
                    change.consume()
                    onMove(dragging, toCorner(change.position, fitted(size.toSize(), imageAspect)))
                }
            }
        },
    ) {
        val image = fitted(size, imageAspect)
        val points = quad.corners.map { toOffset(it, image) }
        val outline = Path().apply {
            moveTo(points[0].x, points[0].y)
            points.drop(1).forEach { lineTo(it.x, it.y) }
            close()
        }
        drawPath(outline, color, style = Stroke(width = 3.dp.toPx()))
        if (enabled) {
            points.forEach { drawCircle(color, radius = 12.dp.toPx(), center = it) }
        }
    }
}

/** Where an image of width over height `aspect` sits when fitted, centred, into `size`. */
private fun fitted(size: Size, aspect: Float): Rect {
    val width = minOf(size.width, size.height * aspect)
    val height = width / aspect
    val left = (size.width - width) / 2
    val top = (size.height - height) / 2
    return Rect(left, top, left + width, top + height)
}

private fun toOffset(corner: Corner, image: Rect) = Offset(image.left + corner.x * image.width, image.top + corner.y * image.height)

private fun toCorner(offset: Offset, image: Rect) = Corner((offset.x - image.left) / image.width, (offset.y - image.top) / image.height)
