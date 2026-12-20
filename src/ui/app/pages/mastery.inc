            else if (dispPage == 1) {
                bool gun_enabled = g_ctx->config->gun_mastery;
                float gun_threshold = static_cast<float>(g_ctx->config->gun_threshold);
                bool fruit_enabled = g_ctx->config->fruit_mastery;
                float fruit_threshold = static_cast<float>(g_ctx->config->fruit_threshold);
                static bool gun_keys[5] = { true, true, false, false, false };
                static const char* gun_key_labels[] = { "Z", "X", "C", "V", "F" };
                static bool fruit_keys[6] = { true, true, false, false, false, false };
                static const char* fruit_key_labels[] = { "Z", "X", "C", "V", "F", "M1" };
                static bool keys_inited = false;
                if (!keys_inited) {
                    keys_inited = true;
                    for (int i = 0; i < 5; ++i) gun_keys[i] = false;
                    for (char c : g_ctx->config->gun_keys) {
                        if (c == 'z') gun_keys[0] = true; else if (c == 'x') gun_keys[1] = true;
                        else if (c == 'c') gun_keys[2] = true; else if (c == 'v') gun_keys[3] = true;
                        else if (c == 'f') gun_keys[4] = true;
                    }
                    for (int i = 0; i < 6; ++i) fruit_keys[i] = false;
                    for (char c : g_ctx->config->fruit_keys) {
                        if (c == 'z') fruit_keys[0] = true; else if (c == 'x') fruit_keys[1] = true;
                        else if (c == 'c') fruit_keys[2] = true; else if (c == 'v') fruit_keys[3] = true;
                        else if (c == 'f') fruit_keys[4] = true; else if (c == 'l') fruit_keys[5] = true;
                    }
                }

                Glass::PageHeader(Glass::Icon::Trophy, 0, "Mastery",
                                  "Automate weapon and fruit skill grinding");

                Glass::BeginPanel("GUN MASTERY");
                {
                    if (Glass::RowToggle(Glass::Icon::Crosshairs, 0,
                                         "Enable Farm Gun Mastery", &gun_enabled)) {
                        g_ctx->config->gun_mastery = gun_enabled;
                        if (!gun_enabled && g_ctx->bot) g_ctx->bot->reset_gun();
                        g_ctx->config->save();
                    }
                    ImGui::PushID("gun_hp");
                    Glass::Slider("Switch at NPC health (%)", &gun_threshold, 1.0f, 99.0f, "%.0f %%");
                    ImGui::PopID();
                    g_ctx->config->gun_threshold = static_cast<int>(gun_threshold);
                    g_ctx->config->save();
                    Glass::FieldLabel("Skill keys", "Tap to toggle");
                    for (int i = 0; i < 5; ++i) {
                        if (i > 0) ImGui::SameLine(0, 8.0f);
                        ImGui::PushID(i);
                        if (Glass::Chip(gun_key_labels[i], gun_keys[i])) gun_keys[i] = !gun_keys[i];
                        ImGui::PopID();
                    }
                    { std::string keys;
                      for (int i = 0; i < 5; ++i) if (gun_keys[i]) keys += gun_key_labels[i][0];
                      g_ctx->config->gun_keys = keys;
                      g_ctx->config->save(); }
                    Glass::Note(Glass::Icon::InfoCircle, "Swaps to slot 4 and spams Z and X.", 0);
                }
                Glass::EndPanel();

                Glass::BeginPanel("FRUIT MASTERY");
                {
                    if (Glass::RowToggle(Glass::Icon::Leaf, 0,
                                         "Enable Farm Fruit Mastery", &fruit_enabled)) {
                        g_ctx->config->fruit_mastery = fruit_enabled;
                        if (!fruit_enabled && g_ctx->bot) g_ctx->bot->reset_gun();
                        g_ctx->config->save();
                    }
                    ImGui::PushID("fruit_hp");
                    Glass::Slider("Switch at NPC health (%)", &fruit_threshold, 1.0f, 99.0f, "%.0f %%");
                    ImGui::PopID();
                    g_ctx->config->fruit_threshold = static_cast<int>(fruit_threshold);
                    g_ctx->config->save();
                    Glass::FieldLabel("Skill keys", "Tap to toggle");
                    for (int i = 0; i < 6; ++i) {
                        if (i > 0) ImGui::SameLine(0, 8.0f);
                        ImGui::PushID(i + 100);
                        if (Glass::Chip(fruit_key_labels[i], fruit_keys[i])) fruit_keys[i] = !fruit_keys[i];
                        ImGui::PopID();
                    }
                    { std::string keys;
                      for (int i = 0; i < 6; ++i) {
                          if (fruit_keys[i]) {
                              if (fruit_key_labels[i][0] == 'M') keys += 'l';
                              else keys += fruit_key_labels[i][0];
                          }
                      }
                      g_ctx->config->fruit_keys = keys;
                      g_ctx->config->save(); }
                    Glass::Note(Glass::Icon::InfoCircle, "Swaps to slot 2 and spams the selected skills.", 0);
                }
                Glass::EndPanel();
            }
