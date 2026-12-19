            else if (dispPage == 7) {
                Glass::SectionHeader("DISCORD WEBHOOK");
                Glass::Divider();

                Glass::BeginPanel("WEBHOOK");
                bool enabled = g_ctx->config->discord_enabled;
                if (Glass::Toggle("Enable Discord Webhook", &enabled)) {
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
                ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 16.0f * scale);
                if (ImGui::InputTextWithHint("##dwurl", "https://discord.com/api/webhooks/...",
                                             url_buf, sizeof(url_buf))) {
                    g_ctx->config->discord_webhook_url = url_buf;
                    g_ctx->config->save();
                    url_inited = true;
                }
                ImGui::Dummy(ImVec2(0, 6.0f * scale));
                int interval = g_ctx->config->discord_interval_min;
                ImGui::SetNextItemWidth(140.0f * scale);
                if (ImGui::InputInt("Every (minutes)", &interval)) {
                    if (interval < 1) interval = 1;
                    if (interval > 10080) interval = 10080;
                    g_ctx->config->discord_interval_min = interval;
                    g_ctx->config->save();
                }
                ImGui::Dummy(ImVec2(0, 6.0f * scale));
                ImVec4 okc = g_discord.last_post_ok() ? ImVec4(0.20f, 0.78f, 0.35f, 1.0f)
                                                      : ImVec4(0.59f, 0.60f, 0.66f, 1.0f);
                ImGui::TextColored(okc, "Worker: %s", g_discord.is_running() ? "running" : "stopped");
                ImGui::SameLine(0, 16.0f * scale);
                ImGui::TextColored(ImVec4(0.59f, 0.60f, 0.66f, 1.0f), "Last post: %s",
                                   g_discord.last_post_ok() ? "ok" : "n/a");
                Glass::EndPanel();
            }
