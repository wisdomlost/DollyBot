package com.example.dollybot.connection

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import java.io.Closeable
import java.io.InputStream
import java.io.OutputStream
import java.net.InetSocketAddress
import java.net.Socket
import java.io.IOException
import java.util.UUID
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.launch
import kotlinx.coroutines.selects.select
import kotlinx.coroutines.withContext

/** One reader and one frame writer for either transport. */
internal interface CarLink {
    suspend fun connect(device: BluetoothDevice)
    suspend fun connectWifi(host: String, key: String) { error("Wi-Fi unavailable") }
    fun send(packet: Packet)
    fun discardControlPackets() = Unit
    fun close()
}

internal class BluetoothLink(
    private val scope: CoroutineScope,
    private val receive: (Packet) -> Unit,
    private val disconnected: (Throwable) -> Unit
) : CarLink {
    private data class QueuedControl(val packet: Packet, val generation: Int)

    @Volatile private var socket: Closeable? = null
    @Volatile private var closed = false
    @Volatile private var controlGeneration = 0
    private val urgent = Channel<Packet>(Channel.UNLIMITED)
    private val commands = Channel<Packet>(Channel.UNLIMITED)
    private val motion = Channel<QueuedControl>(Channel.CONFLATED)
    private val gimbal = Channel<QueuedControl>(Channel.CONFLATED)
    private var reader: Job? = null
    private var writer: Job? = null

    @SuppressLint("MissingPermission")
    override suspend fun connect(device: BluetoothDevice) = withContext(Dispatchers.IO) {
        val connection = device.createRfcommSocketToServiceRecord(
            UUID.fromString("00001101-0000-1000-8000-00805F9B34FB")
        )
        socket = connection
        if (closed) {
            connection.close()
            throw IOException("Connection cancelled")
        }
        connection.connect()
        if (closed) throw IOException("Connection cancelled")
        startStreams(connection.inputStream, connection.outputStream)
    }

    override suspend fun connectWifi(host: String, key: String) = withContext(Dispatchers.IO) {
        require(host.split('.').let { parts ->
            parts.size == 4 && parts.all { it.length in 1..3 && it.all(Char::isDigit) &&
                it.toIntOrNull() in 0..255 }
        }) { "请填 S3 的 IPv4 地址" }
        val connection = Socket()
        socket = connection
        if (closed) {
            connection.close()
            throw IOException("Connection cancelled")
        }
        connection.tcpNoDelay = true
        connection.connect(InetSocketAddress(host, 9001), 3000)
        connection.soTimeout = 2200
        val input = connection.getInputStream()
        val output = connection.getOutputStream()
        pairWithS3(input, output, key)
        connection.soTimeout = 0
        if (closed) throw IOException("Connection cancelled")
        startStreams(input, output)
    }

    private fun startStreams(input: InputStream, output: OutputStream) {
        reader = scope.launch(Dispatchers.IO) {
            try {
                val decoder = PacketDecoder()
                val bytes = ByteArray(1024)
                while (!closed) {
                    val length = input.read(bytes)
                    if (length < 0) throw IOException("车辆连接已断开")
                    decoder.feed(bytes.copyOf(length)).forEach(receive)
                }
            } catch (error: IOException) {
                if (!closed) disconnected(error)
            }
        }
        writer = scope.launch(Dispatchers.IO) {
            try {
                while (!closed) {
                    val packet = urgent.tryReceive().getOrNull() ?: select<Packet?> {
                        urgent.onReceive { it }
                        commands.onReceive { it }
                        motion.onReceive { it.currentPacket() }
                        gimbal.onReceive { it.currentPacket() }
                    }
                    if (packet == null) continue
                    output.write(packet.encode())
                    output.flush()
                }
            } catch (error: IOException) {
                if (!closed) disconnected(error)
            }
        }
    }

    override fun send(packet: Packet) {
        if (closed) return
        when (packet.type) {
            Wire.STOP -> {
                motion.tryReceive()
                urgent.trySend(packet)
            }
            Wire.MOTION, Wire.LEASE -> motion.trySend(QueuedControl(packet, controlGeneration))
            Wire.GIMBAL -> gimbal.trySend(QueuedControl(packet, controlGeneration))
            else -> commands.trySend(packet)
        }
    }

    private fun QueuedControl.currentPacket(): Packet? =
        packet.takeIf { generation == controlGeneration }

    override fun discardControlPackets() {
        // The writer may have selected a control packet before processing the page exit.
        controlGeneration++
        motion.tryReceive()
        gimbal.tryReceive()
    }

    override fun close() {
        closed = true
        runCatching { socket?.close() }
        reader?.cancel()
        writer?.cancel()
        urgent.close()
        commands.close()
        motion.close()
        gimbal.close()
    }
}
