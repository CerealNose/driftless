# Windows playback sender

Stream the default Windows playback device to one Driftless Android receiver.
This is a console application for Windows 10/11. It uses WASAPI shared-mode
loopback, so local playback continues. It does not install a virtual audio
driver or provide the Linux tray or phone microphone features.

## Build and test

Install Git, CMake 3.20 or newer and Visual Studio 2022 with Desktop development
with C++ and a Windows SDK. In PowerShell at the repository root, run:

```powershell
cmake -S pc -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
.\build\Release\driftless-pc.exe --check-device
```

CMake fetches Opus 1.5.2 on the first build. The test uses synthetic PCM and
does not require a sound card. The device check opens the default playback
endpoint without starting capture or opening a network socket.

## Connect

1. Choose the Windows output device before starting the sender. Run
   `.\build\Release\driftless-pc.exe` and keep its console open.
2. In the Android app enter the PC's IPv4 address (use `ipconfig`), UDP port
   `48500` and the 16-digit hexadecimal token printed in the console. Use the
   PC's Tailscale IPv4 address for a Tailscale connection. Leave the mic off.
3. Connect and play sound. The sender captures the **entire default output**,
   including notification sounds. Only stream with everyone's consent.
4. Disconnect in the app or press Ctrl+C on the PC. Capture stops on goodbye
   or after five seconds without receiver reports. Restart the sender to rotate
   the token or switch output devices.

For optional LAN discovery, start with `--discover`. While waiting for a
receiver the PC broadcasts its hostname and port on UDP 48501 every two
seconds. The token stays out of discovery packets. Enter it manually.

Use a trusted private network or Tailscale. The token filters stray traffic
but the UDP protocol does not encrypt audio or control packets. Keep the
token private. Do not forward these ports to the internet. If Windows asks,
allow the application only on the intended private network.

## Troubleshooting

- If pairing stalls, check the IP address, firewall and current token. A
  second receiver must wait for the first to disconnect or time out.
- If the output is silent, play sound through the default output selected
  at startup. WASAPI may send no samples during silence. Protected content
  can be excluded from loopback.
- If the device is unplugged or changes, select a working default output,
  run `--check-device` again and restart the sender.
