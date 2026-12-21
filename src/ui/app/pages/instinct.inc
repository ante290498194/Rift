            else if (dispPage == 4) {
                bool instinct = g_ctx->config->instinct;
                int wait_time = g_ctx->config->instinct_wait_time;

                Glass::PageHeader(Glass::Icon::Eye, 0, "Instinct",
                                  "Drain Instinct dodges at Starter Island by hopping servers");

                Glass::BeginPanel("INSTINCT");
                if (Glass::RowToggle(Glass::Icon::Eye, 0,
                                     "Enable Instinct", &instinct)) {
                    g_ctx->config->instinct = instinct;
                    g_ctx->config->save();
                }
                if (Glass::StepperField("Wait Time", &wait_time, 1, 1, 600, "s")) {
                    if (wait_time < 1) wait_time = 1;
                    if (wait_time > 600) wait_time = 600;
                    g_ctx->config->instinct_wait_time = wait_time;
                    g_ctx->config->save();
                }
                Glass::Note(Glass::Icon::Clock,
                            "Time the macro waits after changing server before joining the new one.",
                            0);
                Glass::EndPanel();

                Glass::BeginPanel("INSTRUCTIONS");
                static const char* info[] = {
                    "- Set your navigation key in config tab",
                    "- Go to starter island in sea 1",
                    "- Start the macro",
                };
                Glass::BulletList(info, 3, Glass::Icon::CheckCircle, 0);
                Glass::EndPanel();
            }
