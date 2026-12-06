// Factory copies for Restore defaults. Update these when shipping revised bundled Lua scripts.
(() => {
const scripts = Object.freeze({
  "00-shipments.lua": String.raw`-- Change day or sector and restart JAPlus. Stable IDs preserve the native shipment slots.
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
`,
  "01-quest-locations.lua": String.raw`-- Higher-numbered files can override individual rows. The game scans in row order.
-- Sector values are displayed numbers. Tactical grid values start at zero.

-- The virus starts in sector and the antidote appears at destination_grid in destination.
quest_placement { quest = "virus", row = 1, sector = 24, destination = 25, destination_grid = 1000 }
quest_placement { quest = "virus", row = 2, sector = 24, destination = 14, destination_grid = 1000 }
quest_placement { quest = "virus", row = 3, sector = 24, destination = 34, destination_grid = 1000 }
quest_placement { quest = "virus", row = 4, sector = 24, destination = 35, destination_grid = 1000 }
quest_placement { quest = "virus", row = 5, sector = 24, destination = 15, destination_grid = 1000 }
quest_placement { quest = "virus", row = 6, sector = 33, destination = 34, destination_grid = 1000 }
quest_placement { quest = "virus", row = 7, sector = 33, destination = 43, destination_grid = 1000 }
quest_placement { quest = "virus", row = 8, sector = 33, destination = 44, destination_grid = 1000 }
quest_placement { quest = "virus", row = 9, sector = 33, destination = 35, destination_grid = 1000 }
quest_placement { quest = "virus", row = 10, sector = 33, destination = 45, destination_grid = 1000 }
quest_placement { quest = "virus", row = 11, sector = 53, destination = 54, destination_grid = 1000 }
quest_placement { quest = "virus", row = 12, sector = 53, destination = 52, destination_grid = 1000 }
quest_placement { quest = "virus", row = 13, sector = 53, destination = 44, destination_grid = 1000 }
quest_placement { quest = "virus", row = 14, sector = 53, destination = 51, destination_grid = 1000 }
quest_placement { quest = "virus", row = 15, sector = 53, destination = 45, destination_grid = 1000 }
quest_placement { quest = "virus", row = 16, sector = 7, destination = 6, destination_grid = 1000 }
quest_placement { quest = "virus", row = 17, sector = 7, destination = 17, destination_grid = 1000 }
quest_placement { quest = "virus", row = 18, sector = 7, destination = 16, destination_grid = 1000 }
quest_placement { quest = "virus", row = 19, sector = 7, destination = 26, destination_grid = 1000 }
quest_placement { quest = "virus", row = 20, sector = 7, destination = 15, destination_grid = 1000 }
quest_placement { quest = "virus", row = 21, sector = 55, destination = 45, destination_grid = 1000 }
quest_placement { quest = "virus", row = 22, sector = 55, destination = 46, destination_grid = 1000 }
quest_placement { quest = "virus", row = 23, sector = 55, destination = 44, destination_grid = 1000 }
quest_placement { quest = "virus", row = 24, sector = 55, destination = 54, destination_grid = 1000 }
quest_placement { quest = "virus", row = 25, sector = 55, destination = 56, destination_grid = 1000 }

-- Brenda appears at grid, the bra at clue_grid, and the blouse at destination_grid.
quest_placement { quest = "kidnapping", row = 1, sector = 24, grid = 1480, clue_grid = 1115, destination = 25, destination_grid = 285 }
quest_placement { quest = "kidnapping", row = 2, sector = 24, grid = 1480, clue_grid = 1115, destination = 14, destination_grid = 2031 }
quest_placement { quest = "kidnapping", row = 3, sector = 24, grid = 1480, clue_grid = 1115, destination = 34, destination_grid = 2439 }
quest_placement { quest = "kidnapping", row = 4, sector = 24, grid = 1480, clue_grid = 1115, destination = 35, destination_grid = 1194 }
quest_placement { quest = "kidnapping", row = 5, sector = 24, grid = 1480, clue_grid = 1115, destination = 15, destination_grid = 2477 }
quest_placement { quest = "kidnapping", row = 6, sector = 33, grid = 917, clue_grid = 650, destination = 34, destination_grid = 2439 }
quest_placement { quest = "kidnapping", row = 7, sector = 33, grid = 917, clue_grid = 650, destination = 43, destination_grid = 1891 }
quest_placement { quest = "kidnapping", row = 8, sector = 33, grid = 917, clue_grid = 650, destination = 44, destination_grid = 1985 }
quest_placement { quest = "kidnapping", row = 9, sector = 33, grid = 917, clue_grid = 650, destination = 35, destination_grid = 1194 }
quest_placement { quest = "kidnapping", row = 10, sector = 33, grid = 917, clue_grid = 650, destination = 45, destination_grid = 2837 }
quest_placement { quest = "kidnapping", row = 11, sector = 53, grid = 1105, clue_grid = 2320, destination = 54, destination_grid = 598 }
quest_placement { quest = "kidnapping", row = 12, sector = 53, grid = 1105, clue_grid = 2320, destination = 52, destination_grid = 1823 }
quest_placement { quest = "kidnapping", row = 13, sector = 53, grid = 1105, clue_grid = 2320, destination = 44, destination_grid = 1985 }
quest_placement { quest = "kidnapping", row = 14, sector = 53, grid = 1105, clue_grid = 2320, destination = 51, destination_grid = 2454 }
quest_placement { quest = "kidnapping", row = 15, sector = 53, grid = 1105, clue_grid = 2320, destination = 45, destination_grid = 2837 }
quest_placement { quest = "kidnapping", row = 16, sector = 7, grid = 2174, clue_grid = 1704, destination = 6, destination_grid = 1162 }
quest_placement { quest = "kidnapping", row = 17, sector = 7, grid = 2174, clue_grid = 1704, destination = 17, destination_grid = 491 }
quest_placement { quest = "kidnapping", row = 18, sector = 7, grid = 2174, clue_grid = 1704, destination = 16, destination_grid = 1215 }
quest_placement { quest = "kidnapping", row = 19, sector = 7, grid = 2174, clue_grid = 1704, destination = 26, destination_grid = 1863 }
quest_placement { quest = "kidnapping", row = 20, sector = 7, grid = 2174, clue_grid = 1704, destination = 15, destination_grid = 2477 }
quest_placement { quest = "kidnapping", row = 21, sector = 55, grid = 2092, clue_grid = 567, destination = 45, destination_grid = 2837 }
quest_placement { quest = "kidnapping", row = 22, sector = 55, grid = 2092, clue_grid = 567, destination = 46, destination_grid = 1966 }
quest_placement { quest = "kidnapping", row = 23, sector = 55, grid = 2092, clue_grid = 567, destination = 44, destination_grid = 1985 }
quest_placement { quest = "kidnapping", row = 24, sector = 55, grid = 2092, clue_grid = 567, destination = 54, destination_grid = 598 }
quest_placement { quest = "kidnapping", row = 25, sector = 55, grid = 2092, clue_grid = 567, destination = 56, destination_grid = 581 }

-- The first sector still in enemy hands receives the headstone.
quest_placement { quest = "headstone", row = 1, sector = 23, grid = 1104 }
quest_placement { quest = "headstone", row = 2, sector = 13, grid = 2122 }
quest_placement { quest = "headstone", row = 3, sector = 21, grid = 2345 }
quest_placement { quest = "headstone", row = 4, sector = 22, grid = 1501 }
`,
  "02-campaign-rules.lua": String.raw`-- Difficulty values use the stock Easy, Normal and Hard order.
campaign_thresholds { virus_sectors = 30, extreme_heat_chance = 10 }
water_sectors { 29, 30, 39, 49, 50 }

campaign_rule { id = "home_attack_grace", easy = 6, normal = 4, hard = 2 }
campaign_rule { id = "purifier_bonus_deadline", easy = 3, normal = 2, hard = 1 }
campaign_rule { id = "lab_bonus_deadline", easy = 12, normal = 10, hard = 8 }
campaign_rule { id = "second_poison_chance", easy = 20, normal = 50, hard = 80 }
campaign_rule { id = "poison_penalty", easy = 30, normal = 50, hard = 70 }
campaign_rule { id = "price_streak_days", easy = 4, normal = 3, hard = 2 }
campaign_rule { id = "burial_worker_loss", easy = 10, normal = 15, hard = 20 }
campaign_rule { id = "headstone_worker_loss", easy = 20, normal = 25, hard = 30 }
campaign_rule { id = "brenda_search_deadline", easy = 10, normal = 8, hard = 6 }
campaign_rule { id = "virus_tree_days", easy = 4, normal = 3, hard = 2 }

-- These gates still require their original ownership and quest-progress conditions.
quest_timing { id = "purifier", earliest_day = 1, min_sectors = 1 }
quest_timing { id = "water_illness", earliest_day = 2, min_sectors = 1 }
quest_timing { id = "second_poisoning", earliest_day = 3, min_sectors = 1 }
quest_timing { id = "burial_ground", earliest_day = 12, min_sectors = 24 }
quest_timing { id = "lab", earliest_day = 1, min_sectors = 7 }
`,
  "03-native-scenes.lua": String.raw`-- Native scenes still use the original player and their original eligibility checks.
-- Set enabled = false to skip a scene. Restore defaults recovers this file.
scene { id = "publisher", enabled = true }
scene { id = "title_one", enabled = true }
scene { id = "title_two", enabled = true }
-- The island, Jack and Brenda meeting, and Santino receiving the report share this track.
scene { id = "metavira_prologue", enabled = true }
scene { id = "victory", enabled = true }
scene { id = "dismissal", enabled = true }
scene { id = "defeat", enabled = true }
-- This skips Santino speaking. His demolition still runs.
scene { id = "santino_speech", enabled = true }

-- These three switches affect the campaign as well as the dialogue.
-- Turning them off suppresses the guide offers, the price storyline, or the AI attack warning and priority.
scene { id = "native_guide_offer", enabled = true }
scene { id = "dynamic_labs", enabled = true }
scene { id = "plant_counterattack_warning", enabled = true }

-- On Hard, the purifier is placed in one of these sectors, chosen at random.
-- Easy and Normal use the first visited sector outside home.
purifier_sectors { 49, 50, 59 }

-- Either the harvested or controlled tree threshold unlocks each Dynamic Labs scene.
scene_rule { id = "dynamic_negotiation_harvest", value = 17 }
scene_rule { id = "dynamic_negotiation_controlled", value = 33 }
scene_rule { id = "dynamic_exclusive_harvest", value = 21 }
scene_rule { id = "dynamic_exclusive_controlled", value = 41 }
-- The initial cut follows after a random delay of one to this many mornings.
scene_rule { id = "dynamic_exclusive_delay_max", value = 3 }

-- Minimum enemy garrison in any of sectors 44, 53 or 55 for the warning about Sector 54.
scene_rule { id = "plant_warning_garrison", value = 7 }
-- The roster must have fewer mercs than this limit.
scene_rule { id = "guide_team_limit", value = 8 }
-- Jack warns one bad day before dismissal. The days must be consecutive.
scene_rule { id = "dismissal_bad_days", value = 5 }
scene_rule { id = "bankruptcy_below_cash", value = 0 }
-- Wall-probe clues for the first three shipments. Zero disables these clues.
scene_rule { id = "shipment_clue_days", value = 5 }

scene_rule { id = "research_days_without_journal", value = 3 }
scene_rule { id = "research_days_with_journal", value = 1 }
scene_rule { id = "purifier_reward", value = 1000 }
scene_rule { id = "lab_reward", value = 5000 }
scene_rule { id = "brenda_rescue_reward", value = 15000 }
-- Tactical timer steps before Santino can interrupt. The other battle conditions still apply.
scene_rule { id = "santino_interrupt_wait", value = 20 }

-- Optional cue substitutions. Cue IDs are zero-based. Remove the comment markers to enable.
-- replace_cue { speaker = "cinematic", from = 77, to = 78 }
-- replace_cue { speaker = "wall", from = 110, to = 111 }
`
});
if (typeof module !== 'undefined') module.exports = scripts;
else window.JASCRIPTDEFAULTS = scripts;
})();
