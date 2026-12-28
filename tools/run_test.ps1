# Background test run of the game, on a hidden desktop of its own (hidden_run.py): nothing can appear on the user's
# screen, no sound, the real mouse and keyboard unused (wrapper/src/test.c), so the PC stays usable. The port saves
# the picture it shows every -Frames seconds in scratch\frames; a contact sheet goes to scratch\sheet.png. Prints the
# end of the run and the port's log.
# Usage: pwsh -File tools/run_test.ps1 [-Exe managcal.exe | Extension\managcal.exe | PCC2000.exe] [-Arguments ""] [-Seconds 40] [-Frames 3]
#        [-Events "10:key:esc 15:click:320,240"] [-Level 2] [-Set "display.stretch=1"] [-Grep regex] [-GameDir "game\PC Calcio 2000"]
# -Events: <s>:click:<x>,<y> | <s>:rclick:<x>,<y> | <s>:move:<x>,<y> | <s>:key:<name>[:<ms>] | <s>:down:<name> |
#          <s>:up:<name> | <s>:type:<text> | <s>:close:1   (x, y in the game's pixels)
# -Set: "section.key=value ..." written to PCC2000Revived.ini for this run only (restored afterwards).
param([string]$Exe = "managcal.exe", [string]$Arguments = "", [int]$Seconds = 40, [double]$Frames = 3,
      [string]$Events = "", [int]$Level = 2, [string]$Set = "", [string]$Grep = "", [string]$GameDir = "game\PC Calcio 2000",
      [int]$Lines = 120)
$root = Split-Path -Parent $PSScriptRoot
$game = if ([IO.Path]::IsPathRooted($GameDir)) { $GameDir } else { Join-Path $root $GameDir }
$ini = Join-Path $game "PCC2000Revived.ini"
$log = Join-Path $game ($Exe -like "*dbasecal*" ? "PCC2000Revived-database.log" : "PCC2000Revived.log")
$frameDir = Join-Path $root "scratch\frames"
foreach ($n in "managcal", "dbasecal", "pcc2000", "playvid") {
    if (Get-Process $n -ErrorAction SilentlyContinue) { "$n.exe is already running (the user may be playing): not starting"; exit 1 }
}

# The port's ddraw.dll must be there, or the game would get Windows' own and its real full-screen mode.
foreach ($folder in $game, (Join-Path $game "Extension")) {
    $dd = Join-Path $folder "ddraw.dll"
    if (-not (Test-Path $dd) -or -not (Select-String -Path $dd -Pattern "PCC2000RevivedDDraw" -Quiet)) { "the port's ddraw.dll is not in $folder : not starting"; exit 1 }
}

$saved = if (Test-Path $ini) { Get-Content $ini -Raw } else { $null }
if ($Set) {
    Add-Type -Namespace W -Name P -MemberDefinition '[DllImport("kernel32.dll")] public static extern bool WritePrivateProfileString(string s, string k, string v, string f);'
    foreach ($kv in ($Set -split " " | Where-Object { $_ })) {
        $k, $v = $kv -split "=", 2
        $sec, $key = $k -split "\.", 2
        [W.P]::WritePrivateProfileString($sec, $key, $v, $ini) | Out-Null
    }
}
$env:PCC_TEST = "1"
$env:PCC_INPUT = $Events
$env:PCC_LOG_LEVEL = $Level
$env:PCC_FRAMES = $Frames.ToString([Globalization.CultureInfo]::InvariantCulture)
$env:PCC_FRAMES_DIR = $frameDir
Remove-Item $frameDir -Recurse -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $frameDir | Out-Null
$t0 = Get-Date
$argv = @(if ($Arguments) { $Arguments -split " " })
python (Join-Path $PSScriptRoot "hidden_run.py") $Seconds $game $Exe @argv
Start-Sleep -Milliseconds 500
if ($null -ne $saved) { Set-Content -Path $ini -Value $saved -NoNewline }

Get-WinEvent -FilterHashtable @{ LogName = 'Application'; Id = 1000; StartTime = $t0 } -ErrorAction SilentlyContinue |
    Where-Object { $_.Message -match 'managcal|dbasecal|PCC2000' } | ForEach-Object { "CRASH: " + (($_.Message -split "`n")[0..6] -join " | ") }
Get-WinEvent -FilterHashtable @{ LogName = 'System'; ProviderName = 'nvlddmkm'; StartTime = $t0 } -ErrorAction SilentlyContinue |
    ForEach-Object { "DISPLAY DRIVER ERROR: " + $_.Id }
python (Join-Path $PSScriptRoot "sheet.py") $frameDir (Join-Path $root "scratch\sheet.png")

if (Test-Path $log) {
    "---- " + (Split-Path -Leaf $log)
    $text = Get-Content $log
    if ($Grep) { $text = $text | Select-String $Grep }
    $text | Select-Object -First $Lines
}
