            else if (dispPage == 7) {
                Glass::PageHeader(Glass::Icon::Palette, 0, "Customize",
                                  "Personalize the interface");

                float w = ImGui::GetContentRegionAvail().x;
                float colW = (w - 14.0f) * 0.5f;
                ImVec2 base = ImGui::GetCursorScreenPos();

                Glass::BeginPanel("PERFORMANCE", false, colW);
                Glass::Slider("UI Refresh", &uiFps, 1.0f, 1000.0f, "%.0f Hz");
                Glass::EndPanel();

                ImGui::SetCursorScreenPos(ImVec2(base.x + colW + 14.0f, base.y));
                Glass::BeginPanel("UI", false, colW);
                Glass::RowToggle(Glass::Icon::Lock, 0, "Always on Top", &alwaysTop);
                Glass::EndPanel();
                ImGui::SetCursorScreenPos(ImVec2(base.x, ImGui::GetCursorScreenPos().y));

                Glass::BeginPanel("ACCENT COLOR");
                {
                    Glass::FieldLabel("Palette", "Tap a colour to apply");
                    static const float pal[10][3] = {
                        {0.02f, 0.48f, 1.0f}, {0.20f, 0.78f, 0.35f}, {1.0f, 0.58f, 0.0f}, {1.0f, 0.27f, 0.23f},
                        {0.69f, 0.32f, 0.87f}, {1.0f, 0.18f, 0.33f}, {0.35f, 0.34f, 0.84f}, {0.0f, 0.78f, 0.75f},
                        {1.0f, 0.80f, 0.0f}, {1.0f, 1.0f, 1.0f} };
                    ImVec2 base = ImGui::GetCursorScreenPos();
                    ImDrawList* sd = ImGui::GetWindowDrawList();
                    const float sw = 32.0f, gp = 14.0f, cell = sw + gp, rad = sw * 0.5f;
                    for (int i = 0; i < 10; ++i) {
                        int r = i / 5, c = i % 5;
                        float cx = base.x + c * cell + rad;
                        float cy = base.y + r * cell + rad;
                        ImGui::SetCursorScreenPos(ImVec2(cx - rad, cy - rad));
                        ImGui::PushID(i);
                        ImGui::InvisibleButton("sw", ImVec2(sw, sw));
                        bool hov = ImGui::IsItemHovered();
                        if (ImGui::IsItemDeactivated() && ImGui::IsItemHovered()) {
                            accentSel = i;
                            accent[0] = pal[i][0]; accent[1] = pal[i][1]; accent[2] = pal[i][2];
                            Glass::SetAccent(accent[0], accent[1], accent[2]);
                            Glass::PlaySfx(Glass::Sfx::ChipTap);
                        }
                        ImGui::PopID();
                        ImU32 col = IM_COL32((int)(pal[i][0] * 255.0f + 0.5f),
                                             (int)(pal[i][1] * 255.0f + 0.5f),
                                             (int)(pal[i][2] * 255.0f + 0.5f), 255);
                        if (hov)
                            sd->AddCircleFilled(ImVec2(cx, cy), rad + 4.0f, Glass::WithAlpha(col, 0.22f), 32);
                        sd->AddCircleFilled(ImVec2(cx, cy + 2.0f), rad, IM_COL32(0, 0, 0, 45), 32);
                        sd->AddCircleFilled(ImVec2(cx, cy), rad, col, 32);
                        sd->AddCircle(ImVec2(cx, cy), rad - 0.5f, Glass::WithAlpha(Glass::OnColor(col), 0.55f), 32, 1.2f);
                        if (accentSel == i)
                            sd->AddCircle(ImVec2(cx, cy), rad + 4.5f, Glass::InkColor(), 32, 1.8f);
                    }
                    ImGui::SetCursorScreenPos(base);
                    ImGui::Dummy(ImVec2(5.0f * cell - gp, 2.0f * cell - gp + 4.0f));
                }
                if (Glass::ColorButton("Custom...", accent)) {
                    Glass::SetAccent(accent[0], accent[1], accent[2]);
                }
                Glass::EndPanel();
            }
