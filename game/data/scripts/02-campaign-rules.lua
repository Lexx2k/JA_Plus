-- Difficulty values use the stock Easy, Normal and Hard order.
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
