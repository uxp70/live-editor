# Starts the Live Editor relay in the background, then shows the relay panel.
#
# No terminal stays open: the panel in the browser is the control surface, and
# its "Stop the relay" button shuts the relay down. Started by
# "Start Relay (Windows).bat"; this file is not meant to be run by hand.

$ErrorActionPreference = 'Stop'
$dir = Split-Path -Parent $MyInvocation.MyCommand.Path
$port = 3004
$health = "http://127.0.0.1:$port/api/health"
$panel = "http://127.0.0.1:$port/"

function Show-Notice([string]$message) {
    Add-Type -AssemblyName System.Windows.Forms
    [System.Windows.Forms.MessageBox]::Show($message, 'Live Editor relay', 'OK', 'Information') | Out-Null
}

function Test-Relay {
    try {
        Invoke-WebRequest -UseBasicParsing -TimeoutSec 1 $health | Out-Null
        return $true
    } catch {
        return $false
    }
}

$node = Get-Command node -ErrorAction SilentlyContinue
if (-not $node) {
    Start-Process 'https://nodejs.org/en/download'
    Show-Notice ("Node.js is not installed yet.`n`nA download page just opened: install the LTS version and then double-click Start Relay again.`n`nOnly the host needs Node.js.")
    exit 1
}

# A relay that is already running is not started twice; just show its panel.
if (Test-Relay) {
    Start-Process $panel
    exit 0
}

$log = Join-Path $dir 'live-editor-relay.log'
$errLog = Join-Path $dir 'live-editor-relay-error.log'
Start-Process -FilePath $node.Source `
    -ArgumentList 'live-editor-relay.js' `
    -WorkingDirectory $dir `
    -WindowStyle Hidden `
    -RedirectStandardOutput $log `
    -RedirectStandardError $errLog | Out-Null

for ($attempt = 0; $attempt -lt 40; $attempt++) {
    Start-Sleep -Milliseconds 250
    if (Test-Relay) { exit 0 }
}

$detail = ''
foreach ($file in @($errLog, $log)) {
    if (-not $detail -and (Test-Path $file)) {
        $text = Get-Content -Path $file -Raw -ErrorAction SilentlyContinue
        if ($text) { $detail = $text.Trim() }
    }
}
if (-not $detail) {
    $detail = 'The relay stopped before it finished starting.'
}
Show-Notice ("The relay did not start.`n`n" + $detail + "`n`nIf a relay is already running, open $panel in your browser.")
exit 1
