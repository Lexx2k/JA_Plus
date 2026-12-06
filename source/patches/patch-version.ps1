# V uses the same build string as the host window. Keep the original text
# data for the other native users of the release information.
$file = 'seg01.inc'
$code = (Get-Content -Raw -LiteralPath $file).Replace("`r", "")
foreach ($label in 'loc_90334', 'loc_903F4', 'loc_90E04') {
    $from = "mov eax, $label`nACTION_CALL`ncall loc_27D24`n"
    if ([regex]::Matches($code, [regex]::Escape($from)).Count -ne 1) {
        throw "Version popup anchor missing or ambiguous: $label"
    }
    $code = $code.Replace($from, "HOST_HOOK HookVersionNotice`nACTION_CALL`ncall loc_27D24`n")
}
Set-Content -LiteralPath $file -Encoding ascii -Value ("extern _HookVersionNotice`n" + $code)
