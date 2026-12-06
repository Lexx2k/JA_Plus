# The game's delays last their nominal time (host part: HookGameDelay in host-delay.c, which
# describes it; docs\game-delays.md). loc_67250(eax = ms) counted ms x [loc_933C8] passes of a busy
# loop calibrated once at start, when the host's timer checkpoints are cheap; on the tactical map
# every delay lasted several times longer. The hook takes the place of the loop's body and waits by
# the clock instead (on the virtual clock: the loop's own count of checkpoints).
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$ErrorActionPreference = 'Stop'
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")

$body = @"
loc_67250:
push ebx
push ecx
push edx
push esi
push edi
push ebp
mov ebp, esp
sub esp, 0xc
mov [ebp-0xc], eax
mov eax, [ebp-0xc]
imul eax, [loc_933C8]
mov [ebp-0x4], eax
mov dword [ebp-0x8], 0x0
loc_67275:
mov eax, [ebp-0x8]
cmp eax, [ebp-0x4]
ACTION_CONDITIONAL_JUMP_FORWARD
jl loc_67287
ACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD
jmp loc_67289
loc_6727F:
mov eax, [ebp-0x8]
inc dword [ebp-0x8]
ACTION_UNCONDITIONAL_SHORT_JUMP_BACKWARD
jmp loc_67275
loc_67287:
ACTION_UNCONDITIONAL_SHORT_JUMP_BACKWARD
jmp loc_6727F
loc_67289:
mov esp, ebp
pop ebp
pop edi
pop esi
pop edx
pop ecx
pop ebx
"@.Replace("`r`n", "`n") + "`nret `n"   # the listing's "ret " ends with a space
if ([regex]::Matches($source, [regex]::Escape($body)).Count -ne 1) { throw 'Delay patch expected one match for the body of loc_67250' }
$source = $source.Replace($body, "loc_67250:`nHOST_HOOK HookGameDelay`nret`n")

[IO.File]::WriteAllText($Path, "extern _HookGameDelay`n`n" + $source, [Text.Encoding]::ASCII)
