            if (dispPage == 0) {
                Glass::SectionHeader("MAIN");
                Glass::Divider();

                Glass::BeginPanel("ISLAND");
                { const char* islands[] = { "Desert (Sea 1)", "Starter Island (Sea 1)", "Colosseum (Sea 1)", "Lava (Sea 2)", "Green Zone (Sea 2)", "Snow (Sea 2)", "Winter Castle (Sea 2)", "Haunted Castle (Sea 3)", "Cake Land (Sea 3)", "Turtle Mansion (Sea 3)" };
                  int island_idx = 0;
                  for (int i = 0; i < 10; ++i) if (g_ctx->config->island == islands[i]) island_idx = i;
                  if (Glass::Dropdown("Select Island", islands, 10, &island_idx)) {
                      g_ctx->config->island = islands[island_idx];
                      g_ctx->config->save();
                  } }
                Glass::EndPanel();

                Glass::BeginPanel("START / STOP");
                { bool running = g_ctx->bot->running();
                  float bw = 260.0f * scale;
                  float bh = 64.0f * scale;
                  ImVec2 bp = ImGui::GetCursorScreenPos();
                  bool hovered = ImGui::IsMouseHoveringRect(bp, ImVec2(bp.x + bw, bp.y + bh));
                  ImDrawList* dl = ImGui::GetWindowDrawList();
                  ImU32 btn_col = running ? IM_COL32(52,209,88,255) : IM_COL32(30,32,38,255);
                  dl->AddRectFilled(bp, ImVec2(bp.x + bw, bp.y + bh), btn_col, 12.0f);
                  if (hovered) dl->AddRect(bp, ImVec2(bp.x + bw, bp.y + bh), IM_COL32(255,255,255,60), 12.0f, 0, 1.5f);
                  const char* cap = running ? "Stop" : "Start";
                  ImVec2 ts = ImGui::CalcTextSize(cap);
                  dl->AddText(ImVec2(bp.x + (bw - ts.x) * 0.5f, bp.y + (bh - ts.y) * 0.5f), IM_COL32(255,255,255,255), cap);
                  ImGui::InvisibleButton("##startstop", ImVec2(bw, bh));
                  if (ImGui::IsItemClicked()) {
                      if (running) g_ctx->bot->toggle();
                      else {
                          std::vector<af::RobloxInstance> list = af::list_instances(g_ctx->bot->game.off);
                          if (list.size() > 1) { g_pick_request = true; ImGui::OpenPopup("##pick_instance"); }
                          else if (list.size() == 1) { g_ctx->bot->select_instance(list[0].pid, list[0].user); g_ctx->bot->toggle(); }
                          else { g_ctx->bot->select_instance(0, std::string()); g_ctx->bot->toggle(); }
                      }
                  }
                  ImGui::Dummy(ImVec2(0, bh + 10.0f * scale));
                  ImGui::TextUnformatted("F7 start / stop");
                  ImGui::SameLine(0, 16);
                  ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(IM_COL32(150,153,168,255)), "Target: %s",
                      g_ctx->bot->instance_label.get().empty() ? "Auto" : g_ctx->bot->instance_label.get().c_str()); }
                Glass::EndPanel();

                Glass::BeginPanel("BUDDHA FRUIT");
                bool buddha = g_ctx->config->buddha_fruit;
                if (Glass::Toggle("Buddha Fruit", &buddha)) {
                    g_ctx->config->buddha_fruit = buddha;
                    g_ctx->config->save();
                }
                Glass::EndPanel();

                Glass::BeginPanel("TOOL");
                bool shiftlock = g_ctx->config->use_shiftlock;
                Glass::RowToggle(Glass::Icon::Keyboard, IM_COL32(10,132,255,255), "Use Shiftlock", &shiftlock);
                g_ctx->config->use_shiftlock = shiftlock;
                { const char* weapons[] = { "Melee", "Sword", "Fruit" };
                  int weapon_idx = (g_ctx->config->tool == "Sword") ? 1 : (g_ctx->config->tool == "Fruit") ? 2 : 0;
                  if (Glass::Dropdown("Weapon", weapons, 3, &weapon_idx)) {
                      g_ctx->config->tool = weapons[weapon_idx];
                      g_ctx->config->save();
                  } }
                Glass::EndPanel();

                Glass::BeginPanel("BEFORE YOU START");
                static const char* tips[] = {
                    "Make sure you are on the selected island",
                    "Use a logia fruit (Recommended)",
                };
                float ty = 0.0f;
                for (int i = 0; i < 2; ++i) {
                    ImVec2 cp = ImGui::GetCursorScreenPos();
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    dl->AddCircleFilled(ImVec2(cp.x + 10.0f, cp.y + ty + 8.0f), 3.0f, IM_COL32(10,132,255,255), 12);
                    ImGui::SetCursorScreenPos(ImVec2(cp.x + 24.0f, cp.y + ty));
                    ImGui::TextUnformatted(tips[i]);
                    ty += 26.0f * scale;
                }
                Glass::EndPanel();
            }
