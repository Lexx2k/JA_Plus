# Lets the game draw item pictures beyond its own 118 (see host-mods-pictures.c).
#
# For picture numbers 118 and up, the pointer, width and x offset come from host arrays instead
# of the picture file's table and the fixed "number decides the width" rule; the map view uses
# the small icon of an original picture named per added picture.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")

function Swap([string]$what, [string]$needle, [string]$replacement, [int]$times = 1) {
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne $times) { throw "Pictures patch: '$what' expected $times match(es), found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

# Drawing routine loc_46750: width and x offset.
Swap 'draw: size' "mov al, [esp]`ncmp eax, 0x14`n" "mov al, [esp]`ncmp eax, 0x76`njb pics_draw_original`nmovzx ebx, byte [eax+_guest_pic_xoff]`nmovzx eax, byte [eax+_guest_pic_width]`njmp loc_4678D`npics_draw_original:`ncmp eax, 0x14`n"
# Size helper loc_46AE4 (writes width to [edx], x offset to [ebx]).
Swap 'size helper' "loc_46AE4:`nand eax, 0xff`ncmp eax, 0x14`n" "loc_46AE4:`nand eax, 0xff`ncmp eax, 0x76`njb pics_size_original`npush ecx`nmovzx ecx, byte [eax+_guest_pic_width]`nmov [edx], ecx`nmovzx ecx, byte [eax+_guest_pic_xoff]`nmov [ebx], ecx`npop ecx`nret `npics_size_original:`ncmp eax, 0x14`n"
# Pointer lookups.
Swap 'pointer (eax)' "mov edx, [eax*4+loc_1163CC]`n" "PICPTR eax`n"
Swap 'pointer (ecx)' "mov edx, [ecx*4+loc_1163CC]`n" "PICPTR ecx`n"
Swap 'pointer (edx)' "mov edx, [edx*4+loc_1163CC]`n" "PICPTR edx`n"
# Map icons: an added picture's own icon program (item-icons.bin), else the borrowed original icon.
Swap 'map icon' "mov edx, [eax*4+loc_A6C48]`n" "PICICON`n" 2

$head = @"
extern _guest_pic_ptr
extern _guest_pic_width
extern _guest_pic_xoff
extern _guest_pic_icon
extern _guest_pic_icon_ptr
%macro PICICON 0
cmp eax, 0x76
jb %%original
mov edx, [eax*4+_guest_pic_icon_ptr]
test edx, edx
jnz %%done
movzx eax, byte [eax+_guest_pic_icon]
%%original:
mov edx, [eax*4+loc_A6C48]
%%done:
%endmacro
%macro PICPTR 1
cmp %1, 0x76
jb %%original
mov edx, [%1*4+_guest_pic_ptr]
jmp %%done
%%original:
mov edx, [%1*4+loc_1163CC]
%%done:
%endmacro

"@
[IO.File]::WriteAllText($Path, $head.Replace("`r`n", "`n") + $source, [Text.Encoding]::ASCII)
