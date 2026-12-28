package io.github.fusionlivestudio.camera.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.key
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import io.github.fusionlivestudio.camera.call.CallSession
import io.github.fusionlivestudio.camera.call.CallState
import io.github.fusionlivestudio.camera.call.ProxySink
import io.github.fusionlivestudio.camera.call.Stage
import org.webrtc.RendererCommon
import org.webrtc.SurfaceViewRenderer

private val OnAirRed = Color(0xFFD23C3C)

/** Link and name, then Join. */
@Composable
fun JoinScreen(
    state: CallState,
    onLink: (String) -> Unit,
    onName: (String) -> Unit,
    onJoin: () -> Unit,
    onScan: () -> Unit,
) {
    Box(Modifier.fillMaxSize().background(MaterialTheme.colorScheme.background).safeDrawingPadding()) {
        Column(
            Modifier.align(Alignment.Center).widthIn(max = 560.dp).padding(24.dp).verticalScroll(rememberScrollState()),
            verticalArrangement = Arrangement.spacedBy(14.dp),
        ) {
            Text("Fusion Live Camera", style = MaterialTheme.typography.headlineSmall, fontWeight = FontWeight.SemiBold)
            Text(
                "Film for a Fusion Live Studio show with this phone. Scan the QR code of the guest link in the host's Remote Guest dialog, paste the link, or share it to this app from a chat.",
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            OutlinedTextField(
                value = state.link,
                onValueChange = onLink,
                label = { Text("Guest link") },
                placeholder = { Text("https://…:7443/guest/…") },
                singleLine = true,
                keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Uri, imeAction = ImeAction.Next),
                modifier = Modifier.fillMaxWidth(),
            )
            FilledTonalButton(
                onClick = onScan,
                enabled = state.stage == Stage.Join,
                modifier = Modifier.fillMaxWidth(),
            ) { Text("Scan QR code") }
            OutlinedTextField(
                value = state.name,
                onValueChange = onName,
                label = { Text("Your name (optional)") },
                singleLine = true,
                keyboardOptions = KeyboardOptions(imeAction = ImeAction.Done),
                modifier = Modifier.fillMaxWidth(),
            )
            Button(
                onClick = onJoin,
                enabled = state.stage == Stage.Join && state.link.isNotBlank(),
                modifier = Modifier.fillMaxWidth(),
            ) { Text(if (state.stage == Stage.Connecting) "Connecting…" else "Join") }
            if (state.message.isNotEmpty()) {
                Text(
                    state.message,
                    color = if (state.problem) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurfaceVariant,
                    style = MaterialTheme.typography.bodyMedium,
                )
            }
        }
    }
}

/** The host's certificate is new or has changed: show its fingerprint and ask. */
@Composable
fun TrustHostDialog(stage: Stage.TrustHost, onTrust: () -> Unit, onCancel: () -> Unit) {
    AlertDialog(
        onDismissRequest = onCancel,
        title = { Text(if (stage.changed) "The host's certificate has changed" else "Trust this computer?") },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Text(
                    if (stage.changed) {
                        "The computer at ${stage.link.endpoint} shows another certificate than before. That is expected when the host made a new one (once a year); otherwise someone else may be answering. Ask the host before you go on."
                    } else {
                        "Fusion Live Studio makes its own certificate, so this phone cannot check it by itself. Join only if this is the host's computer on your network: ${stage.link.endpoint}."
                    },
                )
                Text("Certificate (SHA-256):", style = MaterialTheme.typography.labelMedium)
                Text(stage.fingerprint, fontFamily = FontFamily.Monospace, fontSize = 12.sp)
            }
        },
        confirmButton = { TextButton(onClick = onTrust) { Text("Trust and join") } },
        dismissButton = { TextButton(onClick = onCancel) { Text("Cancel") } },
    )
}

/** The camera full screen, Program in a corner, ON AIR, and the call's buttons. */
@Composable
fun CallScreen(
    state: CallState,
    session: CallSession?,
    camera: ProxySink,
    program: ProxySink,
    onSwitchCamera: () -> Unit,
    onMicrophone: (Boolean) -> Unit,
    onShowSound: (Boolean) -> Unit,
    onLeave: () -> Unit,
) {
    Box(Modifier.fillMaxSize().background(Color.Black)) {
        if (session != null) {
            key(state.callNumber) {
                Renderer(
                    session, camera, mirror = state.frontCamera,
                    modifier = Modifier.fillMaxSize().border(if (state.onAir) 6.dp else 0.dp, OnAirRed),
                )
                if (state.programShown) {
                    Renderer(
                        session, program, mirror = false, overlay = true,
                        modifier = Modifier.align(Alignment.TopStart).safeDrawingPadding().padding(12.dp)
                            .size(width = 224.dp, height = 126.dp),
                    )
                }
            }
        }
        Column(Modifier.align(Alignment.TopEnd).safeDrawingPadding().padding(12.dp), horizontalAlignment = Alignment.End) {
            if (state.onAir) {
                Text(
                    "ON AIR",
                    color = Color.White,
                    fontWeight = FontWeight.Bold,
                    letterSpacing = 1.sp,
                    modifier = Modifier.background(OnAirRed, RoundedCornerShape(6.dp)).padding(horizontal = 10.dp, vertical = 4.dp),
                )
            }
        }
        Column(
            Modifier.align(Alignment.BottomCenter).fillMaxWidth().safeDrawingPadding().padding(12.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
        ) {
            if (state.message.isNotEmpty()) {
                Text(
                    state.message,
                    color = Color.White,
                    style = MaterialTheme.typography.bodySmall,
                    modifier = Modifier.background(Color(0x99000000), RoundedCornerShape(6.dp)).padding(horizontal = 10.dp, vertical = 4.dp),
                )
                Spacer(Modifier.height(8.dp))
            }
            // Upright, the buttons go on two lines.
            FlowRow(
                horizontalArrangement = Arrangement.spacedBy(10.dp, Alignment.CenterHorizontally),
                verticalArrangement = Arrangement.spacedBy(6.dp),
            ) {
                if (state.canSwitchCamera) {
                    FilledTonalButton(onClick = onSwitchCamera) { Text(if (state.frontCamera) "Back camera" else "Front camera") }
                }
                FilledTonalButton(onClick = { onMicrophone(!state.microphoneMuted) }) {
                    Text(if (state.microphoneMuted) "Unmute microphone" else "Mute microphone")
                }
                FilledTonalButton(onClick = { onShowSound(!state.showMuted) }) {
                    Text(if (state.showMuted) "Hear the show" else "Mute the show")
                }
                Button(
                    onClick = onLeave,
                    colors = ButtonDefaults.buttonColors(containerColor = OnAirRed, contentColor = Color.White),
                ) { Text("Leave") }
            }
        }
    }
}

@Composable
private fun Renderer(
    session: CallSession,
    sink: ProxySink,
    mirror: Boolean,
    modifier: Modifier,
    overlay: Boolean = false,
) {
    AndroidView(
        factory = { context ->
            SurfaceViewRenderer(context).apply {
                init(session.eglBase.eglBaseContext, null)
                setScalingType(RendererCommon.ScalingType.SCALE_ASPECT_FIT)
                setEnableHardwareScaler(true)
                if (overlay) setZOrderMediaOverlay(true)
                sink.target = this
            }
        },
        update = { it.setMirror(mirror) },
        onRelease = {
            if (sink.target === it) sink.target = null
            it.release()
        },
        modifier = modifier,
    )
}
