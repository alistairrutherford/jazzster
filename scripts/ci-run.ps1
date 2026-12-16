# Runs a program for a CI step, prints its output, and if it fails, also writes the last lines of that output as a
# GitHub Actions error annotation. Annotations are public, so a failure can be diagnosed without access to the logs.
#
#   pwsh scripts/ci-run.ps1 -Title "Render check" -Exe path/to/tool.exe -ArgumentList "arg1 arg2"

param(
    [Parameter(Mandatory)] [string] $Title,
    [Parameter(Mandatory)] [string] $Exe,
    [string] $ArgumentList = "",
    [int] $TailLines = 40
)

function Write-Annotation([string] $text) {
    $escaped = $text.Replace('%', '%25').Replace("`r", '%0D').Replace("`n", '%0A')
    Write-Output "::error title=$Title::$escaped"
}

if (-not (Test-Path -LiteralPath $Exe)) {
    $found = Get-ChildItem -Path (Split-Path -Parent $Exe) -ErrorAction SilentlyContinue | ForEach-Object Name
    Write-Annotation "Not found: $Exe`nThat folder holds: $($found -join ', ')"
    exit 1
}

$log = New-TemporaryFile
$err = New-TemporaryFile
# Start-Process waits for GUI-subsystem programs too (pluginval), and keeps stdout and stderr in files.
$startArgs = @{ FilePath = $Exe; Wait = $true; PassThru = $true; NoNewWindow = $true
                RedirectStandardOutput = $log.FullName; RedirectStandardError = $err.FullName }
if ($ArgumentList) { $startArgs.ArgumentList = $ArgumentList }
$process = Start-Process @startArgs
$code = $process.ExitCode

$output = @(Get-Content -LiteralPath $log.FullName) + @(Get-Content -LiteralPath $err.FullName)
$output | ForEach-Object { Write-Output $_ }

if ($code -ne 0) {
    # Leave out the tool's own annotation lines, which GitHub has already read.
    $tail = $output | Where-Object { $_ -notmatch '^::' } | Select-Object -Last $TailLines
    Write-Annotation ("Exit code $code. Last lines of output:`n" + ($tail -join "`n"))
    exit 1
}
exit 0
