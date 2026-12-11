# Smoke test: start the built game, play a timeline of key presses and screenshots, print the log tail, stop it.
#   tools\runtest.ps1 -BuildDir <dir> -Timeline "8:ENTER,10:shot,14:SPACE,20:shot" [-ShotPrefix out] [-Keep]
# Timeline entries are <seconds>:<what>; <what> is "shot" or a key name (ENTER, SPACE, BACK, UP, DOWN, LEFT, RIGHT,
# or a single letter/digit), sent as a 150 ms press while the game window is in front.
param(
    [Parameter(Mandatory)] [string]$BuildDir,
    [string]$Timeline = "30:shot",
    [string]$ShotPrefix = "shot",
    [int]$LogLines = 40,
    [string]$GameArgs = "",  # passed to the game, e.g. --game=<path>
    [switch]$Keep
)
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class Win {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int cmd);
    [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
}
'@
[void][Win]::SetProcessDPIAware()
$vk = @{ ENTER = 0x0D; SPACE = 0x20; BACK = 0x08; UP = 0x26; DOWN = 0x28; LEFT = 0x25; RIGHT = 0x27; ESC = 0x1B; F3 = 0x72; F9 = 0x78 }
$events = $Timeline.Split(',') | ForEach-Object { $t, $w = $_.Split(':'); [pscustomobject]@{ T = [double]$t; What = $w } } | Sort-Object T

$start = @{ FilePath = (Join-Path $BuildDir 'THUG2.exe'); WorkingDirectory = $BuildDir; PassThru = $true }
if ($GameArgs) { $start.ArgumentList = $GameArgs }
$p = Start-Process @start
$start = Get-Date
$n = 0
foreach ($e in $events) {
    while (((Get-Date) - $start).TotalSeconds -lt $e.T -and -not $p.HasExited) { Start-Sleep -Milliseconds 100 }
    if ($p.HasExited) { break }
    $p.Refresh()
    # bring the game back in front if something else took the focus
    if ($p.MainWindowHandle -ne 0 -and [Win]::GetForegroundWindow() -ne $p.MainWindowHandle) {
        if ([Win]::IsIconic($p.MainWindowHandle)) { [void][Win]::ShowWindow($p.MainWindowHandle, 9) }
        # an ALT press lets this process take the foreground
        [Win]::keybd_event(0x12, 0, 0, [UIntPtr]::Zero); [Win]::keybd_event(0x12, 0, 2, [UIntPtr]::Zero)
        [void][Win]::SetForegroundWindow($p.MainWindowHandle)
        Start-Sleep -Milliseconds 300
    }
    if ($e.What -eq 'shot') {
        $n++
        $r = New-Object Win+RECT
        if ($p.MainWindowHandle -ne 0 -and [Win]::GetWindowRect($p.MainWindowHandle, [ref]$r)) {
            $w = $r.R - $r.L; $h = $r.B - $r.T
            $bmp = New-Object System.Drawing.Bitmap $w, $h
            $g = [System.Drawing.Graphics]::FromImage($bmp)
            $g.CopyFromScreen($r.L, $r.T, 0, 0, $bmp.Size)
            # half size keeps the files small
            $small = New-Object System.Drawing.Bitmap $bmp, ([int]($w / 2)), ([int]($h / 2))
            $file = "$ShotPrefix$n.png"
            $small.Save($file); $g.Dispose(); $bmp.Dispose(); $small.Dispose()
            "{0,6:N1}s shot -> {1}" -f $e.T, $file
        }
    } else {
        $fgPid = 0
        [void][Win]::GetWindowThreadProcessId([Win]::GetForegroundWindow(), [ref]$fgPid)
        if ($fgPid -ne $p.Id) { "{0,6:N1}s key {1} skipped: game window is not in front" -f $e.T, $e.What; continue }
        $code = if ($vk.ContainsKey($e.What)) { $vk[$e.What] } else { [int][char]$e.What.ToUpper() }
        [Win]::keybd_event([byte]$code, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 150
        [Win]::keybd_event([byte]$code, 0, 2, [UIntPtr]::Zero)
        "{0,6:N1}s key {1}" -f $e.T, $e.What
    }
}
$p.Refresh()
if ($p.HasExited) {
    "process exited after {0:N1}s, code 0x{1:X8}" -f ((Get-Date) - $start).TotalSeconds, $p.ExitCode
} else {
    "still running, $([math]::Round($p.WorkingSet64/1MB)) MB"
    if (-not $Keep) {
        # ask the window to close first, so the log is flushed
        [void]$p.CloseMainWindow()
        if ($p.WaitForExit(5000)) { "closed" } else { Stop-Process -Id $p.Id -Force; "killed (did not close within 5 s)" }
    }
}
"--- log tail"
$log = Get-ChildItem (Join-Path $BuildDir 'logs') -Filter 'thug2*.log' | Sort-Object LastWriteTime | Select-Object -Last 1
"$($log.FullName)"
if ($LogLines -gt 0) { Get-Content $log.FullName -Tail $LogLines }
