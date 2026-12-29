package com.driftless.audio.network

import android.content.Context
import android.net.Uri
import org.json.JSONArray
import org.json.JSONObject

data class SavedHost(
    val name: String,
    val lanIp: String,
    val tailscaleIp: String,
    val port: Int = 48500,
    val tokenHex: String = "",
)

object HostStore {
    private const val PREFS_NAME = "driftless_hosts"
    private const val KEY_HOSTS = "saved_hosts_v1"
    private const val KEY_LAST_IP = "last_ip"
    private const val KEY_LAST_PORT = "last_port"
    private const val KEY_LAST_TOKEN = "last_token"
    private const val KEY_BUFFER_MS = "target_buffer_ms"
    private const val KEY_MIC_BOOST = "mic_boost_mode"

    fun parsePairingUri(raw: String): SavedHost? {
        val trimmed = raw.trim()
        if (!trimmed.startsWith("driftless://")) return null
        return try {
            val uri = Uri.parse(trimmed)
            val host = uri.host ?: return null
            val port = if (uri.port > 0) uri.port else 48500
            val token = uri.getQueryParameter("token") ?: ""
            val ts = uri.getQueryParameter("ts") ?: ""
            val name = uri.getQueryParameter("name") ?: host
            SavedHost(
                name = name,
                lanIp = host,
                tailscaleIp = ts,
                port = port,
                tokenHex = token,
            )
        } catch (_: Exception) {
            null
        }
    }

    fun loadLastConfig(context: Context): Triple<String, Int, String> {
        val sp = context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
        return Triple(
            sp.getString(KEY_LAST_IP, "") ?: "",
            sp.getInt(KEY_LAST_PORT, 48500),
            sp.getString(KEY_LAST_TOKEN, "") ?: "",
        )
    }

    fun saveLastConfig(context: Context, ip: String, port: Int, tokenHex: String) {
        context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE).edit()
            .putString(KEY_LAST_IP, ip.trim())
            .putInt(KEY_LAST_PORT, port)
            .putString(KEY_LAST_TOKEN, tokenHex.trim())
            .apply()
    }

    fun loadTargetBufferMs(context: Context): Int {
        return context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
            .getInt(KEY_BUFFER_MS, 15)
            .coerceIn(10, 30)
    }

    fun saveTargetBufferMs(context: Context, ms: Int) {
        context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE).edit()
            .putInt(KEY_BUFFER_MS, ms.coerceIn(10, 30))
            .apply()
    }

    fun loadMicBoostMode(context: Context): Int {
        return context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
            .getInt(KEY_MIC_BOOST, 1)
            .coerceIn(0, 2)
    }

    fun saveMicBoostMode(context: Context, mode: Int) {
        context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE).edit()
            .putInt(KEY_MIC_BOOST, mode.coerceIn(0, 2))
            .apply()
    }

    fun loadHosts(context: Context): List<SavedHost> {
        val raw = context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
            .getString(KEY_HOSTS, "[]") ?: "[]"
        val out = mutableListOf<SavedHost>()
        try {
            val arr = JSONArray(raw)
            for (i in 0 until arr.length()) {
                val obj = arr.getJSONObject(i)
                out.add(
                    SavedHost(
                        name = obj.optString("name", "PC"),
                        lanIp = obj.optString("lanIp", ""),
                        tailscaleIp = obj.optString("tailscaleIp", ""),
                        port = obj.optInt("port", 48500),
                        tokenHex = obj.optString("tokenHex", ""),
                    )
                )
            }
        } catch (_: Exception) {
        }
        return out
    }

    fun upsertHost(context: Context, host: SavedHost) {
        val current = loadHosts(context).toMutableList()
        current.removeAll {
            (it.lanIp.isNotBlank() && it.lanIp == host.lanIp) ||
                (it.tailscaleIp.isNotBlank() && it.tailscaleIp == host.tailscaleIp)
        }
        current.add(0, host)
        val trimmed = current.take(8)
        val arr = JSONArray()
        for (h in trimmed) {
            arr.put(
                JSONObject().apply {
                    put("name", h.name)
                    put("lanIp", h.lanIp)
                    put("tailscaleIp", h.tailscaleIp)
                    put("port", h.port)
                    put("tokenHex", h.tokenHex)
                }
            )
        }
        context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE).edit()
            .putString(KEY_HOSTS, arr.toString())
            .apply()
    }
}
