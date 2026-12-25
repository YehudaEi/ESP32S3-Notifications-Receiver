package net.yehudae.esp32s3notificationsreceiver.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.Card
import androidx.compose.material3.FilterChip
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.PrimaryTabRow
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Switch
import androidx.compose.material3.Tab
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import net.yehudae.esp32s3notificationsreceiver.Access
import net.yehudae.esp32s3notificationsreceiver.AppSettings
import net.yehudae.esp32s3notificationsreceiver.Link
import net.yehudae.esp32s3notificationsreceiver.Protocol
import net.yehudae.esp32s3notificationsreceiver.R
import net.yehudae.esp32s3notificationsreceiver.UiState
import net.yehudae.esp32s3notificationsreceiver.WatchController
import net.yehudae.esp32s3notificationsreceiver.help
import net.yehudae.esp32s3notificationsreceiver.label

@Composable
fun MainScreen(
    missing: Set<Access>,
    onGrant: (Access) -> Unit,
    onChooseWatch: () -> Unit,
    onOpenBluetooth: () -> Unit,
) {
    val state by WatchController.state.collectAsState()
    var tab by rememberSaveable { mutableIntStateOf(0) }
    val tabs = listOf(R.string.tab_watch, R.string.tab_apps, R.string.tab_settings)

    Scaffold { padding ->
        Column(Modifier.padding(padding).fillMaxSize()) {
            PrimaryTabRow(selectedTabIndex = tab) {
                tabs.forEachIndexed { i, title ->
                    Tab(selected = tab == i, onClick = { tab = i },
                        text = { Text(stringResource(title)) })
                }
            }
            when (tab) {
                0 -> WatchTab(state, missing, onGrant, onChooseWatch, onOpenBluetooth)
                1 -> AppsTab(WatchController.settings)
                else -> SettingsTab(WatchController.settings, missing, onGrant)
            }
        }
    }
}

@Composable
private fun WatchTab(
    state: UiState,
    missing: Set<Access>,
    onGrant: (Access) -> Unit,
    onChooseWatch: () -> Unit,
    onOpenBluetooth: () -> Unit,
) {
    val connected = state.link == Link.CONNECTED
    ScrollingColumn {
        Section(stringResource(state.link.label)) {
            state.watchBattery?.let { Text(stringResource(R.string.watch_battery, it)) }
            state.link.help?.let { Text(stringResource(it)) }
            when (state.link) {
                Link.NO_WATCH -> Button(onChooseWatch) {
                    Text(stringResource(R.string.choose_watch))
                }
                Link.PAIRING_FAILED, Link.WRONG_VERSION -> Row(
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    Button({ WatchController.retryNow() }) { Text(stringResource(R.string.retry)) }
                    OutlinedButton(onOpenBluetooth) {
                        Text(stringResource(R.string.bluetooth_settings))
                    }
                }
                else -> Unit
            }
            if (state.link != Link.NO_WATCH) {
                Toggle(R.string.stay_connected, state.link != Link.OFF) {
                    WatchController.setEnabled(it)
                }
            }
        }

        if (missing.isNotEmpty()) Permissions(missing, missing, onGrant)

        if (state.ringing) {
            Button({ WatchController.stopRinging() }, Modifier.fillMaxWidth()) {
                Text(stringResource(R.string.stop_ringing))
            }
        }

        Button(
            onClick = { WatchController.findWatch(!state.findingWatch) },
            enabled = connected, modifier = Modifier.fillMaxWidth()
        ) {
            Text(stringResource(
                if (state.findingWatch) R.string.stop_finding_watch else R.string.find_watch))
        }
        OutlinedButton({ WatchController.sendTest() }, Modifier.fillMaxWidth(), connected) {
            Text(stringResource(R.string.send_test))
        }
        OutlinedButton({ WatchController.syncNow() }, Modifier.fillMaxWidth(), connected) {
            Text(stringResource(R.string.sync_now))
        }
        if (state.link != Link.NO_WATCH) {
            TextButton(onChooseWatch) { Text(stringResource(R.string.choose_other)) }
        }
    }
}

@Composable
private fun Permissions(shown: Set<Access>, missing: Set<Access>, onGrant: (Access) -> Unit) {
    Section(stringResource(R.string.permissions)) {
        shown.forEach { access ->
            Row(Modifier.fillMaxWidth(), Arrangement.spacedBy(8.dp), Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text(stringResource(access.label))
                    Text(stringResource(access.help), style = MaterialTheme.typography.bodySmall)
                }
                if (access in missing) {
                    Button({ onGrant(access) }) { Text(stringResource(R.string.grant)) }
                } else {
                    Text(stringResource(R.string.granted), color = MaterialTheme.colorScheme.primary)
                }
            }
        }
    }
}

@Composable
fun AppsTab(settings: AppSettings) {
    val apps = remember {
        settings.seenApps().toList().sortedBy { (_, label) -> label.lowercase() }
    }
    LazyColumn(contentPadding = PaddingValues(16.dp),
        verticalArrangement = Arrangement.spacedBy(4.dp)) {
        item { Text(stringResource(if (apps.isEmpty()) R.string.apps_empty else R.string.apps_help)) }
        items(apps, key = { it.first }) { (pkg, label) ->
            var allowed by remember(pkg) { mutableStateOf(!settings.isBlocked(pkg)) }
            var priority by remember(pkg) { mutableStateOf(settings.isPriority(pkg)) }
            Row(Modifier.fillMaxWidth(), Arrangement.spacedBy(8.dp), Alignment.CenterVertically) {
                Text(label, Modifier.weight(1f))
                FilterChip(selected = priority, enabled = allowed,
                    label = { Text(stringResource(R.string.priority)) },
                    onClick = {
                        priority = !priority
                        settings.setPriority(pkg, priority)
                        WatchController.settingsChanged()
                    })
                Switch(checked = allowed, onCheckedChange = {
                    allowed = it
                    settings.setBlocked(pkg, !it)
                    WatchController.settingsChanged()
                })
            }
        }
    }
}

@Composable
fun SettingsTab(settings: AppSettings, missing: Set<Access>, onGrant: (Access) -> Unit) {
    ScrollingColumn {
        Permissions(Access.entries.toSet(), missing, onGrant)
        Section(stringResource(R.string.alerts)) {
            var unlocked by remember { mutableStateOf(settings.silentWhenUnlocked) }
            Toggle(R.string.silent_when_unlocked, unlocked) {
                unlocked = it
                settings.silentWhenUnlocked = it
            }
            var hide by remember { mutableStateOf(settings.hideContent) }
            Toggle(R.string.hide_content, hide) {
                hide = it
                settings.hideContent = it
                WatchController.settingsChanged()
            }
            var quiet by remember { mutableStateOf(settings.quietHours) }
            Toggle(R.string.quiet_hours, quiet) {
                quiet = it
                settings.quietHours = it
            }
            if (quiet) {
                Hour(R.string.quiet_start, settings.quietStart) { settings.quietStart = it }
                Hour(R.string.quiet_end, settings.quietEnd) { settings.quietEnd = it }
            }
        }
        Section(stringResource(R.string.replies)) {
            Text(stringResource(R.string.replies_help))
            var replies by remember {
                mutableStateOf(List(Protocol.MAX_REPLIES) { settings.replies.getOrElse(it) { "" } })
            }
            replies.forEachIndexed { i, text ->
                OutlinedTextField(
                    value = text, singleLine = true, modifier = Modifier.fillMaxWidth(),
                    /* What does not fit would be sent cut */
                    isError = text.toByteArray().size > Protocol.MAX_REPLY,
                    onValueChange = { new ->
                        replies = replies.toMutableList().also { it[i] = new }
                    }
                )
            }
            Button(
                enabled = replies.all { it.toByteArray().size <= Protocol.MAX_REPLY },
                onClick = {
                    settings.replies = replies.map { it.trim() }.filter { it.isNotEmpty() }
                    WatchController.settingsChanged()
                }
            ) { Text(stringResource(R.string.save)) }
        }
    }
}

@Composable
private fun ScrollingColumn(content: @Composable () -> Unit) {
    Column(
        Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) { content() }
}

@Composable
private fun Section(title: String, content: @Composable () -> Unit) {
    Card(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text(title, style = MaterialTheme.typography.titleMedium)
            content()
        }
    }
}

@Composable
private fun Toggle(title: Int, checked: Boolean, onChange: (Boolean) -> Unit) {
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Text(stringResource(title), Modifier.weight(1f))
        Switch(checked, onChange)
    }
}

@Composable
private fun Hour(title: Int, initial: Int, onChange: (Int) -> Unit) {
    var hour by remember { mutableIntStateOf(initial) }
    fun step(by: Int) {
        hour = Math.floorMod(hour + by, 24)
        onChange(hour)
    }
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Text(stringResource(title, hour), Modifier.weight(1f))
        OutlinedButton({ step(-1) }) { Text("−") }
        OutlinedButton({ step(1) }, Modifier.padding(start = 8.dp)) { Text("+") }
    }
}
