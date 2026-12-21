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

                Glass::PageHeader(Glass::Icon::Fish, 0, "Sea Beasts",
                                  "Hunt sea beasts with the boats you own");

                Glass::BeginPanel("SEA BEASTS");
                if (Glass::RowToggle(Glass::Icon::Fish, 0,
                                     "Enable Sea Beasts", &sea_beasts)) {
                    g_ctx->config->sea_beasts = sea_beasts;
                    g_ctx->config->save();
                }
                Glass::FieldLabel("Owned boats", "Select ALL boats that you own.");
                for (int i = 0; i < 2; ++i) {
                    if (i > 0) ImGui::SameLine(0, 10.0f);
                    ImGui::PushID(i);
                    if (Glass::Chip(boats[i], boat_sel[i])) boat_sel[i] = !boat_sel[i];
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
                Glass::BulletList(info, 4, Glass::Icon::CheckCircle, 0);
                Glass::EndPanel();
            }
