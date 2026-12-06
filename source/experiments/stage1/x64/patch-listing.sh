#!/bin/bash
# Stage 1: patches applied to the generated x64 listing (run by gen.sh inside build/).
# Each patch is one inserted line "HOST_HOOK <C function>" after a label; the logic is in C (host64.c).
insert_hook() {   # insert_hook <label> <C function>
    [ "$(grep -c "^$1:\$" seg01.inc)" = 1 ] || { echo "Hook anchor $1 missing or not unique"; exit 1; }
    sed -i "s/^$1:\$/$1:\nHOST_HOOK $2/" seg01.inc
}
# 1. Port of src\patches\patch-map-drops.ps1.
insert_hook loc_3ABAC HostHook_map_enemy_drops
# 2. Demonstration hook that runs before the main menu: counts the title timer callbacks.
insert_hook loc_5BC4C HostHook_title_tick
cat >> ja.asm <<'EOT'
global guest_current_sector
guest_current_sector equ loc_22A039
global guest_sector_quest_items
guest_sector_quest_items equ loc_222C12
EOT
