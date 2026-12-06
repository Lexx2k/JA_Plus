# Map overrides: the Redhawk's roster ammunition. After the two roster loads of an encounter's
# enemies (loc_2EC89 loads with roster flag 2, loc_2ED23 with flag 1) the hooks of host-maps.c note
# the ammunition the roster gave the soldier in esi (HostMapCaptureRosterAmmoImpl), so that the map
# override's drops can replace or keep it.
$Assembly = Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'
$source = [IO.File]::ReadAllText($Assembly).Replace("`r`n", "`n")
foreach ($site in @(@('loc_2EC89:', 'HookMapRosterAmmo2'), @('loc_2ED23:', 'HookMapRosterAmmo1'))) {
    $before = $site[0] + "`nACTION_CALL`ncall loc_758AD`n"
    if ([regex]::Matches($source, [regex]::Escape($before)).Count -ne 1) { throw "Roster load was not found at $($site[0])" }
    $source = $source.Replace($before, $before + "HOST_HOOK $($site[1])`n")
}
[IO.File]::WriteAllText($Assembly, "extern _HookMapRosterAmmo2`nextern _HookMapRosterAmmo1`n" + $source, [Text.Encoding]::ASCII)