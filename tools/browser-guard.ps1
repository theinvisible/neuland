# Started by tools/web-shot.mjs next to the browser: ends the browser with everything it has started as soon as it needs
# more memory than -LimitMB, or when the script that started it is gone, however that ended.
param([int]$Browser, [int]$Owner, [int]$LimitMB, [string]$Report)
$family = [System.Collections.Generic.HashSet[int]]::new()
[void]$family.Add($Browser)
$most = 0
do {
    $over = $false
    $all = Get-CimInstance Win32_Process -Property ProcessId, ParentProcessId, PrivatePageCount
    do { # children keep the number of their parent after its end
        $found = $false
        foreach ($p in $all) { if ($family.Contains([int]$p.ParentProcessId) -and $family.Add([int]$p.ProcessId)) { $found = $true } }
    } while ($found)
    $mine = @($all | Where-Object { $family.Contains([int]$_.ProcessId) })
    $now = [int](($mine | Measure-Object PrivatePageCount -Sum).Sum / 1MB)
    if ($now -gt $most) { $most = $now; Set-Content $Report "$most" }
    if ($now -gt $LimitMB) { $over = $true; Set-Content $Report "$now over the limit" }
    if ($mine.Count -eq 0) { exit }
    if (-not $over) { Start-Sleep -Milliseconds 700 }
} while (-not $over -and (Get-Process -Id $Owner -ErrorAction Ignore))
foreach ($id in $family) { Stop-Process -Id $id -Force -Confirm:$false -ErrorAction Ignore }
