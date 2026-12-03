package app.inkcast.capture

import androidx.camera.view.PreviewView
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.material3.Button
import androidx.compose.material3.FilterChip
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView

/** The preview with the page outline, the session's progress, and the controls. */
@Composable
fun CaptureScreen(
    state: CaptureState,
    previewView: PreviewView,
    onMoveCorner: (index: Int, to: Corner) -> Unit,
    onInterval: (seconds: Int) -> Unit,
    onStart: () -> Unit,
    onPause: () -> Unit,
    onShare: () -> Unit,
    onNewSession: () -> Unit,
) {
    Column(Modifier.fillMaxSize().safeDrawingPadding()) {
        Box(Modifier.weight(1f).fillMaxWidth()) {
            AndroidView(factory = { previewView }, modifier = Modifier.fillMaxSize())
            CornerOverlay(
                quad = state.quad,
                imageAspect = state.imageAspect,
                enabled = !state.capturing,
                onMove = onMoveCorner,
                modifier = Modifier.fillMaxSize(),
            )
        }
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text(state.status, style = MaterialTheme.typography.titleMedium)
            Text(
                "Session ${state.session ?: "not started"} · ${state.framesSaved} frame(s) in Pictures/Inkcast",
                style = MaterialTheme.typography.bodyMedium,
            )
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                Text("Every", style = MaterialTheme.typography.bodyMedium)
                for (seconds in 1..3) {
                    FilterChip(
                        selected = state.intervalSeconds == seconds,
                        onClick = { onInterval(seconds) },
                        label = { Text("$seconds s") },
                    )
                }
            }
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                if (state.capturing) {
                    Button(onClick = onPause) { Text("Pause") }
                } else {
                    Button(onClick = onStart) { Text("Start") }
                }
                OutlinedButton(onClick = onShare, enabled = state.framesSaved > 0) { Text("Share") }
                OutlinedButton(onClick = onNewSession, enabled = !state.capturing && state.session != null) {
                    Text("New session")
                }
            }
        }
    }
}
