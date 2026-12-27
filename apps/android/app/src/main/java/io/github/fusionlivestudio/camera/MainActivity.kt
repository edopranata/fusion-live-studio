package io.github.fusionlivestudio.camera

import android.Manifest
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Bundle
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.viewModels
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.core.content.ContextCompat
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.fusionlivestudio.camera.call.CallViewModel
import io.github.fusionlivestudio.camera.call.Stage
import io.github.fusionlivestudio.camera.ui.CallScreen
import io.github.fusionlivestudio.camera.ui.JoinScreen
import io.github.fusionlivestudio.camera.ui.ScanScreen
import io.github.fusionlivestudio.camera.ui.TrustHostDialog

class MainActivity : ComponentActivity() {

    private val model: CallViewModel by viewModels()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        takeSharedLink(intent)
        setContent {
            MaterialTheme(colorScheme = darkColorScheme()) {
                val state by model.state.collectAsStateWithLifecycle()
                val permissions = rememberLauncherForActivityResult(
                    ActivityResultContracts.RequestMultiplePermissions(),
                ) { granted ->
                    if (granted.values.all { it }) model.join() else model.permissionsRefused()
                }
                var scanning by rememberSaveable { mutableStateOf(false) }
                val cameraPermission = rememberLauncherForActivityResult(
                    ActivityResultContracts.RequestPermission(),
                ) { granted ->
                    if (granted) scanning = true else model.cameraRefusedForScan()
                }
                val inCall = state.stage == Stage.Connecting || state.stage == Stage.Live
                LaunchedEffect(inCall) {
                    // The phone films the show: the screen stays on during a call.
                    if (inCall) window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
                    else window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
                }
                if (inCall) {
                    CallScreen(
                        state = state,
                        session = model.session,
                        camera = model.camera,
                        program = model.program,
                        onSwitchCamera = model::switchCamera,
                        onMicrophone = model::setMicrophoneMuted,
                        onShowSound = model::setShowMuted,
                        onLeave = model::leave,
                    )
                } else if (scanning) {
                    ScanScreen(
                        onLink = { link ->
                            scanning = false
                            model.linkShared(link.base)
                        },
                        onCancel = { scanning = false },
                    )
                } else {
                    JoinScreen(
                        state = state,
                        onLink = model::setLink,
                        onName = model::setName,
                        onJoin = {
                            if (PERMISSIONS.all { granted(it) }) model.join() else permissions.launch(PERMISSIONS)
                        },
                        onScan = {
                            if (granted(Manifest.permission.CAMERA)) scanning = true
                            else cameraPermission.launch(Manifest.permission.CAMERA)
                        },
                    )
                }
                (state.stage as? Stage.TrustHost)?.let {
                    TrustHostDialog(it, onTrust = model::trustHost, onCancel = model::cancelTrust)
                }
            }
        }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        takeSharedLink(intent)
    }

    /** A guest link shared to this app from a chat or the browser. */
    private fun takeSharedLink(intent: Intent?) {
        val text = when (intent?.action) {
            Intent.ACTION_SEND -> intent.getStringExtra(Intent.EXTRA_TEXT)
            Intent.ACTION_VIEW -> intent.dataString
            else -> null
        } ?: return
        model.linkShared(text)
    }

    private fun granted(permission: String) =
        ContextCompat.checkSelfPermission(this, permission) == PackageManager.PERMISSION_GRANTED

    private companion object {
        val PERMISSIONS = arrayOf(Manifest.permission.CAMERA, Manifest.permission.RECORD_AUDIO)
    }
}
