package net.yehudae.esp32s3notificationsreceiver.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.Button
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import net.yehudae.esp32s3notificationsreceiver.R

@Composable
fun RingScreen(onFound: () -> Unit) {
    Surface(Modifier.fillMaxSize()) {
        Column(
            Modifier.padding(32.dp),
            verticalArrangement = Arrangement.spacedBy(48.dp, Alignment.CenterVertically),
            horizontalAlignment = Alignment.CenterHorizontally,
        ) {
            Text(
                stringResource(R.string.ringing),
                style = MaterialTheme.typography.headlineMedium, textAlign = TextAlign.Center
            )
            Button(onFound, Modifier.fillMaxWidth().height(96.dp)) {
                Text(
                    stringResource(R.string.phone_found),
                    style = MaterialTheme.typography.headlineSmall
                )
            }
        }
    }
}
