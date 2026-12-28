package io.github.fusionlivestudio.camera.ui

import android.util.Log
import androidx.activity.compose.BackHandler
import androidx.camera.core.CameraSelector
import androidx.camera.core.ImageAnalysis
import androidx.camera.core.Preview
import androidx.camera.lifecycle.ProcessCameraProvider
import androidx.camera.view.PreviewView
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.core.content.ContextCompat
import androidx.lifecycle.compose.LocalLifecycleOwner
import io.github.fusionlivestudio.camera.guest.GuestLink
import io.github.fusionlivestudio.camera.scan.QrAnalyzer
import java.util.concurrent.Executors

private const val TAG = "FusionScan"

/**
 * The back camera looks for the QR code of a guest link (QR Code in the host's Remote Guest
 * dialog). The first guest link found is handed to [onLink]; the camera closes with the screen.
 */
@Composable
fun ScanScreen(onLink: (GuestLink) -> Unit, onCancel: () -> Unit) {
    val context = LocalContext.current
    val lifecycleOwner = LocalLifecycleOwner.current
    val previewView = remember { PreviewView(context).apply { scaleType = PreviewView.ScaleType.FILL_CENTER } }

    BackHandler(onBack = onCancel)

    DisposableEffect(lifecycleOwner) {
        val analysisThread = Executors.newSingleThreadExecutor()
        val main = ContextCompat.getMainExecutor(context)
        val future = ProcessCameraProvider.getInstance(context)
        var provider: ProcessCameraProvider? = null
        var open = true
        future.addListener({
            if (!open) return@addListener
            val cameras = try {
                future.get()
            } catch (e: Exception) {
                Log.w(TAG, "The camera could not be opened for scanning: ${e.javaClass.simpleName}")
                return@addListener
            }
            provider = cameras
            val preview = Preview.Builder().build().also { it.surfaceProvider = previewView.surfaceProvider }
            val analysis = ImageAnalysis.Builder()
                .setBackpressureStrategy(ImageAnalysis.STRATEGY_KEEP_ONLY_LATEST)
                .build()
            analysis.setAnalyzer(analysisThread, QrAnalyzer { link ->
                main.execute {
                    if (open) {
                        Log.i(TAG, "Guest link scanned: ${link.forLog()}")
                        onLink(link)
                    }
                }
            })
            try {
                cameras.unbindAll()
                cameras.bindToLifecycle(lifecycleOwner, CameraSelector.DEFAULT_BACK_CAMERA, preview, analysis)
            } catch (e: Exception) {
                Log.w(TAG, "The camera could not be opened for scanning: ${e.javaClass.simpleName}")
            }
        }, main)
        onDispose {
            open = false
            provider?.unbindAll()
            analysisThread.shutdown()
        }
    }

    Box(Modifier.fillMaxSize().background(Color.Black)) {
        AndroidView(factory = { previewView }, modifier = Modifier.fillMaxSize())
        Box(
            Modifier.align(Alignment.Center).size(240.dp)
                .border(3.dp, Color.White.copy(alpha = 0.85f), RoundedCornerShape(16.dp)),
        )
        Column(Modifier.align(Alignment.BottomCenter).safeDrawingPadding().padding(16.dp), horizontalAlignment = Alignment.CenterHorizontally) {
            Text(
                "Point the camera at the QR code in the host's Remote Guest dialog.",
                color = Color.White,
                style = MaterialTheme.typography.bodyMedium,
                modifier = Modifier.background(Color.Black.copy(alpha = 0.55f), RoundedCornerShape(8.dp)).padding(horizontal = 12.dp, vertical = 6.dp),
            )
            FilledTonalButton(onClick = onCancel, modifier = Modifier.padding(top = 10.dp)) { Text("Cancel") }
        }
    }
}
