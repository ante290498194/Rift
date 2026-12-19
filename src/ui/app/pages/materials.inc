            else if (dispPage == 2) {
                bool farm_materials = g_ctx->config->farm_materials;
                static const char* mats[] = { "None", "Leather and Scrap Metal", "Magma Ore", "Dragon Scale", "Ectoplasm", "Vampire Fang", "Mystic Droplet", "Fish Tail", "Mini Tusk" };
                int mat_idx = 0;
                for (int i = 0; i < 9; ++i) if (g_ctx->config->materials_material == mats[i]) mat_idx = i;

                Glass::SectionHeader("MATERIALS");
                Glass::Divider();

                Glass::BeginPanel("FARM MATERIALS");
                if (Glass::Toggle("Enable Farm Materials", &farm_materials)) {
                    g_ctx->config->farm_materials = farm_materials;
                    g_ctx->config->save();
                }
                Glass::EndPanel();

                Glass::BeginPanel("MATERIAL");
                ImGui::SetNextItemWidth(240.0f * scale);
                if (Glass::Dropdown("Select Material", mats, 9, &mat_idx)) {
                    g_ctx->config->materials_material = mats[mat_idx];
                    g_ctx->config->save();
                }
                Glass::EndPanel();

                Glass::BeginPanel("INSTRUCTIONS");
                static const char* instr[] = {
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
                float ty = 0.0f;
                for (int i = 0; i < 3; ++i) {
                    ImVec2 cp = ImGui::GetCursorScreenPos();
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    dl->AddCircleFilled(ImVec2(cp.x + 10.0f, cp.y + ty + 8.0f), 3.0f, IM_COL32(10,132,255,255), 12);
                    ImGui::SetCursorScreenPos(ImVec2(cp.x + 24.0f, cp.y + ty));
                    ImGui::TextUnformatted(instr[i]);
                    ty += 26.0f * scale;
                }
                Glass::EndPanel();
            }
