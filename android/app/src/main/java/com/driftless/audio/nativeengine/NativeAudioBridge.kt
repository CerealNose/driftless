package com.driftless.audio.nativeengine

data class TelemetrySnapshot(
    val connected: Boolean = false,
    val poorSignal: Boolean = false,
    val rttMs: Float = 0f,
    val jitterMs: Float = 0f,
    val lossPct: Float = 0f,
    val bufferFillMs: Int = 0,
    val lateDrops: Long = 0,
    val underruns: Long = 0,
    val packetsRx: Long = 0,
    val outputLatencyMs: Float = 0f,
    val targetBufferMs: Int = 15,
)

object NativeAudioBridge {
    init {
        System.loadLibrary("driftless_audio")
    }

    external fun nativeStart(
        hostOrIp: String,
        port: Int,
        tokenHex: String,
        targetBufferMs: Int,
    ): Boolean

    external fun nativeStop()

    external fun nativeSetTargetBufferMs(ms: Int)

    private external fun nativeGetTelemetry(outArray: LongArray)

    external fun nativeLastError(): String

    fun getTelemetry(): TelemetrySnapshot {
        val arr = LongArray(11)
        nativeGetTelemetry(arr)
        return TelemetrySnapshot(
            connected = arr[0] == 1L,
            poorSignal = arr[1] == 1L,
            rttMs = arr[2] / 10f,
            jitterMs = arr[3] / 10f,
            lossPct = arr[4] / 10f,
            bufferFillMs = arr[5].toInt(),
            lateDrops = arr[6],
            underruns = arr[7],
            packetsRx = arr[8],
            outputLatencyMs = arr[9] / 10f,
            targetBufferMs = arr[10].toInt().coerceAtLeast(10),
        )
    }
}
