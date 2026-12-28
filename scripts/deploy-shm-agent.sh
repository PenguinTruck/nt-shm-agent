#!/usr/bin/env bash
set -euo pipefail
LAYER="${1:-dev1}"
VM="nt-${LAYER}"
DIR="$(cd "$(dirname "$0")/.." && pwd)"

make -C "$DIR" nt-shm-agent.exe nt-vsock-rdp.exe nt-url-open.exe nt-tsf64.dll nt-tsf32.dll

"${NT_LAYER_SH:-$HOME/vms/nt-base/nt-layer.sh}" exec "$LAYER" '
Disable-ScheduledTask -TaskName NTVideoAgent -EA SilentlyContinue | Out-Null
Stop-Process -Name nt-video-agent,nt-shm-agent,nt-vsock-rdp -Force -EA SilentlyContinue
New-Item -ItemType Directory -Force -Path C:\nt-seamless | Out-Null
# Move any loaded TSF DLLs aside so Windows lets us replace them without reboot
foreach ($f in @("nt-tsf64.dll", "nt-tsf32.dll")) {
    $p = "C:\nt-seamless\$f"
    if (Test-Path $p) {
        $old = "C:\nt-seamless\$f.old.$([DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds())"
        Move-Item -Force -Path $p -Destination $old -EA SilentlyContinue
    }
}
Get-ChildItem C:\nt-seamless\nt-tsf*.old.* -EA SilentlyContinue | Remove-Item -Force -EA SilentlyContinue
exit 0
' >/dev/null

python3 - "$VM" "$DIR/nt-shm-agent.exe" "$DIR/nt-vsock-rdp.exe" "$DIR/nt-url-open.exe" "$DIR/nt-tsf64.dll" "$DIR/nt-tsf32.dll" "$DIR/scripts/default-browser-assoc.xml" <<'PY'
import sys, subprocess, json, base64, os
vm = sys.argv[1]
files = [
    (sys.argv[2], r'C:\nt-seamless\nt-shm-agent.exe'),
    (sys.argv[3], r'C:\nt-seamless\nt-vsock-rdp.exe'),
    (sys.argv[4], r'C:\nt-seamless\nt-url-open.exe'),
    (sys.argv[5], r'C:\nt-seamless\nt-tsf64.dll'),
    (sys.argv[6], r'C:\nt-seamless\nt-tsf32.dll'),
    (sys.argv[7], r'C:\nt-seamless\default-browser-assoc.xml'),
]
def qga(payload):
    out = subprocess.check_output(['virsh', '-c', 'qemu:///system', 'qemu-agent-command', vm, json.dumps(payload)], text=True)
    return json.loads(out)['return']
for src, dst in files:
    data = open(src, 'rb').read()
    h = qga({'execute': 'guest-file-open', 'arguments': {'path': dst, 'mode': 'wb'}})
    try:
        for i in range(0, len(data), 48*1024):
            qga({'execute': 'guest-file-write', 'arguments': {'handle': h, 'buf-b64': base64.b64encode(data[i:i+48*1024]).decode()}})
    finally:
        qga({'execute': 'guest-file-close', 'arguments': {'handle': h}})
    print(f"Uploaded {os.path.basename(src)} ({len(data)} bytes) -> {vm}:{dst}")
PY

"${NT_LAYER_SH:-$HOME/vms/nt-base/nt-layer.sh}" exec "$LAYER" '
# Grant ALL APPLICATION PACKAGES (UWP/WinUI3) & RESTRICTED PACKAGES execute access to C:\nt-seamless & TSF DLLs
icacls C:\nt-seamless /grant "*S-1-15-2-1:(OI)(CI)(RX)" "*S-1-15-2-2:(OI)(CI)(RX)" /Q | Out-Null
icacls C:\nt-seamless\nt-tsf64.dll /grant "*S-1-15-2-1:(RX)" "*S-1-15-2-2:(RX)" /Q | Out-Null
icacls C:\nt-seamless\nt-tsf32.dll /grant "*S-1-15-2-1:(RX)" "*S-1-15-2-2:(RX)" /Q | Out-Null

# Register both 64-bit and 32-bit (WoW64) COM + TSF profiles
$p64 = Start-Process -FilePath "$env:SystemRoot\System32\regsvr32.exe" -ArgumentList "/s","C:\nt-seamless\nt-tsf64.dll" -Wait -PassThru
$p32 = Start-Process -FilePath "$env:SystemRoot\SysWOW64\regsvr32.exe" -ArgumentList "/s","C:\nt-seamless\nt-tsf32.dll" -Wait -PassThru
Write-Host ("regsvr32 x64=" + $p64.ExitCode + " x86=" + $p32.ExitCode)

# Register NT-Seamless Linux Browser (http/https/mailto -> Linux xdg-open via AF_VSOCK:5680)
New-Item -Path "HKLM:\SOFTWARE\Classes\NTSeamlessURL\shell\open\command" -Force | Out-Null
Set-ItemProperty -Path "HKLM:\SOFTWARE\Classes\NTSeamlessURL" -Name "(default)" -Value "NT-Seamless Linux Browser URL"
Set-ItemProperty -Path "HKLM:\SOFTWARE\Classes\NTSeamlessURL" -Name "URL Protocol" -Value ""
Set-ItemProperty -Path "HKLM:\SOFTWARE\Classes\NTSeamlessURL\shell\open\command" -Name "(default)" -Value '"C:\nt-seamless\nt-url-open.exe" "%1"'
$cap = "HKLM:\SOFTWARE\Clients\StartMenuInternet\NTSeamlessBrowser\Capabilities"
New-Item -Path "$cap\URLAssociations" -Force | Out-Null
New-Item -Path "HKLM:\SOFTWARE\Clients\StartMenuInternet\NTSeamlessBrowser\shell\open\command" -Force | Out-Null
Set-ItemProperty -Path "HKLM:\SOFTWARE\Clients\StartMenuInternet\NTSeamlessBrowser" -Name "(default)" -Value "NT-Seamless Linux Browser"
Set-ItemProperty -Path "HKLM:\SOFTWARE\Clients\StartMenuInternet\NTSeamlessBrowser\shell\open\command" -Name "(default)" -Value '"C:\nt-seamless\nt-url-open.exe"'
Set-ItemProperty -Path $cap -Name "ApplicationName" -Value "NT-Seamless Linux Browser"
Set-ItemProperty -Path $cap -Name "ApplicationDescription" -Value "Open web links directly in the Linux host default browser via AF_VSOCK"
Set-ItemProperty -Path "$cap\URLAssociations" -Name "http" -Value "NTSeamlessURL"
Set-ItemProperty -Path "$cap\URLAssociations" -Name "https" -Value "NTSeamlessURL"
Set-ItemProperty -Path "$cap\URLAssociations" -Name "mailto" -Value "NTSeamlessURL"
New-Item -Path "HKLM:\SOFTWARE\RegisteredApplications" -Force | Out-Null
Set-ItemProperty -Path "HKLM:\SOFTWARE\RegisteredApplications" -Name "NTSeamlessBrowser" -Value "Software\Clients\StartMenuInternet\NTSeamlessBrowser\Capabilities"

# Layer 1: Safely merge http/https/mailto -> NTSeamlessURL into OEMDefaultAssociations via official DISM
# (preserving all existing Windows file associations; applies automatically to new user profiles / fresh images)
$baseXmlPath = "C:\Windows\System32\OEMDefaultAssociations.xml"
$exportXmlPath = "C:\nt-seamless\oem-base-export.xml"
$mergedXmlPath = "C:\nt-seamless\default-browser-assoc.xml"
[xml]$doc = $null
if (Test-Path $baseXmlPath) {
    try {
        [xml]$cand = Get-Content -Path $baseXmlPath -Raw -Encoding UTF8
        if ($cand.DefaultAssociations -and @($cand.DefaultAssociations.Association).Count -ge 10) { $doc = $cand }
    } catch {}
}
if ($null -eq $doc) {
    $pe = Start-Process -FilePath "$env:SystemRoot\System32\Dism.exe" -ArgumentList "/Online","/Export-DefaultAppAssociations:$exportXmlPath" -Wait -PassThru -WindowStyle Hidden
    if ($pe.ExitCode -eq 0 -and (Test-Path $exportXmlPath)) {
        try { [xml]$doc = Get-Content -Path $exportXmlPath -Raw -Encoding UTF8 } catch {}
    }
}
if ($null -eq $doc -or -not $doc.DefaultAssociations) {
    [xml]$doc = Get-Content -Path $mergedXmlPath -Raw -Encoding UTF8
} else {
    $root = $doc.DefaultAssociations
    foreach ($id in @("http","https","mailto")) {
        foreach ($old in @($root.SelectNodes("Association[@Identifier='$id']"))) { $root.RemoveChild($old) | Out-Null }
        $el = $doc.CreateElement("Association")
        $el.SetAttribute("Identifier", $id)
        $el.SetAttribute("ProgId", "NTSeamlessURL")
        $el.SetAttribute("ApplicationName", "NT-Seamless Linux Browser")
        $root.AppendChild($el) | Out-Null
    }
    $utf8NoBom = New-Object System.Text.UTF8Encoding($false)
    $sw = New-Object System.IO.StreamWriter($mergedXmlPath, $false, $utf8NoBom)
    $doc.Save($sw)
    $sw.Close()
}
$dismProc = Start-Process -FilePath "$env:SystemRoot\System32\Dism.exe" -ArgumentList "/Online","/Import-DefaultAppAssociations:$mergedXmlPath" -Wait -PassThru -WindowStyle Hidden
Write-Host ("DISM Import-DefaultAppAssociations exit=" + $dismProc.ExitCode)

schtasks /Create /TN "NTVsockRdpRelay" /TR "C:\nt-seamless\nt-vsock-rdp.exe" /SC ONSTART /RU SYSTEM /RL HIGHEST /F | Out-Null
schtasks /Run /TN "NTVsockRdpRelay" 2>$null | Out-Null
schtasks /Create /TN "NTShmAgent" /TR "C:\nt-seamless\nt-shm-agent.exe" /SC ONLOGON /RU dev /RP dev /IT /RL HIGHEST /F | Out-Null
schtasks /Run /TN "NTShmAgent" 2>$null | Out-Null
'
echo "Deployed nt-shm-agent.exe + nt-vsock-rdp.exe + nt-url-open.exe + nt-tsf64/32.dll on ${VM}"
