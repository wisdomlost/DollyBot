package com.example.dollybot

import android.os.Bundle
import android.annotation.SuppressLint
import android.Manifest
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothManager
import android.os.Build
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.lifecycle.ViewModelProvider
import com.example.dollybot.connection.DollyBotViewModel
import com.example.dollybot.ui.DollyBotActions
import com.example.dollybot.ui.DollyBotApp
import com.example.dollybot.ui.RecordingMode
import com.example.dollybot.ui.theme.DollybotTheme

class MainActivity : ComponentActivity() {
    private val session by lazy { ViewModelProvider(this)[DollyBotViewModel::class.java] }
    private var pendingBluetoothAction: () -> Unit = {}
    private var pendingWifiAction: (() -> Unit)? = null
    private val networkPermission = registerForActivityResult(
        ActivityResultContracts.RequestPermission()
    ) { granted ->
        if (granted) pendingWifiAction?.invoke()
        else android.widget.Toast.makeText(this, "连接 S3 需要本地网络权限", android.widget.Toast.LENGTH_LONG).show()
        pendingWifiAction = null
    }
    private val permissionRequest = registerForActivityResult(
        ActivityResultContracts.RequestMultiplePermissions()
    ) {
        session.refreshDevices()
        if (session.hasPermission) pendingBluetoothAction()
        pendingBluetoothAction = {}
    }
    private val enableBluetooth = registerForActivityResult(
        ActivityResultContracts.StartActivityForResult()
    ) {
        session.refreshDevices()
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        val actions = object : DollyBotActions by session {
            // Keep these entry points explicit so they cannot fall back to no-op defaults.
            override fun setControlPageActive(active: Boolean) = session.setControlPageActive(active)
            override fun selectRecordingMode(mode: RecordingMode) = session.selectRecordingMode(mode)
            override fun startRecording(mode: RecordingMode) = session.startRecording(mode)
            override fun sendTrajectory(id: String) = session.sendTrajectory(id)
            override fun refreshDevices() = withBluetoothPermission { session.refreshDevices() }
            override fun connectWifi(host: String, key: String) {
                val permission = "android.permission.ACCESS_LOCAL_NETWORK"
                if (Build.VERSION.SDK_INT >= 37 && checkSelfPermission(permission) !=
                    android.content.pm.PackageManager.PERMISSION_GRANTED) {
                    pendingWifiAction = { session.connectWifi(host, key) }
                    networkPermission.launch(permission)
                } else session.connectWifi(host, key)
            }
            @SuppressLint("MissingPermission")
            override fun connect() = withBluetoothPermission {
                val adapter = getSystemService(BluetoothManager::class.java)?.adapter
                if (adapter != null && !adapter.isEnabled) {
                    enableBluetooth.launch(android.content.Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE))
                } else session.connect()
            }
        }
        setContent {
            val state by session.state.collectAsState()
            DollybotTheme {
                DollyBotApp(state, actions)
            }
        }
    }

    private fun withBluetoothPermission(action: () -> Unit) {
        if (Build.VERSION.SDK_INT >= 31 && !session.hasPermission) {
            pendingBluetoothAction = action
            permissionRequest.launch(arrayOf(Manifest.permission.BLUETOOTH_CONNECT))
        } else action()
    }

    override fun onStop() {
        super.onStop()
        if (!isChangingConfigurations) session.onBackground()
    }
}
