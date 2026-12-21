            else if (dispPage == 5) {
                static const char* nav_keys[7] = { "ç", "\\", "º", "}", "]", "#", "'" };
                int nav_idx = 0;
                for (int i = 0; i < 7; ++i) if (g_ctx->config->navigation_key == nav_keys[i]) nav_idx = i;
                bool auto_v3 = g_ctx->config->auto_v3;
                bool auto_v4 = g_ctx->config->auto_v4;
                bool pickup_quest = g_ctx->config->pickup_quest;

                Glass::PageHeader(Glass::Icon::Gear, 0, "Config",
                                  "Navigation and behavior options");

                Glass::BeginPanel("NAVIGATION");
                Glass::FieldLabel("Navigation key", "Pick the one you use in game.");
                for (int i = 0; i < 7; ++i) {
                    if (i > 0) ImGui::SameLine(0, 8.0f);
                    ImGui::PushID(i);
                    if (Glass::Chip(nav_keys[i], nav_idx == i)) nav_idx = i;
                    ImGui::PopID();
                }
                g_ctx->config->navigation_key = nav_keys[nav_idx];
                g_ctx->config->save();
                Glass::EndPanel();

                Glass::BeginPanel("OPTIONS");
                if (Glass::RowToggle(Glass::Icon::Bolt, 0, "Auto V3", &auto_v3)) {
                    g_ctx->config->auto_v3 = auto_v3;
                    g_ctx->config->save();
                }
                if (Glass::RowToggle(Glass::Icon::Bolt, 0, "Auto V4", &auto_v4)) {
                    g_ctx->config->auto_v4 = auto_v4;
                    g_ctx->config->save();
                }
                if (Glass::RowToggle(Glass::Icon::Box, 0, "Pick Up Quest", &pickup_quest)) {
                    g_ctx->config->pickup_quest = pickup_quest;
                    g_ctx->config->save();
                }
                bool performance_mode = g_ctx->config->performance_mode;
                if (Glass::RowToggle(Glass::Icon::Bolt, 0,
                                     "Performance Mode (Slower Obstacle Detection)", &performance_mode)) {
                    g_ctx->config->performance_mode = performance_mode;
                    g_ctx->config->save();
                }
                Glass::EndPanel();
            }
