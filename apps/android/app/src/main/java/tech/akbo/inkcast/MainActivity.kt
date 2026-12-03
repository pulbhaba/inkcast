package tech.akbo.inkcast

import android.Manifest
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import android.os.SystemClock
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.camera.view.PreviewView
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.Button
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.core.content.ContextCompat
import java.util.ArrayList
import java.util.concurrent.TimeUnit
import okhttp3.OkHttpClient

class MainActivity : ComponentActivity() {
    private lateinit var hands: HandDetector
    private lateinit var camera: CameraSession
    private lateinit var uploader: FrameUploader
    private lateinit var controller: CaptureController

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        hands = HandDetector(this)
        camera = CameraSession(this, this)
        // Pings find a connection that died with the Wi-Fi long before TCP would.
        uploader = FrameUploader(OkHttpClient.Builder().pingInterval(10, TimeUnit.SECONDS).build())
        controller = CaptureController(hands, uploader) { session -> FrameStore(contentResolver, session) }
        val settings = getSharedPreferences(SETTINGS, MODE_PRIVATE)
        val previewView = PreviewView(this).apply {
            scaleType = PreviewView.ScaleType.FIT_CENTER
            // The phone sits on a mount over the desk for the whole session.
            keepScreenOn = true
        }
        setContent {
            MaterialTheme(colorScheme = if (isSystemInDarkTheme()) darkColorScheme() else lightColorScheme()) {
                Surface(Modifier.fillMaxSize()) {
                    Permissions {
                        LaunchedEffect(Unit) { bindCamera(previewView) }
                        val state by controller.state.collectAsState()
                        val upload by uploader.state.collectAsState()
                        var server by remember { mutableStateOf(settings.getString(SERVER, null).orEmpty()) }
                        CaptureScreen(
                            state = state,
                            upload = upload,
                            server = server,
                            previewView = previewView,
                            onServerChange = {
                                server = it
                                settings.edit().putString(SERVER, it).apply()
                            },
                            onMoveCorner = controller::moveCorner,
                            onInterval = controller::setInterval,
                            onStart = {
                                camera.lock()
                                controller.start()
                                // Without a server address the app only saves, as it did before it could send.
                                ServerAddress.parse(server)?.let(uploader::connect)
                            },
                            onPause = {
                                controller.pause()
                                uploader.disconnect()
                                camera.unlock()
                            },
                            onShare = ::shareFrames,
                            onNewSession = controller::newSession,
                        )
                    }
                }
            }
        }
    }

    override fun onDestroy() {
        uploader.close()
        camera.close()
        hands.close()
        super.onDestroy()
    }

    private fun bindCamera(previewView: PreviewView) {
        camera.bind(previewView) { frame ->
            val rotation = frame.imageInfo.rotationDegrees
            val sideways = rotation % 180 != 0
            controller.onFrame(
                nowMillis = SystemClock.elapsedRealtime(),
                imageWidth = if (sideways) frame.height else frame.width,
                imageHeight = if (sideways) frame.width else frame.height,
            ) { PageImages.upright(frame.toBitmap(), rotation) }
        }
    }

    private fun shareFrames() {
        val frames = controller.frames
        if (frames.isEmpty()) {
            return
        }
        val send = Intent(Intent.ACTION_SEND_MULTIPLE).apply {
            type = "image/jpeg"
            putParcelableArrayListExtra(Intent.EXTRA_STREAM, ArrayList(frames))
            addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        }
        startActivity(Intent.createChooser(send, "Share frames"))
    }

    private companion object {
        const val SETTINGS = "inkcast"

        /** The server address as typed, kept between launches. */
        const val SERVER = "server"
    }
}

/** The camera, and on Android 9 the storage that frames are saved to; later versions save without a permission. */
private val needed = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
    arrayOf(Manifest.permission.CAMERA)
} else {
    arrayOf(Manifest.permission.CAMERA, Manifest.permission.WRITE_EXTERNAL_STORAGE)
}

/** Shows `content` once every permission in `needed` is granted, and asks for them until then. */
@Composable
private fun Permissions(content: @Composable () -> Unit) {
    val context = LocalContext.current
    var granted by remember {
        mutableStateOf(needed.all { ContextCompat.checkSelfPermission(context, it) == PackageManager.PERMISSION_GRANTED })
    }
    val request = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { results ->
        granted = needed.all { results[it] == true || ContextCompat.checkSelfPermission(context, it) == PackageManager.PERMISSION_GRANTED }
    }
    if (granted) {
        content()
        return
    }
    LaunchedEffect(Unit) { request.launch(needed) }
    Column(
        Modifier.fillMaxSize().padding(24.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp, Alignment.CenterVertically),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        val text = if (needed.size == 1) "Inkcast needs the camera to watch the page." else "Inkcast needs the camera to watch the page, and storage to save it."
        Text(text, style = MaterialTheme.typography.titleMedium)
        Button(onClick = { request.launch(needed) }) { Text("Allow") }
    }
}
