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
                }
                Glass::EndPanel();

                Glass::BeginPanel("DELIVERY STATUS");
                {
                    bool run = g_discord.is_running();
                    bool ok = g_discord.last_post_ok();
                    const char* t1 = run ? "Worker: running" : "Worker: stopped";
                    const char* t2 = ok ? "Last post: ok" : "Last post: n/a";
                    ImU32 green = IM_COL32(52, 199, 89, 255);
                    ImU32 gray  = IM_COL32(142, 142, 147, 255);
                    ImVec2 p0 = ImGui::GetCursorScreenPos();
                    float w1 = Glass::StatusPillWidth(t1, 28.0f);
                    Glass::StatusPill(t1, run ? green : gray, 28.0f);
                    ImGui::SetCursorScreenPos(ImVec2(p0.x + w1 + 8.0f, p0.y));
                    Glass::StatusPill(t2, ok ? green : gray, 28.0f);
                }
                Glass::EndPanel();
            }
