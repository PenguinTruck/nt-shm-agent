#!/usr/bin/env bash
set -euo pipefail
LAYER="${1:-dev1}"
VM="nt-${LAYER}"
DIR="$(cd "$(dirname "$0")/.." DIR="$(cd "$(dirname "$0")" && pwd)"DIR="$(cd "$(dirname "$0")" && pwd)" pwd)"

make -C "$DIR" nt-agent.exe

"${NT_LAYER_SH:-$HOME/vms/nt-base/nt-layer.sh}" exec "$LAYER" '
Stop-Process -Name nt-agent -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force -Path C:\nt-seamless | Out-Null
' >/dev/null

python3 - "$VM" "$DIR/nt-agent.exe" <<'PY'
import sys, subprocess, json, base64
vm, src = sys.argv[1], sys.argv[2]
def qga(payload):
    out = subprocess.check_output(['virsh', '-c', 'qemu:///system', 'qemu-agent-command', vm, json.dumps(payload)], text=True)
    return json.loads(out)['return']
data = open(src, 'rb').read()
h = qga({'execute': 'guest-file-open', 'arguments': {'path': r'C:\nt-seamless\nt-agent.exe', 'mode': 'wb'}})
try:
    for i in range(0, len(data), 48*1024):
        qga({'execute': 'guest-file-write', 'arguments': {'handle': h, 'buf-b64': base64.b64encode(data[i:i+48*1024]).decode()}})
finally:
    qga({'execute': 'guest-file-close', 'arguments': {'handle': h}})
print(f"Uploaded {len(data)} bytes to {vm}")
PY

"${NT_LAYER_SH:-$HOME/vms/nt-base/nt-layer.sh}" exec "$LAYER" '
schtasks /Create /TN "NTSeamlessAgent" /TR "cmd /c C:\nt-seamless\nt-agent.exe > C:\nt-seamless\agent.log 2>&1" /SC ONLOGON /RU dev /RP dev /IT /RL HIGHEST /F | Out-Null
schtasks /Run /TN "NTSeamlessAgent" | Out-Null
'
echo "Deployed and started nt-agent.exe on ${VM}"
