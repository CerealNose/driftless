package com.driftless.audio.network

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.InetSocketAddress
import java.nio.ByteBuffer
import java.nio.ByteOrder

data class DiscoveredPc(
    val hostname: String,
    val lanIp: String,
    val tailscaleIp: String,
    val port: Int,
    val tokenHex: String,
    val lastSeenMs: Long,
)

class LanDiscovery {
    private val _discovered = MutableStateFlow<List<DiscoveredPc>>(emptyList())
    val discovered: StateFlow<List<DiscoveredPc>> = _discovered.asStateFlow()

    private val _discoveryError = MutableStateFlow<String?>(null)
    val discoveryError: StateFlow<String?> = _discoveryError.asStateFlow()

    private var job: Job? = null
    private var socket: DatagramSocket? = null

    fun start(scope: CoroutineScope) {
        if (job?.isActive == true) return
        job = scope.launch(Dispatchers.IO) {
            try {
                val sock = DatagramSocket(null).apply {
                    reuseAddress = true
                    broadcast = true
                    soTimeout = 1500
                    bind(InetSocketAddress(48501))
                }
                _discoveryError.value = null
                socket = sock
                val buf = ByteArray(128)
                val map = LinkedHashMap<String, DiscoveredPc>()

                while (isActive) {
                    try {
                        val pkt = DatagramPacket(buf, buf.size)
                        sock.receive(pkt)
                        if (pkt.length >= 78) {
                            val bb = ByteBuffer.wrap(pkt.data, 0, pkt.length)
                                .order(ByteOrder.LITTLE_ENDIAN)
                            val magic = bb.short.toInt() and 0xFFFF
                            val msgType = bb.get().toInt() and 0xFF
                            bb.get() // reserved
                            if (magic == 0x4C44 && msgType == 0x10) {
                                val port = bb.short.toInt() and 0xFFFF
                                val token = bb.long
                                val hostBytes = ByteArray(32)
                                bb.get(hostBytes)
                                val tsBytes = ByteArray(32)
                                bb.get(tsBytes)

                                val hostname = String(hostBytes).substringBefore('\u0000').ifBlank { "Linux PC" }
                                val tsIp = String(tsBytes).substringBefore('\u0000')
                                val lanIp = pkt.address?.hostAddress ?: continue
                                val tokenHex = if (token != 0L) "%016x".format(token) else ""

                                val now = System.currentTimeMillis()
                                map[lanIp] = DiscoveredPc(
                                    hostname = hostname,
                                    lanIp = lanIp,
                                    tailscaleIp = tsIp,
                                    port = port,
                                    tokenHex = tokenHex,
                                    lastSeenMs = now,
                                )
                                map.entries.removeAll { now - it.value.lastSeenMs > 8000 }
                                _discovered.value = map.values.toList()
                            }
                        }
                    } catch (_: Exception) {
                        val now = System.currentTimeMillis()
                        if (map.entries.removeAll { now - it.value.lastSeenMs > 8000 }) {
                            _discovered.value = map.values.toList()
                        }
                    }
                }
            } catch (e: Exception) {
                _discoveryError.value = e.message ?: "LAN discovery unavailable"
            } finally {
                socket?.close()
                socket = null
            }
        }
    }

    fun stop() {
        job?.cancel()
        job = null
        socket?.close()
        socket = null
    }
}
