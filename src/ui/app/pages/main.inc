            if (dispPage == 0) {
                Glass::PageHeader(Glass::Icon::House, 0, "Main",
                                  "Start and stop your farming session");

                Glass::BeginPanel("", true);
                {
                    bool running = g_ctx->bot->running();
                    float w = ImGui::GetContentRegionAvail().x;
                    ImVec2 h0 = ImGui::GetCursorScreenPos();
                    ImDrawList* dl = ImGui::GetWindowDrawList();

                    const char* stateText = running ? "Farming" : "Ready";
                    ImU32 stateCol = running ? IM_COL32(52, 199, 89, 255) : Glass::AccentColor();
                    float pillW = Glass::StatusPillWidth(stateText, 26.0f);
                    Glass::StatusPill(stateText, stateCol, 26.0f);

                    dl->AddText(Glass::FontDisplay(), 22.0f, ImVec2(h0.x + pillW + 12.0f, h0.y + 2.0f),
                                Glass::InkColor(), running ? "Farming in progress" : "Ready to start farming");
                    dl->AddText(Glass::FontSmall(), 13.5f, ImVec2(h0.x + 1.0f, h0.y + 36.0f),
                                Glass::InkSoftColor(), running ? "The macro is controlling your character."
                                                               : "Pick an island, then press start.");

                    const float ctaW = 224.0f;
                    const float ctaH = 50.0f;
                    ImVec2 ca(h0.x + w - ctaW, h0.y), cb(ca.x + ctaW, ca.y + ctaH);
                    ImGui::SetCursorScreenPos(ca);
                    ImGui::PushID("hero_cta");
                    ImGui::InvisibleButton("##cta", ImVec2(ctaW, ctaH));
                    bool hov = ImGui::IsItemHovered();
                    bool act = ImGui::IsItemActive();
                    bool clicked = ImGui::IsItemDeactivated() && ImGui::IsItemHovered();
                    if (ImGui::IsItemActivated())
                        Glass::PlaySfx(running ? Glass::Sfx::Pause : Glass::Sfx::Play);
                    ImGuiID cid = ImGui::GetID("##cta");
                    Glass::Spring& prs = g_glass_renderer.springs().Get((uint32_t)cid, 20,
                                                                       Glass::SpringStyle::Bouncy, 1.0f);
                    prs.target = act ? 0.975f : (hov ? 1.01f : 1.0f); prs.Tick(io.DeltaTime);
                    float ps = prs.x;
                    if (ps < 0.94f) ps = 0.94f; if (ps > 1.02f) ps = 1.02f;
                    ImU32 ctaCol = running ? IM_COL32(52, 199, 89, 255) : Glass::AccentColor();

                    Glass::Primitive cp;
                    cp.cx = (ca.x + cb.x) * 0.5f; cp.cy = (ca.y + cb.y) * 0.5f;
                    cp.hw = ctaW * 0.5f * ps; cp.hh = ctaH * 0.5f * ps;
                    cp.corner_radius = 14.0f; cp.fade = 1.0f;
                    cp.material = Glass::Material::Thin; cp.elevate = 1.1f + 0.12f * (hov ? 1.0f : 0.0f);
                    g_glass_renderer.Submit(cp);

                    ImVec2 q0 = ca, q1 = cb;
                    dl->AddRectFilled(q0, q1, Glass::WithAlpha(ctaCol, 0.90f), 14.0f);
                    dl->AddRectFilled(ImVec2(q0.x + 1.0f, q0.y + 1.0f),
                                      ImVec2(q1.x - 1.0f, q0.y + ctaH * 0.46f),
                                      Glass::WithAlpha(IM_COL32(255, 255, 255, 255), 0.14f), 13.0f);
                    dl->AddRect(q0, q1, Glass::WithAlpha(IM_COL32(255, 255, 255, 255), hov ? 0.55f : 0.28f),
                                14.0f, 0, 1.2f);
                    ImU32 ink = Glass::OnColor(ctaCol);
                    Glass::DrawIcon(dl, running ? Glass::Icon::Pause : Glass::Icon::Play,
                                    ImVec2(q0.x + 26.0f, q0.y + ctaH * 0.5f), 17.0f, ink, 2.2f);
                    dl->AddText(Glass::FontLabel(), 15.5f, ImVec2(q0.x + 46.0f, q0.y + (ctaH - 15.5f) * 0.5f),
                                ink, running ? "Stop Farming" : "Start Farming");
                    ImVec2 k0(q1.x - 52.0f, q0.y + (ctaH - 24.0f) * 0.5f), k1(q1.x - 12.0f, k0.y + 24.0f);
                    dl->AddRectFilled(k0, k1, Glass::WithAlpha(ink, 0.16f), 7.0f);
                    dl->AddRect(k0, k1, Glass::WithAlpha(ink, 0.32f), 7.0f, 0, 1.0f);
                    ImFont* kf = Glass::FontCaption();
                    ImVec2 kts = kf->CalcTextSizeA(13.0f, 99999.0f, 0.0f, "F7");
                    dl->AddText(kf, 13.0f, ImVec2(k0.x + (40.0f - kts.x) * 0.5f, k0.y + (24.0f - 13.0f) * 0.5f),
                                ink, "F7");

                    if (clicked) {
                        if (running) g_ctx->bot->toggle();
                        else {
                            std::vector<af::RobloxInstance> list = af::list_instances(g_ctx->bot->game.off);
                            if (list.size() > 1) { g_pick_request = true; ImGui::OpenPopup("##pick_instance"); }
                            else if (list.size() == 1) { g_ctx->bot->select_instance(list[0].pid, list[0].user); g_ctx->bot->toggle(); }
                            else { g_ctx->bot->select_instance(0, std::string()); g_ctx->bot->toggle(); }
                        }
                    }
                    ImGui::PopID();

                    float my = h0.y + 62.0f;
                    dl->AddLine(ImVec2(h0.x, my), ImVec2(h0.x + w, my),
                                Glass::WithAlpha(Glass::InkColor(), 0.10f), 1.0f);
                    float half = w * 0.5f;
                    const std::string& target = g_ctx->bot->instance_label.get();
                    const std::string& island = g_ctx->config->island;
                    dl->AddText(Glass::FontCaption(), 13.0f, ImVec2(h0.x + 1.0f, my + 8.0f),
                                Glass::InkSoftColor(), "TARGET");
                    dl->AddText(Glass::FontCaption(), 13.0f, ImVec2(h0.x + half + 18.0f, my + 8.0f),
                                Glass::InkSoftColor(), "ISLAND");
                    dl->PushClipRect(ImVec2(h0.x, my + 24.0f), ImVec2(h0.x + half - 8.0f, my + 48.0f), true);
                    dl->AddText(Glass::FontBody(), 15.5f, ImVec2(h0.x + 1.0f, my + 26.0f), Glass::InkColor(),
                                target.empty() ? "Auto" : target.c_str());
                    dl->PopClipRect();
                    dl->PushClipRect(ImVec2(h0.x + half + 18.0f, my + 24.0f),
                                     ImVec2(h0.x + w, my + 48.0f), true);
                    dl->AddText(Glass::FontBody(), 15.5f, ImVec2(h0.x + half + 18.0f, my + 26.0f),
                                Glass::InkColor(), island.empty() ? "Not selected" : island.c_str());
                    dl->PopClipRect();
                    dl->AddLine(ImVec2(h0.x + half + 3.0f, my + 8.0f), ImVec2(h0.x + half + 3.0f, my + 40.0f),
                                Glass::WithAlpha(Glass::InkColor(), 0.10f), 1.0f);

                    ImGui::SetCursorScreenPos(ImVec2(h0.x, h0.y + 104.0f));
                    ImGui::Dummy(ImVec2(w, 0.0f));
                }
                Glass::EndPanel();

                Glass::BeginPanel("CONFIGURATION");
                {
                    float w = ImGui::GetContentRegionAvail().x;
                    float colW = (w - 14.0f) * 0.5f;
                    const char* islands[] = { "Desert (Sea 1)", "Starter Island (Sea 1)", "Colosseum (Sea 1)", "Underwater (Sea 1)", "Lava (Sea 2)", "Green Zone (Sea 2)", "Snow (Sea 2)", "Winter Castle (Sea 2)", "Haunted Castle (Sea 3)", "Cake Land (Sea 3)", "Turtle Mansion (Sea 3)" };
                    int island_idx = 0;
                    for (int i = 0; i < 11; ++i) if (g_ctx->config->island == islands[i]) island_idx = i;
                    ImGui::BeginGroup();
                    if (Glass::Dropdown("Island", islands, 11, &island_idx, colW)) {
                        g_ctx->config->island = islands[island_idx];
                        g_ctx->config->save();
                    }
                    ImGui::EndGroup();
                    ImGui::SameLine(0, 14.0f);
                    const char* weapons[] = { "Melee", "Sword", "Fruit" };
                    int weapon_idx = (g_ctx->config->tool == "Sword") ? 1 : (g_ctx->config->tool == "Fruit") ? 2 : 0;
                    ImGui::BeginGroup();
                    if (Glass::Dropdown("Weapon", weapons, 3, &weapon_idx, colW)) {
                        g_ctx->config->tool = weapons[weapon_idx];
                        g_ctx->config->save();
                    }
                    ImGui::EndGroup();

                    bool buddha = g_ctx->config->buddha_fruit;
                    ImGui::BeginGroup();
                    if (Glass::RowToggle(Glass::Icon::Leaf, 0, "Buddha Fruit", &buddha, colW)) {
                        g_ctx->config->buddha_fruit = buddha;
                        g_ctx->config->save();
                    }
                    ImGui::EndGroup();
                    ImGui::SameLine(0, 14.0f);
                    bool shiftlock = g_ctx->config->use_shiftlock;
                    ImGui::BeginGroup();
                    if (Glass::RowToggle(Glass::Icon::Keyboard, 0, "Use Shiftlock", &shiftlock, colW)) {
                        g_ctx->config->use_shiftlock = shiftlock;
                        g_ctx->config->save();
                    }
                    ImGui::EndGroup();

                    ImVec2 sep = ImGui::GetCursorScreenPos();
                    float sw = w;
                    ImDrawList* sdl = ImGui::GetWindowDrawList();
                    float lineY = sep.y + 10.0f;
                    sdl->AddLine(ImVec2(sep.x, lineY), ImVec2(sep.x + sw, lineY),
                                 Glass::WithAlpha(Glass::InkColor(), 0.10f), 1.0f);
                    float topY = sep.y + 24.0f;
                    const char* caption = "BEFORE YOU START";
                    sdl->AddText(Glass::FontCaption(), 13.0f,
                                 ImVec2(sep.x + 1.0f, topY + (22.0f - 13.0f) * 0.5f),
                                 Glass::InkSoftColor(), caption);
                    static const char* tips[] = {
                        "Make sure you are on the selected island",
                        "Use a logia fruit (Recommended)",
                    };
                    float tipX = sep.x + 156.0f;
                    float tipsH = Glass::BulletListInColumn(tipX, topY, sw - 156.0f, tips, 2,
                                                            Glass::Icon::CheckCircle, 0);
                    ImGui::SetCursorScreenPos(ImVec2(sep.x, topY));
                    ImGui::Dummy(ImVec2(sw, tipsH + 2.0f));
                }
                Glass::EndPanel();
            }
