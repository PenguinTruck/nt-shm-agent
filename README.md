# nt-shm-agent

Windows guest session agent for [NT-Seamless](https://github.com/PenguinTruck/nt-seamless), communicating with Linux host compositors ([nt-rail](https://github.com/PenguinTruck/nt-rail)) and audio daemons ([nt-audio](https://github.com/PenguinTruck/nt-audio)) over a single 128 MB QEMU IVSHMEM-plain PCI BAR2 region.

## Components

| Binary | Role |
|---|---|
| `nt-shm-agent.exe` | Interactive user-session agent: per-HWND Windows Graphics Capture (WGC) into IVSHMEM ring slots, high-frequency `SendInput` / Z-order / lazy cursor-park injection, WASAPI `IAudioClient3` low-latency loopback + mic bridge, and live geometry/alpha metadata. |
| `nt-vsock-rdp.exe` | Lightweight boot-time `SYSTEM` relay forwarding VirtIO `AF_VSOCK` port 3389 ↔ `127.0.0.1:3389` (stock `TermService`), enabling IP-less / `--no-net` RAIL without any `TermService` DLL injection. |
| `nt-url-open.exe` | Registered Windows browser handler (`NTSeamlessBrowser`) forwarding `http://`, `https://`, and `mailto:` links over `AF_VSOCK` port 5680 to the Linux default browser. |
| `nt-tsf64.dll` / `nt-tsf32.dll` | 64-bit and WoW64 32-bit Windows Text Services Framework (TSF) COM Text Input Processor (TIP) bridging Linux IME composition & commit text into Win32, UWP/WinUI3, and Electron apps. |
| `nt-video-agent.exe` | Legacy TCP/GDI window capture fallback agent. |
| `nt-agent.exe` | Minimal Win32 window-list & bitmap prototype agent. |

## Architecture

- **Zero-copy IVSHMEM**: Opens the QEMU `ivshmem-plain` PCI BAR2 device via SetupAPI (`GUID_DEVINTERFACE_IVSHMEM`) and maps the shared 128 MB region directly into user space.
- **Per-window WGC capture**: Uses `Windows.Graphics.Capture` + D3D11 staging textures to capture each visible window (preserving premultiplied ARGB32 alpha for rounded corners, shadows, and layered glass overlays) at up to host refresh rate.
- **WASAPI `IAudioClient3`**: Runs `InitializeSharedAudioStream` at the minimum hardware period (~2.67 ms on HDA/VirtIO audio) with MMCSS `"Pro Audio"` priority, writing 48 kHz stereo float32 frames into the lock-free IVSHMEM audio ring.
- **Input & cursor parking**: Consumes the lock-free input queue for sub-millisecond mouse/wheel/keyboard events, supports host-master Z-order raises (`NT_SHM_MOUSE_RAISE`), and provides an on-demand `1x1` off-screen cursor-park catcher window when `--cursor-park window` mode is active.

## Build (Cross-compile on Linux)

Requires `gcc-mingw-w64-x86-64` and `gcc-mingw-w64-i686`:

```sh
make
```

## Deploy to a Windows VM

Using QEMU Guest Agent (`virsh qemu-agent-command`) and an optional `NT_LAYER_SH` helper:

```sh
NT_LAYER_SH=/path/to/nt-layer.sh ./scripts/deploy-shm-agent.sh dev1
```

This uploads `nt-shm-agent.exe`, `nt-tsf64.dll`, and `nt-tsf32.dll` to `C:\nt-seamless\`, grants `ALL APPLICATION PACKAGES` read/execute ACLs for WinUI3/UWP apps, registers both 64-bit and 32-bit TSF COM servers via `regsvr32`, and installs the `NTShmAgent` interactive logon task.

## License

MIT — see [LICENSE](LICENSE).
