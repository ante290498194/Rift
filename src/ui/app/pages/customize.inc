            else if (dispPage == 6) {
                sidebarW = 180.0f;
                Glass::SectionHeader("CUSTOMIZE");
                Glass::Divider();

                Glass::BeginPanel("PERFORMANCE");
                ImGui::SetNextItemWidth(220.0f * scale);
                Glass::Slider("UI Refresh", &uiFps, 1.0f, 1000.0f, "%.0f Hz");
                Glass::EndPanel();

                Glass::BeginPanel("ACCENT COLOR");
                { const char* names[10] = { "Blue","Green","Orange","Red","Purple","Pink","Indigo","Teal","Yellow","Custom" };
                  static const float pal[10][3] = {
                      {0.02f,0.48f,1.0f},{0.20f,0.78f,0.35f},{1.0f,0.58f,0.0f},{1.0f,0.27f,0.23f},
                      {0.69f,0.32f,0.87f},{1.0f,0.18f,0.33f},{0.35f,0.34f,0.84f},{0.0f,0.78f,0.75f},
                      {1.0f,0.80f,0.0f},{1.0f,1.0f,1.0f} };
                  ImVec2 base = ImGui::GetCursorScreenPos(); ImDrawList* sd = ImGui::GetWindowDrawList();
                  const float sw = 28.0f, gp = 8.0f;
                  for (int i = 0; i < 10; ++i) {
                      int r = i / 5, c = i % 5;
                      float cx = base.x + c * (sw + gp) + sw * 0.5f, cy = base.y + r * (sw + gp) + sw * 0.5f;
                      ImGui::SetCursorScreenPos(ImVec2(cx - sw * 0.5f, cy - sw * 0.5f));
                      ImGui::PushID(i);
                      ImGui::InvisibleButton("sw", ImVec2(sw, sw));
                      bool hov = ImGui::IsItemHovered();
                      if (ImGui::IsItemDeactivated() && hov) { accentSel = i; accent[0] = pal[i][0]; accent[1] = pal[i][1]; accent[2] = pal[i][2]; Glass::SetAccent(accent[0], accent[1], accent[2]); }
                      ImGui::PopID();
                      float rad = sw * 0.5f;
                      ImU32 col = IM_COL32((int)(pal[i][0] * 255), (int)(pal[i][1] * 255), (int)(pal[i][2] * 255), 255);
                      if (hov) sd->AddCircleFilled(ImVec2(cx, cy + 2.0f), rad + 1.5f, IM_COL32(0, 0, 0, 45));
                      sd->AddCircleFilled(ImVec2(cx, cy), rad, col);
                      float k = (accentSel == i) ? 1.0f : 0.0f;
                      if (k > 0.01f) {
                          sd->AddCircle(ImVec2(cx, cy), rad + 2.0f + 3.0f * k, Glass::InkColor(), 0, 1.6f + 1.0f * k);
                      }
                  }
                  ImGui::SetCursorScreenPos(base); ImGui::Dummy(ImVec2(5 * (sw + gp), 2 * (sw + gp) + 6.0f)); }
                if (Glass::ColorButton("Custom...", accent)) {
                    Glass::SetAccent(accent[0], accent[1], accent[2]);
                }
                Glass::EndPanel();

                Glass::BeginPanel("UI");
                Glass::RowToggle(Glass::Icon::Lock, IM_COL32(10,132,255,255), "Always on Top", &alwaysTop);
                Glass::EndPanel();
            }
