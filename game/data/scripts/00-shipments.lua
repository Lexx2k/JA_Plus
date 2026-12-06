-- Change day or sector and restart JAPlus. Stable IDs preserve the native shipment slots.
-- The commented crate lists come from the original CD. The inline notes show where JAPlus differs.
-- With the lists commented out, JAPlus uses the CD records with any sector map overrides applied.
-- Removing the two long-comment markers around a list replaces those contents with the Lua values.

shipment {
    id = "sector_36_resupply",
    day = 9, sector = 36,
    --[[
    crates = {
        { grid = 108, crate = 158, item = 28, units = 2, condition = 100 }, -- Grenade
        { grid = 163, crate = 162, item = 4, units = 1, condition = 80 }, -- .357 Magnum
        { grid = 218, crate = 166, item = 4, units = 1, condition = 97 }, -- .357 Magnum
        { grid = 220, crate = 168, item = 8, units = 1, condition = 81 }, -- .12g Shotgun
        { grid = 221, crate = 160, item = 57, units = 2, condition = 100 }, -- .357 Ammo
        { grid = 277, crate = 162, item = 59, units = 1, condition = 100 }, -- .12g Ammo
        { grid = 332, crate = 164, item = 86, units = 1, condition = 86 }, -- Oil Can
        { grid = 160, crate = 168, item = 17, units = 99, condition = 86 }, -- Mine
        { grid = 445, crate = 170, item = 17, units = 99, condition = 83 }, -- Mine
    },
    ]]
}

shipment {
    id = "sector_18_resupply",
    day = 17, sector = 18,
    --[[
    crates = {
        { grid = 933, crate = 166, item = 8, units = 1, condition = 82 }, -- .12g Shotgun
        { grid = 986, crate = 168, item = 8, units = 1, condition = 80 }, -- .12g Shotgun
        { grid = 987, crate = 158, item = 9, units = 1, condition = 91 }, -- .12g Rifle
        { grid = 1044, crate = 164, item = 59, units = 5, condition = 100 }, -- .12g Ammo
        { grid = 1099, crate = 160, item = 57, units = 3, condition = 100 }, -- .357 Ammo
        { grid = 1100, crate = 158, item = 4, units = 1, condition = 90 }, -- .357 Magnum
        { grid = 1102, crate = 162, item = 59, units = 3, condition = 100 }, -- .12g Ammo
        { grid = 1155, crate = 162, item = 10, units = 1, condition = 97 }, -- M14 Rifle
        { grid = 1159, crate = 168, item = 60, units = 3, condition = 100 }, -- M14 Ammo
        { grid = 1212, crate = 170, item = 54, units = 3, condition = 100 }, -- .38 Ammo
    },
    ]]
}

shipment {
    id = "sector_43_resupply",
    day = 26, sector = 43,
    --[[
    crates = {
        { grid = 2214, crate = 168, item = 28, units = 4, condition = 100 }, -- Grenade
        { grid = 2216, crate = 170, item = 26, units = 3, condition = 91 }, -- Mustard Gas. JAPlus increases the stack to 4.
        { grid = 2269, crate = 164, item = 64, units = 2, condition = 84 }, -- Detonator
        { grid = 2324, crate = 162, item = 33, units = 1, condition = 80 }, -- Plastic Explosive
        { grid = 2329, crate = 166, item = 24, units = 5, condition = 82 }, -- Stun Grenade. JAPlus supplies a Grenade Launcher (item 140, units 1, condition 83).
        { grid = 2379, crate = 166, item = 61, units = 5, condition = 100 }, -- M16 Ammo
        { grid = 2383, crate = 158, item = 11, units = 1, condition = 83 }, -- M16 Rifle
        { grid = 2385, crate = 170, item = 28, units = 2, condition = 100 }, -- Grenade
        { grid = 2437, crate = 168, item = 34, units = 1, condition = 80 }, -- Explosives
        { grid = 2439, crate = 160, item = 34, units = 1, condition = 80 }, -- Explosives
    },
    ]]
}

shipment {
    id = "sector_4_resupply",
    day = 31, sector = 4,
    --[[
    crates = {
        { grid = 860, crate = 170, item = 28, units = 1, condition = 252 }, -- Grenade
        { grid = 862, crate = 162, item = 28, units = 1, condition = 251 }, -- Grenade
        { grid = 914, crate = 160, item = 28, units = 1, condition = 152 }, -- Grenade
        { grid = 916, crate = 158, item = 22, units = 3, condition = 251 }, -- Tear Gas
        { grid = 917, crate = 158, item = 28, units = 1, condition = 151 }, -- Grenade. JAPlus supplies a Mortar Shell (item 143).
        { grid = 972, crate = 164, item = 28, units = 1, condition = 250 }, -- Grenade
        { grid = 973, crate = 168, item = 28, units = 1, condition = 150 }, -- Grenade
        { grid = 1029, crate = 162, item = 28, units = 1, condition = 250 }, -- Grenade
    },
    ]]
}
