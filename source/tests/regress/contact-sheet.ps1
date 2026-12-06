param([string]$Dir, [switch]$Window)   # -Window: the composed-window captures (N+500)
Add-Type -AssemblyName System.Drawing
$files = Get-ChildItem -LiteralPath $Dir -Filter 'frame-*.bmp' | Where-Object { ([int]($_.BaseName -replace '\D', '') -ge 500) -eq [bool]$Window } | Sort-Object { [int]($_.BaseName -replace '\D', '') }
$cols = 4; $rows = [math]::Ceiling($files.Count / $cols)
$sheet = New-Object Drawing.Bitmap ($cols * 320), ($rows * 200)
$g = [Drawing.Graphics]::FromImage($sheet)
for ($i = 0; $i -lt $files.Count; $i++) {
    $b = [Drawing.Bitmap]::FromFile($files[$i].FullName)
    $g.DrawImage($b, ($i % $cols) * 320, [math]::Floor($i / $cols) * 200, 320, 200)
    $g.DrawString($files[$i].BaseName, (New-Object Drawing.Font 'Arial', 9), [Drawing.Brushes]::Yellow, ($i % $cols) * 320 + 2, [math]::Floor($i / $cols) * 200 + 2)
    $b.Dispose()
}
$g.Dispose(); $sheet.Save((Join-Path $Dir 'sheet.png')); $sheet.Dispose()
Join-Path $Dir 'sheet.png'
