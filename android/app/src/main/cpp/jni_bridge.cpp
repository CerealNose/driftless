#include "net_receiver.hpp"

#include <cstdlib>
#include <jni.h>
#include <memory>
#include <mutex>
#include <string>

namespace {
std::mutex g_engine_mutex;
std::unique_ptr<driftless::NetReceiver> g_receiver;
std::string g_last_error;
} // namespace

extern "C" {

JNIEXPORT jboolean JNICALL
Java_com_driftless_audio_nativeengine_NativeAudioBridge_nativeStart(
    JNIEnv* env, jobject, jstring hostOrIp, jint port, jstring tokenHex, jint targetBufferMs) {
    const char* host_c = env->GetStringUTFChars(hostOrIp, nullptr);
    const char* tok_c = env->GetStringUTFChars(tokenHex, nullptr);
    std::string host = host_c ? host_c : "";
    std::string tok_str = tok_c ? tok_c : "0";
    if (host_c) env->ReleaseStringUTFChars(hostOrIp, host_c);
    if (tok_c) env->ReleaseStringUTFChars(tokenHex, tok_c);

    uint64_t token = 0;
    if (!tok_str.empty()) {
        token = std::strtoull(tok_str.c_str(), nullptr, 16);
    }

    std::lock_guard<std::mutex> lock(g_engine_mutex);
    if (!g_receiver) {
        g_receiver = std::make_unique<driftless::NetReceiver>();
    }
    std::string err;
    bool ok = g_receiver->start(host, static_cast<uint16_t>(port), token,
                                static_cast<int>(targetBufferMs), err);
    g_last_error = ok ? "" : err;
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_driftless_audio_nativeengine_NativeAudioBridge_nativeStop(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lock(g_engine_mutex);
    if (g_receiver) {
        g_receiver->stop();
    }
}

JNIEXPORT void JNICALL
Java_com_driftless_audio_nativeengine_NativeAudioBridge_nativeSetTargetBufferMs(JNIEnv*, jobject,
                                                                                  jint ms) {
    std::lock_guard<std::mutex> lock(g_engine_mutex);
    if (g_receiver) {
        g_receiver->set_target_buffer_ms(static_cast<int>(ms));
    }
}

JNIEXPORT jboolean JNICALL
Java_com_driftless_audio_nativeengine_NativeAudioBridge_nativeSetMicEnabled(
    JNIEnv*, jobject, jboolean enabled, jint builtinMicDeviceId) {
    std::lock_guard<std::mutex> lock(g_engine_mutex);
    if (!g_receiver) {
        g_last_error = "Audio bridge is not started";
        return JNI_FALSE;
    }
    std::string err;
    bool ok = g_receiver->set_mic_enabled(enabled == JNI_TRUE, static_cast<int>(builtinMicDeviceId), err);
    if (!ok) g_last_error = err;
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_driftless_audio_nativeengine_NativeAudioBridge_nativeSetMicMuted(JNIEnv*, jobject,
                                                                          jboolean muted) {
    std::lock_guard<std::mutex> lock(g_engine_mutex);
    if (g_receiver) {
        g_receiver->set_mic_muted(muted == JNI_TRUE);
    }
}

JNIEXPORT void JNICALL
Java_com_driftless_audio_nativeengine_NativeAudioBridge_nativeSetMicBoostMode(JNIEnv*, jobject,
                                                                              jint mode) {
    std::lock_guard<std::mutex> lock(g_engine_mutex);
    if (!g_receiver) {
        g_receiver = std::make_unique<driftless::NetReceiver>();
    }
    g_receiver->set_mic_boost_mode(static_cast<int>(mode));
}

JNIEXPORT void JNICALL
Java_com_driftless_audio_nativeengine_NativeAudioBridge_nativeGetTelemetry(JNIEnv* env, jobject,
                                                                           jlongArray outArray) {
    if (!outArray) return;
    jsize len = env->GetArrayLength(outArray);
    if (len < 10) return;
    jlong vals[14]{};
    {
        std::lock_guard<std::mutex> lock(g_engine_mutex);
        if (g_receiver) {
            auto s = g_receiver->snapshot();
            vals[0] = s.connected ? 1 : 0;
            vals[1] = s.poor_signal ? 1 : 0;
            vals[2] = s.rtt_ms_x10;
            vals[3] = s.jitter_ms_x10;
            vals[4] = s.loss_permille;
            vals[5] = s.buffer_fill_ms;
            vals[6] = s.late_drops;
            vals[7] = s.underruns;
            vals[8] = s.packets_rx;
            vals[9] = s.output_latency_ms_x10;
            vals[10] = s.target_buffer_ms;
            vals[11] = s.mic_active ? 1 : 0;
            vals[12] = s.mic_muted ? 1 : 0;
            vals[13] = s.mic_level_pct;
        }
    }
    jsize copy_len = len >= 14 ? 14 : (len >= 11 ? 11 : 10);
    env->SetLongArrayRegion(outArray, 0, copy_len, vals);
}

JNIEXPORT jstring JNICALL
Java_com_driftless_audio_nativeengine_NativeAudioBridge_nativeLastError(JNIEnv* env, jobject) {
    std::lock_guard<std::mutex> lock(g_engine_mutex);
    return env->NewStringUTF(g_last_error.c_str());
}

} // extern "C"
