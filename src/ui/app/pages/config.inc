            else if (dispPage == 4) {
                static const char* nav_keys[7] = { "ç", "\\", "º", "}", "]", "#", "'" };
                int nav_idx = 0;
                for (int i = 0; i < 7; ++i) if (g_ctx->config->navigation_key == nav_keys[i]) nav_idx = i;
                bool auto_v3 = g_ctx->config->auto_v3;
                bool auto_v4 = g_ctx->config->auto_v4;
                bool pickup_quest = g_ctx->config->pickup_quest;

                Glass::SectionHeader("CONFIG");
                Glass::Divider();

                Glass::BeginPanel("NAVIGATION");
                ImGui::TextUnformatted("Navigation key");
                ImGui::Dummy(ImVec2(0, 6.0f * scale));
                for (int i = 0; i < 7; ++i) {
                    if (i > 0) { ImGui::SameLine(0, 12.0f * scale); }
                    ImGui::PushID(i);
                    if (Glass::Chip(nav_keys[i], nav_idx == i)) { nav_idx = i; }
                    ImGui::PopID();
                }
                g_ctx->config->navigation_key = nav_keys[nav_idx];
                g_ctx->config->save();
                ImGui::Dummy(ImVec2(0, 6.0f * scale));
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(IM_COL32(150,153,168,255)), "Pick the one you use in game.");
                Glass::EndPanel();

                Glass::BeginPanel("OPTIONS");
                if (Glass::RowToggle(Glass::Icon::Bolt, IM_COL32(10,132,255,255), "Auto V3", &auto_v3)) {
                    g_ctx->config->auto_v3 = auto_v3;
                    g_ctx->config->save();
                }
                if (Glass::RowToggle(Glass::Icon::Bolt, IM_COL32(10,132,255,255), "Auto V4", &auto_v4)) {
                    g_ctx->config->auto_v4 = auto_v4;
                    g_ctx->config->save();
                }
                if (Glass::RowToggle(Glass::Icon::Box, IM_COL32(52,199,89,255), "Pick Up Quest", &pickup_quest)) {
                    g_ctx->config->pickup_quest = pickup_quest;
                    g_ctx->config->save();
                }
                bool performance_mode = g_ctx->config->performance_mode;
                if (Glass::RowToggle(Glass::Icon::Bolt, IM_COL32(255,165,0,255), "Performance Mode (Slower Obstacle Detection)", &performance_mode)) {
                    g_ctx->config->performance_mode = performance_mode;
                    g_ctx->config->save();
                }
                Glass::EndPanel();
            }
