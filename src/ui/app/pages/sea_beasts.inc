            else if (dispPage == 3) {
                bool sea_beasts = g_ctx->config->sea_beasts;
                static const char* boats[] = { "Lantern", "Sleigh" };
                static bool boat_sel[2] = { false, false };
                static bool boats_inited = false;
                if (!boats_inited) {
                    boats_inited = true;
                    boat_sel[0] = g_ctx->config->owned_lantern;
                    boat_sel[1] = g_ctx->config->owned_sleigh;
                }

                Glass::SectionHeader("SEA BEASTS");
                Glass::Divider();

                Glass::BeginPanel("SEA BEASTS");
                if (Glass::Toggle("Enable Sea Beasts", &sea_beasts)) {
                    g_ctx->config->sea_beasts = sea_beasts;
                    g_ctx->config->save();
                }
                Glass::EndPanel();

                Glass::BeginPanel("OWNED BOATS");
                ImGui::TextUnformatted("Select ALL boats that you own.");
                ImGui::Dummy(ImVec2(0, 8.0f * scale));
                for (int i = 0; i < 2; ++i) {
                    if (i > 0) { ImGui::SameLine(0, 12.0f * scale); }
                    ImGui::PushID(i);
                    if (Glass::Chip(boats[i], boat_sel[i])) { boat_sel[i] = !boat_sel[i]; }
                    ImGui::PopID();
                }
                g_ctx->config->owned_lantern = boat_sel[0];
                g_ctx->config->owned_sleigh = boat_sel[1];
                g_ctx->config->save();
                Glass::EndPanel();

                Glass::BeginPanel("INSTRUCTIONS");
                static const char* info[] = {
                    "- Get full awk magma and shark race",
                    "- Go to tiki island.",
                    "- Use an accessory that does not give movement speed",
                    "- TERROR JAW will always be the BEST option",
                };
                float ty = 0.0f;
                for (int i = 0; i < 4; ++i) {
                    ImVec2 cp = ImGui::GetCursorScreenPos();
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    dl->AddCircleFilled(ImVec2(cp.x + 10.0f, cp.y + ty + 8.0f), 3.0f, IM_COL32(10,132,255,255), 12);
                    ImGui::SetCursorScreenPos(ImVec2(cp.x + 24.0f, cp.y + ty));
                    ImGui::TextUnformatted(info[i]);
                    ty += 26.0f * scale;
                }
                Glass::EndPanel();
            }
