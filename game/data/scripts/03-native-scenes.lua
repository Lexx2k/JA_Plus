-- Native scenes still use the original player and their original eligibility checks.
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
