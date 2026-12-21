            else if (dispPage == 8) {
                Glass::PageHeader(Glass::Icon::PaperPlane, 0, "Discord Webhook",
                                  "Send farming updates to your server");

                Glass::BeginPanel("WEBHOOK");
                {
                    bool enabled = g_ctx->config->discord_enabled;
                    if (Glass::RowToggle(Glass::Icon::PaperPlane, 0,
                                         "Enable Discord Webhook", &enabled)) {
                        g_ctx->config->discord_enabled = enabled;
                        g_ctx->config->save();
                    }

                    static char url_buf[512] = "";
                    static bool url_inited = false;
                    if (!url_inited) {
                        std::snprintf(url_buf, sizeof(url_buf), "%s",
                                      g_ctx->config->discord_webhook_url.c_str());
                        url_inited = true;
                    }
                    Glass::FieldLabel("Webhook URL");
                    ImVec2 tfPos = ImGui::GetCursorScreenPos();
                    if (Glass::TextField("##dwurl", url_buf, (int)sizeof(url_buf), nullptr, Glass::Icon::Link)) {
                        g_ctx->config->discord_webhook_url = url_buf;
                        g_ctx->config->save();
                        url_inited = true;
                    }
                    if (url_buf[0] == 0 && !Glass::FieldWasFocused()) {
                        ImGui::GetWindowDrawList()->AddText(
                            Glass::FontBody(), 15.5f,
                            ImVec2(tfPos.x + 40.0f, tfPos.y + (44.0f - 15.5f) * 0.5f - 1.0f),
                            Glass::InkSoftColor(), "https://discord.com/api/webhooks/...");
                    }

                    int interval = g_ctx->config->discord_interval_min;
                    if (Glass::StepperField("Every (minutes)", &interval, 1, 1, 10080, "min")) {
                        if (interval < 1) interval = 1;
                        if (interval > 10080) interval = 10080;
                        g_ctx->config->discord_interval_min = interval;
                        g_ctx->config->save();
                    }

                    bool shots = g_ctx->config->discord_screenshots;
                    if (Glass::RowToggle(Glass::Icon::Camera, 0,
                                         "Attach Game Screenshot", &shots)) {
                        g_ctx->config->discord_screenshots = shots;
                        g_ctx->config->save();
                    }

                    Glass::Note(Glass::Icon::InfoCircle,
                                "Every update includes Money, Level, Earned, Time, Kills and Status in rich cards with a game screenshot. Session start and stop, level-ups and OCR alerts are posted as they happen.", 0);
                }
                Glass::EndPanel();

                Glass::BeginPanel("DELIVERY STATUS");
                {
                    static std::string test_note;
                    bool run = g_discord.is_running();
                    bool ok = g_discord.last_post_ok();
                    int code = g_discord.last_post_result();
                    const char* t1 = run ? "Worker: running" : "Worker: stopped";
                    char t2buf[64];
                    if (code > 0)
                        std::snprintf(t2buf, sizeof(t2buf), "Last post: %s (%d)", ok ? "ok" : "failed", code);
                    else
                        std::snprintf(t2buf, sizeof(t2buf), "Last post: %s", ok ? "ok" : "n/a");
                    ImU32 green = IM_COL32(52, 199, 89, 255);
                    ImU32 gray  = IM_COL32(142, 142, 147, 255);
                    ImU32 blue  = IM_COL32(10, 132, 255, 255);
                    ImVec2 p0 = ImGui::GetCursorScreenPos();
                    float w1 = Glass::StatusPillWidth(t1, 28.0f);
                    Glass::StatusPill(t1, run ? green : gray, 28.0f);
                    ImGui::SetCursorScreenPos(ImVec2(p0.x + w1 + 8.0f, p0.y));
                    Glass::StatusPill(t2buf, ok ? green : gray, 28.0f);
                    ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + 28.0f + 10.0f));

                    if (Glass::Button("Send Test Post", false, ImVec2(190.0f, 44.0f))) {
                        if (g_ctx->config->discord_webhook_url.empty()) {
                            test_note = "Enter a webhook URL first.";
                        } else if (g_discord.send_test()) {
                            test_note = "Test post queued - check your Discord channel.";
                        } else {
                            test_note = "A test post is already in progress.";
                        }
                    }
                    Glass::Note(Glass::Icon::PaperPlane,
                                "Cards are styled with coloured bars, code-style boxes, inline value chips, the Rift logo and a game screenshot (if enabled). Use Send Test Post to preview the layout without starting the macro.", blue);
                    if (!test_note.empty()) {
                        Glass::Note(Glass::Icon::InfoCircle, test_note.c_str(), 0);
                    }
                }
                Glass::EndPanel();
            }
