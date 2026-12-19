            else if (dispPage == 5) {
                Glass::SectionHeader("INFO");
                Glass::Divider();

                Glass::BeginPanel("ABOUT");
                Glass::StatRow("Name", "Rift");
                Glass::StatRow("Author", "Made by Ante");
                Glass::StatRow("Version", "v1.2.7");
                Glass::StatRow("Hotkey", "F7");
                Glass::EndPanel();

                Glass::BeginPanel("DISCORD");
                if (Glass::Button("Join Discord", true)) {
                    ::ShellExecuteW(nullptr, L"open", L"https://discord.gg/XdZHYacHMa", nullptr, nullptr, SW_SHOWNORMAL);
                    Glass::Notify(Glass::Icon::ShareNodes, IM_COL32(10,132,255,255), "Info", "Discord", "Opening invite link...");
                }
                Glass::EndPanel();
            }
