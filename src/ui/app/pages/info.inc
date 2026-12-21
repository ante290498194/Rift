            else if (dispPage == 6) {
                Glass::PageHeader(Glass::Icon::InfoCircle, 0, "Info",
                                  "About Rift and community links");

                Glass::BeginPanel("ABOUT");
                Glass::RowValue(Glass::Icon::Cube, 0, "Name", "Rift");
                Glass::RowValue(Glass::Icon::Person, 0, "Author", "Made by Ante");
                Glass::RowValue(Glass::Icon::InfoCircle, 0, "Version", "v" APP_VERSION);
                Glass::RowValue(Glass::Icon::Keyboard, 0, "Hotkey", "F7");
                Glass::EndPanel();

                Glass::BeginPanel("DISCORD");
                {
                    float w = ImGui::GetContentRegionAvail().x;
                    ImVec2 base = ImGui::GetCursorScreenPos();
                    const float btnW = 156.0f, btnH = 48.0f, gap = 12.0f;
                    float noteW = std::max(120.0f, w - btnW - gap);
                    Glass::Note(Glass::Icon::CommentDots,
                                "Join the community for updates, guides and support.",
                                0, noteW);
                    ImVec2 after = ImGui::GetCursorScreenPos();
                    float noteH = after.y - base.y - ImGui::GetStyle().ItemSpacing.y;
                    float rowH = std::max(noteH, btnH);
                    float btnY = base.y + (rowH - btnH) * 0.5f;
                    ImGui::SetCursorScreenPos(ImVec2(base.x + noteW + gap, btnY));
                    if (Glass::Button("Join Discord", true, ImVec2(btnW, btnH))) {
                        ::ShellExecuteW(nullptr, L"open", L"https://discord.gg/XdZHYacHMa", nullptr, nullptr, SW_SHOWNORMAL);
                        Glass::Notify(Glass::Icon::ShareNodes, IM_COL32(10, 132, 255, 255), "Info", "Discord", "Opening invite link...");
                    }
                    ImGui::SetCursorScreenPos(ImVec2(base.x, base.y + rowH));
                    ImGui::Dummy(ImVec2(0.0f, 0.0f));
                }
                Glass::EndPanel();
            }
