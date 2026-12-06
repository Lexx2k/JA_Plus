# Gives the game room for items beyond the original 136 (numbers 136 to 255), including new
# guns and blades. Apply after patch-recipes.ps1 and patch-roster.ps1.
#
# What this changes (see docs\engine-expansion-survey.md, section "Items"):
#  - the item table (136 x 12 bytes at loc_94DFA), the weapon table (6 bytes per item at
#    loc_94C31) and the stock list (136 bytes at loc_93DD4) move to 256-entry arrays defined in
#    host-mods.c (guest_items, guest_weapons, guest_stock). The stock loops run to 256; the two
#    file reads/writes of the stock list stay at 136 bytes, so save games keep their format and
#    the stock of added items is not saved (their counts are cleared on load, their list
#    entries are left out on save).
#  - guest_like[256] names, for an added item, the original item it behaves like. It is the
#    identity for 0..135. host-mods.c fills it from ja-tables.json and makes it agree with the
#    weapon class of the added item (class 1-3: an original gun 1..14, class 4: blade 15 or 16,
#    class 0: never 1..16), so the id tests below are driven by the weapon record.
#  - the hard-coded id tests for guns (1..14), weapons (up to 16) and blades (15, 16) compare
#    guest_like[id] instead of the id (ITEMCMP); so do the armour, slot, pocket and enemy
#    ammunition ranges. Tables indexed by the raw id (loc_92F00, loc_92F21, loc_94DDC and the
#    armour word tables) are read at guest_like[id] (ITEMLIKE, ITEMTAB), and the "use item"
#    switches look at guest_like[id] (ITEMLIKEB).
#  - the 15-byte item names of the A.I.M. equipment screen (loc_96AEF, 136 entries) move to
#    guest_item_names; host-mods.c takes the names of added items from INVQUOTE.EDT.
#  - four places that sign-extended a hand item number now zero-extend it, so 128..255 work.
# The individual replacements are in patch-items.json (text snippets, each must match once);
# work\gen.js is the helper that produced that file.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$ErrorActionPreference = 'Stop'
$Path = (Resolve-Path -LiteralPath $Path).Path
$source = "`n" + [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
if ($source.Contains('_guest_items')) { throw 'Item patch: already applied.' }

foreach ($entry in (Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'patch-items.json') | ConvertFrom-Json)) {
    $needle = $entry.needle.Replace("`r`n", "`n")
    $first = $source.IndexOf($needle, [StringComparison]::Ordinal)
    if ($first -lt 0 -or $source.IndexOf($needle, $first + 1, [StringComparison]::Ordinal) -ge 0) {
        throw "Item patch: '$($entry.what)' must match exactly once."
    }
    $source = $source.Remove($first, $needle.Length).Insert($first, $entry.replacement.Replace("`r`n", "`n"))
}

# Labels inside the old tables become offsets into the new arrays.
$script:moved = 0
$source = [regex]::Replace($source, 'loc_(94DF[89A-F]|94E0[0-5])\b', {
    param($m)
    $script:moved++
    $offset = [Convert]::ToInt32($m.Groups[1].Value, 16) - 0x94DFA
    if ($offset -lt 0) { return ('_guest_items-0x{0:x}' -f (-$offset)) }
    return ('_guest_items+0x{0:x}' -f $offset)
})
if ($script:moved -ne 113) { throw "Item patch: expected 113 item table references, found $($script:moved)." }
$script:moved = 0
$source = [regex]::Replace($source, 'loc_94C3([1-6])\b', {
    param($m)
    $script:moved++
    return ('_guest_weapons+0x{0:x}' -f ([int]$m.Groups[1].Value - 1))
})
if ($script:moved -ne 17) { throw "Item patch: expected 17 weapon table references, found $($script:moved)." }
$found = ([regex]::Matches($source, 'loc_93DD4\b')).Count
if ($found -ne 26) { throw "Item patch: expected 26 stock list references, found $found." }
$source = [regex]::Replace($source, 'loc_93DD4\b', '_guest_stock')
$found = ([regex]::Matches($source, 'loc_96AEF\b')).Count
if ($found -ne 1) { throw "Item patch: expected 1 item name table reference, found $found." }
$source = [regex]::Replace($source, 'loc_96AEF\b', '_guest_item_names')

$head = @"
extern _guest_items
extern _guest_weapons
extern _guest_stock
extern _guest_like
extern _guest_item_names
; ITEMLIKE reg32: item number (0..255, zero-extended) -> the original item it behaves like.
%macro ITEMLIKE 1
movzx %1, byte [%1+_guest_like]
%endmacro
; ITEMLIKEB reg8, scratch32: the same for a byte register; scratch32 must not contain reg8.
%macro ITEMLIKEB 2
push %2
movzx %2, %1
mov %1, [%2+_guest_like]
pop %2
%endmacro
; ITEMCMP reg32, value: "cmp reg32, value" that compares guest_like[reg32] when reg32 is an
; added item number (136..255). The register keeps its value.
%macro ITEMCMP 2
cmp %1, 0x88
jb %%plain
cmp %1, 0xff
ja %%plain
push %1
movzx %1, byte [%1+_guest_like]
cmp %1, %2
pop %1
jmp %%done
%%plain:
cmp %1, %2
%%done:
%endmacro
; ITEMTAB op, dst, index32, operand: "op dst, operand" with index32 replaced by
; guest_like[index32] for the read; index32 keeps its value unless it is dst.
%macro ITEMTAB 4
%ifidni %2,%3
movzx %3, byte [%3+_guest_like]
%1 %2, %4
%else
push %3
movzx %3, byte [%3+_guest_like]
%1 %2, %4
pop %3
%endif
%endmacro

"@
[IO.File]::WriteAllText($Path, $head.Replace("`r`n", "`n") + $source.Substring(1), [Text.Encoding]::ASCII)
