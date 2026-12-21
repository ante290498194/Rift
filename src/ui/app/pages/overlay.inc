            else if (dispPage == 9) {
                Glass::PageHeader(Glass::Icon::Display, 0, "Overlay",
                                  "Session card and on-screen OCR");

                af::Config* cfg = g_ctx->config;
                const bool money_set = ocr_region_valid(cfg->overlay_money_w, cfg->overlay_money_h);
                const bool level_set = ocr_region_valid(cfg->overlay_level_w, cfg->overlay_level_h);
                const bool any_set = money_set || level_set;

                Glass::BeginPanel("SESSION OVERLAY");
                {
                    bool auto_read = cfg->overlay_ocr;
                    if (Glass::RowToggle(Glass::Icon::Display, 0,
                                         "Read Money & Level from Screen", &auto_read)) {
                        cfg->overlay_ocr = auto_read;
                        cfg->save();
                    }

                    const float w = ImGui::GetContentRegionAvail().x;
                    const float gap = 10.0f;
                    const float btn_w = (w - gap) * 0.5f;
                    if (Glass::Button("Configure on Screen", true, ImVec2(btn_w, 44.0f))) {
                        g_region_picker.open(hwnd, cfg, accent);
                    }
                    ImGui::SameLine(0, gap);
                    if (Glass::Button("Test OCR Now", false, ImVec2(btn_w, 44.0f))) {
                        if (!any_set) {
                            g_ocr_ui.has_result = true;
                            g_ocr_ui.money_ok = g_ocr_ui.level_ok = false;
                            g_ocr_ui.money = 0;
                            g_ocr_ui.level = 0;
                            g_ocr_ui.money_text.clear();
                            g_ocr_ui.level_text.clear();
                            g_ocr_ui.error = "Configure the capture regions first.";
                            ocr_stamp_now();
                        } else {
                            g_ocr_ui.request_test = true;
                        }
                    }

                    ImU32 green = IM_COL32(52, 199, 89, 255);
                    ImU32 gray  = IM_COL32(142, 142, 147, 255);
                    const char* m_text = money_set ? "Money region set" : "Money region not set";
                    const char* l_text = level_set ? "Level region set" : "Level region not set";
                    ImVec2 p0 = ImGui::GetCursorScreenPos();
                    float w1 = Glass::StatusPillWidth(m_text, 28.0f);
                    Glass::StatusPill(m_text, money_set ? green : gray, 28.0f);
                    ImGui::SetCursorScreenPos(ImVec2(p0.x + w1 + 8.0f, p0.y));
                    Glass::StatusPill(l_text, level_set ? green : gray, 28.0f);
                    ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + 28.0f + 8.0f));
                }
                Glass::EndPanel();

                Glass::BeginPanel("LIVE VALUES");
                {
                    std::string money_txt = ocr_format_thousands(cfg->overlay_money);
                    std::string level_txt = ocr_format_thousands(cfg->overlay_level);
                    Glass::RowValue(Glass::Icon::Wallet, 0, "Money", money_txt.c_str());
                    Glass::RowValue(Glass::Icon::Star, 0, "Level", level_txt.c_str());
                    Glass::Note(Glass::Icon::InfoCircle,
                                "Shown on the session card while the macro runs. Earned counts from the first screen read of each session.", 0);
                }
                Glass::EndPanel();

                Glass::BeginPanel("CAPTURE REGIONS");
                {
                    char m_buf[96], l_buf[96];
                    if (money_set)
                        std::snprintf(m_buf, sizeof(m_buf), "%d x %d at %d, %d",
                                      cfg->overlay_money_w, cfg->overlay_money_h,
                                      cfg->overlay_money_x, cfg->overlay_money_y);
                    else
                        std::snprintf(m_buf, sizeof(m_buf), "Not configured");
                    if (level_set)
                        std::snprintf(l_buf, sizeof(l_buf), "%d x %d at %d, %d",
                                      cfg->overlay_level_w, cfg->overlay_level_h,
                                      cfg->overlay_level_x, cfg->overlay_level_y);
                    else
                        std::snprintf(l_buf, sizeof(l_buf), "Not configured");
                    Glass::RowValue(Glass::Icon::Wallet, 0, "Money region", m_buf);
                    Glass::RowValue(Glass::Icon::Star, 0, "Level region", l_buf);
                    Glass::Note(Glass::Icon::Crosshairs,
                                "The picker dims the screen and leaves two clear boxes. Drag a box to move it, or drag its handles to resize it. The background behind the text does not matter.", 0);
                }
                Glass::EndPanel();

                Glass::BeginPanel("LAST OCR READ");
                {
                    const bool engine_ok = g_screen_ocr.available();
                    const std::string engine_err = g_screen_ocr.engine_error();
                    const bool busy = g_screen_ocr.busy();
                    const char* state = "";
                    ImU32 state_col = IM_COL32(142, 142, 147, 255);
                    if (busy) {
                        state = "Reading...";
                        state_col = Glass::AccentColor();
                    } else if (!engine_ok && !engine_err.empty()) {
                        state = "OCR unavailable";
                        state_col = IM_COL32(255, 69, 58, 255);
                    } else if (!engine_ok) {
                        state = "Starting OCR...";
                    } else if (!g_ocr_ui.has_result) {
                        state = "Ready";
                        state_col = IM_COL32(52, 199, 89, 255);
                    } else if (g_ocr_ui.error.empty() && (g_ocr_ui.money_ok || g_ocr_ui.level_ok)) {
                        state = "Read complete";
                        state_col = IM_COL32(52, 199, 89, 255);
                    } else {
                        state = "Read failed";
                        state_col = IM_COL32(255, 149, 0, 255);
                    }
                    Glass::StatusPill(state, state_col, 28.0f);

                    if (!engine_ok && !engine_err.empty()) {
                        std::string err = ocr_preview(engine_err, 44);
                        Glass::RowValue(Glass::Icon::WarnTriangle, 0, "Engine", err.c_str());
                    } else if (g_ocr_ui.has_result) {
                        if (!g_ocr_ui.last_time.empty())
                            Glass::RowValue(Glass::Icon::Clock, 0, "Last read", g_ocr_ui.last_time.c_str());
                        std::string money_val = g_ocr_ui.money_ok ? ocr_format_thousands(g_ocr_ui.money)
                                                                  : std::string("Not detected");
                        std::string level_val = (g_ocr_ui.level_ok && g_ocr_ui.level > 0) ? ocr_format_thousands(g_ocr_ui.level)
                                                                                          : std::string("Not detected");
                        Glass::RowValue(Glass::Icon::Wallet, 0, "Money", money_val.c_str());
                        Glass::RowValue(Glass::Icon::Star, 0, "Level", level_val.c_str());
                        std::string m_raw = ocr_preview(g_ocr_ui.money_text, 38);
                        std::string l_raw = ocr_preview(g_ocr_ui.level_text, 38);
                        Glass::RowValue(Glass::Icon::FileLines, 0, "Money raw text", m_raw.c_str());
                        Glass::RowValue(Glass::Icon::FileLines, 0, "Level raw text", l_raw.c_str());
                        if (!g_ocr_ui.error.empty()) {
                            std::string err = ocr_preview(g_ocr_ui.error, 40);
                            Glass::RowValue(Glass::Icon::WarnTriangle, 0, "Detail", err.c_str());
                        }
                    } else {
                        Glass::Note(Glass::Icon::Eye,
                                    "Press Test OCR Now or start the macro to read the capture regions.", 0);
                    }
                    Glass::Note(Glass::Icon::Clock,
                                "While farming, Rift reads the regions after every kill and every 30 seconds. Earned starts at +0 from the first successful read of the session.", 0);
                }
                Glass::EndPanel();
            }
