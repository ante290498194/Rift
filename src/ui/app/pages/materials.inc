            else if (dispPage == 2) {
                bool farm_materials = g_ctx->config->farm_materials;
                static const char* mats[] = { "None", "Leather and Scrap Metal", "Magma Ore", "Dragon Scale", "Ectoplasm", "Vampire Fang", "Mystic Droplet", "Fish Tail", "Mini Tusk" };
                int mat_idx = 0;
                for (int i = 0; i < 9; ++i) if (g_ctx->config->materials_material == mats[i]) mat_idx = i;

                Glass::PageHeader(Glass::Icon::Gem, 0, "Materials",
                                  "Farm materials while you grind");

                Glass::BeginPanel("FARM MATERIALS");
                if (Glass::RowToggle(Glass::Icon::Box, 0,
                                     "Enable Farm Materials", &farm_materials)) {
                    g_ctx->config->farm_materials = farm_materials;
                    g_ctx->config->save();
                }
                if (Glass::Dropdown("Select Material", mats, 9, &mat_idx, 280.0f * scale)) {
                    g_ctx->config->materials_material = mats[mat_idx];
                    g_ctx->config->save();
                }
                Glass::EndPanel();

                Glass::BeginPanel("INSTRUCTIONS");
                const char* instr[3] = {
                    "- No material selected",
                    "- Pick one in the material panel",
                    "",
                };
                if (mat_idx == 1) {
                    instr[0] = "- Eat a logia/elemental fruit";
                    instr[1] = "- Go to Jungle Pirates in turtle island (sea 3)";
                } else if (mat_idx == 2) {
                    instr[0] = "- Eat a logia/elemental fruit";
                    instr[1] = "- Go to the lava pirates in hot and cold (sea 2)";
                } else if (mat_idx == 3) {
                    instr[0] = "- Eat a Logia/Elemental fruit";
                    instr[1] = "- Go to Dragon Crew Warriors in Hydra Island";
                } else if (mat_idx == 4) {
                    instr[0] = "- Eat a logia/elemental fruit";
                    instr[1] = "- Go to Ship Steward npcs in Haunted Ship (sea 2)";
                } else if (mat_idx == 5) {
                    instr[0] = "- Eat a logia/elemental fruit.";
                    instr[1] = "- Go to Vampire Npcs in graveyard (Sea 2)";
                } else if (mat_idx == 6) {
                    instr[0] = "- Eat a logia/elemental fruit.";
                    instr[1] = "- Go to Sea Soldier Npcs in Skull (Sea 2)";
                } else if (mat_idx == 7) {
                    instr[0] = "- Eat a logia/elemental or blade fruit.";
                    instr[1] = "- Go to Fishman Commando Npcs in Underwater (Sea 1)";
                } else if (mat_idx == 8) {
                    instr[0] = "- Eat a logia fruit";
                    instr[1] = "- Go to Mythological Pirate NPCs in Floating Islands (sea 3)";
                    instr[2] = "- (WARNING) This NPCs use armor haki so you can die and the macro will stop";
                }
                Glass::BulletList(instr, 3, Glass::Icon::CheckCircle, 0);
                Glass::EndPanel();
            }
