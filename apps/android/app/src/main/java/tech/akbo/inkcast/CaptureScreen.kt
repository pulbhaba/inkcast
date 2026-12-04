package tech.akbo.inkcast

import androidx.camera.view.PreviewView
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.Button
import androidx.compose.material3.FilterChip
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView

private fun connectionText(upload: UploadState): String = when (upload.connection) {
    Connection.NOT_CONNECTED -> "Not connected"
    Connection.CONNECTING -> "Connecting to ${upload.server}…"
    Connection.CONNECTED -> "Connected to ${upload.server}"
    Connection.UNREACHABLE -> "Can't reach ${upload.server}, retrying"
    Connection.REPLACED -> "Another phone took over ${upload.server}"
}

/** The preview with the page outline, the session's progress, and the controls. */
@Composable
fun CaptureScreen(
    state: CaptureState,
    upload: UploadState,
    server: String,
    previewView: PreviewView,
    onServerChange: (String) -> Unit,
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
                "${connectionText(upload)} · ${state.framesSent} frame(s) sent",
                style = MaterialTheme.typography.bodyMedium,
            )
            Text(
                "Session ${state.session ?: "not started"} · ${state.framesSaved} frame(s) in Pictures/Inkcast",
                style = MaterialTheme.typography.bodyMedium,
            )
            val serverValid = server.isBlank() || ServerAddress.parse(server) != null
            val serverHint: (@Composable () -> Unit)? = if (serverValid) {
                null
            } else {
                { Text("Enter the computer's address, such as 192.168.0.97:8686.") }
            }
            OutlinedTextField(
                value = server,
                onValueChange = onServerChange,
                modifier = Modifier.fillMaxWidth(),
                enabled = !state.capturing,
                label = { Text("Server") },
                placeholder = { Text("192.168.0.97:8686") },
                supportingText = serverHint,
                isError = !serverValid,
                keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Uri, imeAction = ImeAction.Done),
                singleLine = true,
            )
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                Text("At most every", style = MaterialTheme.typography.bodyMedium)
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
