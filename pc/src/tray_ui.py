#!/usr/bin/env python3
"""Driftless PC System Tray & QR Pairing Companion for Ubuntu / Debian."""

import io
import json
import os
import shutil
import signal
import subprocess
import threading

import gi
gi.require_version("Gtk", "3.0")
gi.require_version("AyatanaAppIndicator3", "0.1")
gi.require_version("Notify", "0.7")
from gi.repository import AyatanaAppIndicator3, Gdk, GdkPixbuf, GLib, Gtk, Notify

try:
    import qrcode
except ImportError:
    qrcode = None


def find_daemon_binary() -> str:
    script_dir = os.path.dirname(os.path.abspath(__file__))
    candidates = [
        os.path.abspath(os.path.join(script_dir, "..", "build", "driftless-pc")),
        shutil.which("driftless-pc") or "",
    ]
    for c in candidates:
        if c and os.path.isfile(c) and os.access(c, os.X_OK):
            return c
    return ""


class PairingWindow(Gtk.Window):
    """Displays QR code, LAN IP, Tailscale IP, and session token."""

    def __init__(self, info: dict):
        super().__init__(title="Driftless — Pair Android Phone")
        self.set_default_size(380, 500)
        self.set_border_width(16)
        self.set_position(Gtk.WindowPosition.CENTER)

        vbox = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
        self.add(vbox)

        title = Gtk.Label()
        title.set_markup("<b>Scan with Driftless Android App</b>")
        vbox.pack_start(title, False, False, 0)

        uri = info.get("uri", "")
        if qrcode and uri:
            img_bytes = io.BytesIO()
            qr = qrcode.QRCode(border=2, box_size=7)
            qr.add_data(uri)
            qr.make(fit=True)
            pil_img = qr.make_image(fill_color="black", back_color="white")
            pil_img.save(img_bytes, format="PNG")
            loader = GdkPixbuf.PixbufLoader.new_with_type("png")
            loader.write(img_bytes.getvalue())
            loader.close()
            qr_image = Gtk.Image.new_from_pixbuf(loader.get_pixbuf())
            vbox.pack_start(qr_image, False, False, 4)
        else:
            fallback = Gtk.Label(label=f"Pairing URI:\n{uri}")
            fallback.set_selectable(True)
            vbox.pack_start(fallback, False, False, 8)

        ts_ip = info.get("tailscale_ip", "")
        grid = Gtk.Grid(column_spacing=12, row_spacing=6)
        rows = [
            ("LAN IP:", f"{info.get('lan_ip', '-')}:{info.get('port', 48500)}"),
            ("Tailscale IP:", f"{ts_ip or 'Not detected'}"),
            ("Token:", info.get("token", "-")),
        ]
        for idx, (k, v) in enumerate(rows):
            lbl_k = Gtk.Label(xalign=0)
            lbl_k.set_markup(f"<b>{k}</b>")
            lbl_v = Gtk.Label(label=v, xalign=0)
            lbl_v.set_selectable(True)
            grid.attach(lbl_k, 0, idx, 1, 1)
            grid.attach(lbl_v, 1, idx, 1, 1)
        vbox.pack_start(grid, False, False, 6)

        btn_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        copy_uri_btn = Gtk.Button(label="Copy Pairing URI")
        copy_uri_btn.connect("clicked", lambda *_: self._copy_text(uri))
        btn_box.pack_start(copy_uri_btn, True, True, 0)

        if ts_ip:
            copy_ts_btn = Gtk.Button(label="Copy Tailscale IP")
            copy_ts_btn.connect("clicked", lambda *_: self._copy_text(ts_ip))
            btn_box.pack_start(copy_ts_btn, True, True, 0)

        vbox.pack_start(btn_box, False, False, 4)
        self.show_all()

    @staticmethod
    def _copy_text(text: str):
        cb = Gtk.Clipboard.get(Gdk.SELECTION_CLIPBOARD)
        cb.set_text(text, -1)


class DriftlessTrayApp:
    def __init__(self):
        Notify.init("Driftless")
        self.binary = find_daemon_binary()
        self.proc = None
        self.session_info = {}
        self.use_virtual_sink = True
        self.enable_mic = True
        self.mic_default = False
        self.private_mode = False
        self.was_connected = False
        self.conn_notif = None
        self.qr_win = None

        icon_theme = Gtk.IconTheme.get_default()
        tray_icon = "driftless" if icon_theme.has_icon("driftless") else "audio-headphones"
        self.indicator = AyatanaAppIndicator3.Indicator.new(
            "driftless-pc",
            tray_icon,
            AyatanaAppIndicator3.IndicatorCategory.APPLICATION_STATUS,
        )
        self.indicator.set_status(AyatanaAppIndicator3.IndicatorStatus.ACTIVE)

        self.menu = Gtk.Menu()
        self.status_item = Gtk.MenuItem(label="Status: Stopped")
        self.status_item.set_sensitive(False)
        self.menu.append(self.status_item)
        self.menu.append(Gtk.SeparatorMenuItem())

        self.toggle_item = Gtk.MenuItem(label="Start Audio Bridge")
        self.toggle_item.connect("activate", self.on_toggle_bridge)
        self.menu.append(self.toggle_item)

        self.vsink_item = Gtk.CheckMenuItem(label="Mute PC Speakers (Virtual Sink)")
        self.vsink_item.set_active(True)
        self.vsink_item.connect("toggled", self.on_toggle_vsink)
        self.menu.append(self.vsink_item)

        self.mic_item = Gtk.CheckMenuItem(label="Enable Virtual Phone Mic")
        self.mic_item.set_active(True)
        self.mic_item.connect("toggled", self.on_toggle_mic)
        self.menu.append(self.mic_item)

        self.mic_default_item = Gtk.CheckMenuItem(label="Set Phone Mic as Default Input")
        self.mic_default_item.set_active(False)
        self.mic_default_item.connect("toggled", self.on_toggle_mic_default)
        self.menu.append(self.mic_default_item)

        self.private_item = Gtk.CheckMenuItem(label="Private Mode (Hide Token on LAN)")
        self.private_item.set_active(False)
        self.private_item.connect("toggled", self.on_toggle_private)
        self.menu.append(self.private_item)

        self.qr_item = Gtk.MenuItem(label="Show Pairing QR & Tailscale IP...")
        self.qr_item.set_sensitive(False)
        self.qr_item.connect("activate", self.on_show_qr)
        self.menu.append(self.qr_item)

        self.rotate_item = Gtk.MenuItem(label="Rotate Pairing Token")
        self.rotate_item.connect("activate", self.on_rotate_token)
        self.menu.append(self.rotate_item)

        self.menu.append(Gtk.SeparatorMenuItem())
        quit_item = Gtk.MenuItem(label="Quit")
        quit_item.connect("activate", self.on_quit)
        self.menu.append(quit_item)

        self.menu.show_all()
        self.indicator.set_menu(self.menu)

        if self.binary:
            self.start_bridge()
        else:
            self.status_item.set_label("Error: driftless-pc binary not built")

    def start_bridge(self, rotate_token: bool = False):
        if self.proc or not self.binary:
            return
        cmd = [self.binary, "--json-status"]
        if not self.use_virtual_sink:
            cmd.append("--no-virtual-sink")
        if not self.enable_mic:
            cmd.append("--no-mic")
        elif self.mic_default:
            cmd.append("--mic-default")
        if self.private_mode:
            cmd.append("--private")
        if rotate_token:
            cmd.append("--rotate-token")

        self.proc = subprocess.Popen(
            cmd,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            bufsize=1,
        )
        self.toggle_item.set_label("Stop Audio Bridge")
        self.status_item.set_label("Waiting for Android phone...")
        threading.Thread(target=self._read_loop, args=(self.proc,), daemon=True).start()
        threading.Thread(target=self._read_stderr_loop, args=(self.proc,), daemon=True).start()

    def stop_bridge(self):
        if not self.proc:
            return
        try:
            self.proc.send_signal(signal.SIGINT)
            self.proc.wait(timeout=3)
        except Exception:
            self.proc.kill()
        self.proc = None
        self.was_connected = False
        self.session_info = {}
        self.qr_item.set_sensitive(False)
        self.toggle_item.set_label("Start Audio Bridge")
        self.status_item.set_label("Status: Stopped")

    def _read_loop(self, proc):
        if not proc or not proc.stdout:
            return
        for line in proc.stdout:
            line = line.strip()
            if not line:
                continue
            try:
                data = json.loads(line)
                GLib.idle_add(self._handle_event, data)
            except json.JSONDecodeError:
                pass
        GLib.idle_add(self._on_proc_exit, proc)

    def _read_stderr_loop(self, proc):
        if not proc or not proc.stderr:
            return
        errors = []
        for line in proc.stderr:
            line = line.strip()
            if line:
                errors.append(line)
        if errors and proc.returncode not in (0, None, -signal.SIGINT, -signal.SIGTERM):
            GLib.idle_add(self._notify_error, errors[-1])

    def _notify_error(self, message: str):
        Notify.Notification.new("Driftless PC Error", message, "dialog-error").show()

    def _on_proc_exit(self, proc):
        if self.proc is proc and proc.poll() is not None:
            self.proc = None
            self.toggle_item.set_label("Start Audio Bridge")
            self.status_item.set_label("Status: Stopped")
            self.qr_item.set_sensitive(False)

    def _notify_connection(self, title: str, body: str):
        if self.conn_notif is None:
            self.conn_notif = Notify.Notification.new(title, body, "audio-headphones")
        else:
            self.conn_notif.update(title, body, "audio-headphones")
        self.conn_notif.show()

    def _handle_event(self, data: dict):
        ev = data.get("event")
        if ev == "started":
            self.session_info = data
            self.qr_item.set_sensitive(True)
            ts = data.get("tailscale_ip") or "no TS"
            self.status_item.set_label(f"Ready ({data.get('lan_ip')} | {ts})")
        elif ev == "telemetry":
            if data.get("connected"):
                net = "Tailscale" if data.get("tailscale") else "LAN"
                rtt = data.get("rtt_ms", 0.0)
                loss = data.get("loss_pct", 0.0)
                br = data.get("bitrate_kbps", 192)
                fec = "+FEC" if data.get("fec") else ""
                poor = data.get("poor_signal", False)

                if not self.was_connected:
                    self.was_connected = True
                    self._notify_connection(
                        "Driftless Connected",
                        f"Streaming audio to {data.get('client_ip')} via {net}",
                    )

                mic_tag = " • Mic:RX" if data.get("mic_rx") else ""
                if poor:
                    self.status_item.set_label(
                        f"Weak Link ({net}) • RTT {rtt:.0f}ms • {br}k{fec}{mic_tag} • Loss {loss:.1f}%"
                    )
                else:
                    self.status_item.set_label(
                        f"Live ({net}) • RTT {rtt:.0f}ms • {br}k{fec}{mic_tag} • Loss {loss:.1f}%"
                    )
            else:
                if self.was_connected:
                    self.was_connected = False
                    self._notify_connection(
                        "Driftless Disconnected",
                        "Phone disconnected from audio bridge.",
                    )
                self.status_item.set_label("Waiting for Android phone...")

    def on_toggle_bridge(self, _):
        if self.proc:
            self.stop_bridge()
        else:
            self.start_bridge()

    def on_toggle_vsink(self, widget):
        self.use_virtual_sink = widget.get_active()
        if self.proc:
            self.stop_bridge()
            self.start_bridge()

    def on_toggle_mic(self, widget):
        self.enable_mic = widget.get_active()
        self.mic_default_item.set_sensitive(self.enable_mic)
        if self.proc:
            self.stop_bridge()
            self.start_bridge()

    def on_toggle_mic_default(self, widget):
        self.mic_default = widget.get_active()
        if self.proc and self.enable_mic:
            self.stop_bridge()
            self.start_bridge()

    def on_toggle_private(self, widget):
        self.private_mode = widget.get_active()
        if self.proc:
            self.stop_bridge()
            self.start_bridge()

    def on_rotate_token(self, _):
        was_running = self.proc is not None
        if was_running:
            self.stop_bridge()
        if self.qr_win:
            self.qr_win.destroy()
            self.qr_win = None
        if was_running:
            self.start_bridge(rotate_token=True)
        Notify.Notification.new(
            "Driftless Token Rotated",
            "A new pairing token has been generated. Re-scan QR on your phone.",
            "audio-headphones",
        ).show()

    def on_show_qr(self, _):
        if not self.session_info:
            return
        if self.qr_win and self.qr_win.get_visible():
            self.qr_win.present()
        else:
            self.qr_win = PairingWindow(self.session_info)

    def on_quit(self, _):
        self.stop_bridge()
        Gtk.main_quit()


def main():
    app = DriftlessTrayApp()
    signal.signal(signal.SIGINT, lambda *_: app.on_quit(None))
    Gtk.main()


if __name__ == "__main__":
    main()
