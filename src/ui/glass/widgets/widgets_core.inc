ImU32 SmoothCol(uint32_t id, uint32_t slot, ImU32 target, SpringStyle st = SpringStyle::Critical);

bool Button(const char* label, bool primary, ImVec2 size) {
    ImGuiID id = ImGui::GetID(label);
    ImFont* fnt = FontLabel();
    ImVec2 ts = fnt->CalcTextSizeA(15.5f, 99999.0f, 0.0f, label);
    if (size.x == 0) size.x = ts.x + 36.0f;
    if (size.y == 0) size.y = 42.0f;
    ImVec2 cur = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(label, size);
    bool hov = ImGui::IsItemHovered();
    bool act = ImGui::IsItemActive();
    bool clicked = ImGui::IsItemDeactivated() && ImGui::IsItemHovered();
    if (ImGui::IsItemActivated()) PlaySfx(primary ? Sfx::ButtonPrimary : Sfx::ButtonSecondary);
    Spring& sc = g->springs().Get((uint32_t)id, 1, SpringStyle::Bouncy, 1.0f);
    sc.target = act ? 0.96f : (hov ? 1.03f : 1.0f); sc.Tick(Dt());
    Spring& el = g->springs().Get((uint32_t)id, 2, SpringStyle::Critical, 1.0f);
    el.target = act ? 0.6f : (hov ? 1.55f : 1.0f); el.Tick(Dt());
    Spring& hv = g->springs().Get((uint32_t)id, 4, SpringStyle::Critical, 0.0f);
    hv.target = hov ? 1.0f : 0.0f; hv.Tick(Dt());
    float hl = Clampf(hv.x, 0.0f, 1.0f);
    float rad = std::min(size.y * 0.5f, 13.0f);
    float gel = 1.0f - sc.x;
    Primitive p;
    p.cx = cur.x + size.x * 0.5f; p.cy = cur.y + size.y * 0.5f;
    p.hw = size.x * 0.5f * sc.x * (1.0f + gel * 0.8f);
    p.hh = size.y * 0.5f * sc.x * (1.0f - gel * 0.5f);
    p.corner_radius = rad;
    p.fade = 1.0f; p.elevate = el.x;
    p.material = primary ? Material::Accent : Material::Thin;
    g->Submit(p);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGuiStorage* st = ImGui::GetStateStorage();
    ImGuiID rxk = id ^ 0x9001u, ryk = id ^ 0x9002u;
    Spring& rip = g->springs().Get((uint32_t)id, 3, SpringStyle::Critical, 1.0f);
    if (ImGui::IsItemActivated()) { ImVec2 mp = ImGui::GetIO().MousePos; st->SetFloat(rxk, mp.x); st->SetFloat(ryk, mp.y); rip.x = 0.0f; rip.v = 0.0f; }
    rip.target = 1.0f; rip.Tick(Dt());
    if (rip.x < 0.99f) {
        float rr = Clampf(rip.x, 0.0f, 1.0f);
        float maxR = sqrtf(size.x*size.x + size.y*size.y);
        ImVec2 rc(st->GetFloat(rxk, p.cx), st->GetFloat(ryk, p.cy));
        ImU32 base = primary ? OnAccentColor() : AccentCol();
        ImU32 col2 = WithAlpha(base, 70.0f / 255.0f * (1.0f - rr));
        dl->PushClipRect(ImVec2(cur.x, cur.y), ImVec2(cur.x + size.x, cur.y + size.y), true);
        dl->AddCircleFilled(rc, rr * maxR, col2);
        dl->PopClipRect();
    }
    if (!primary && hl > 0.01f)
        dl->AddRect(cur, ImVec2(cur.x + size.x, cur.y + size.y), WithAlpha(AccentCol(), 0.45f * hl), rad, 0, 1.5f);
    ImU32 colTarget = primary ? OnColor(AccentCol()) : (hov ? AccentCol() : kInk);
    ImU32 col = SmoothCol((uint32_t)id, 20, colTarget);
    dl->AddText(fnt, 15.5f, ImVec2(cur.x + (size.x - ts.x) * 0.5f, cur.y + (size.y - 15.5f) * 0.5f), col, label);
    return clicked;
}

bool Toggle(const char* label, bool* v) {
    const float w = 46.0f, h = 26.0f, pad = 3.0f;
    ImGui::PushID(label);
    ImVec2 cur = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##sw", ImVec2(w, h));
    bool active  = ImGui::IsItemActive();
    bool clicked = ImGui::IsItemDeactivated() && ImGui::IsItemHovered();
    if (ImGui::IsItemActivated()) PlaySfx(*v ? Sfx::ToggleOff : Sfx::ToggleOn);
    if (clicked) *v = !*v;
    ImGuiID id = ImGui::GetID("a");
    Spring& k = g->springs().Get((uint32_t)id, 2, SpringStyle::Critical, *v ? 1.0f : 0.0f);
    k.target = *v ? 1.0f : 0.0f; k.Tick(Dt());
    Spring& grab = g->springs().Get((uint32_t)id, 3, SpringStyle::Critical, 1.0f);
    grab.target = active ? 1.12f : 1.0f; grab.Tick(Dt());
    float kc = Clampf(k.x, 0.0f, 1.0f);
    Primitive track;
    track.cx = cur.x + w * 0.5f; track.cy = cur.y + h * 0.5f;
    track.hw = w * 0.5f; track.hh = h * 0.5f; track.corner_radius = h * 0.5f;
    track.fade = 1.0f; track.material = Material::Thin;
    g->Submit(track);
    Primitive on = track; on.material = Material::Accent; on.fade = kc;
    g->Submit(on);
    float knob_r = h * 0.5f - pad;
    float speed  = std::min(0.45f, std::fabs(k.v) * 0.06f);
    float grow   = grab.x;
    Spring& lag = g->springs().Get((uint32_t)id, 4, SpringStyle::Overdamped, kc);
    lag.target = kc; lag.Tick(Dt());
    float ky  = cur.y + h * 0.5f;
    float kxh = cur.x + h * 0.5f + (w - h) * kc;
    float kxt = cur.x + h * 0.5f + (w - h) * Clampf(lag.x, 0.0f, 1.0f);
    float khw = knob_r * (1.0f + speed) * grow, khh = knob_r * (1.0f - speed * 0.5f) * grow;
    if (std::fabs(kxh - kxt) > 2.0f) {
        SubmitBlob(kxh, ky, khw, khh, kxt, ky, khw * 0.82f, khh * 0.82f, std::min(khw, khh), 9.0f, 1.0f, Material::Knob);
    } else {
        Primitive knob;
        knob.cx = kxh; knob.cy = ky; knob.hw = khw; knob.hh = khh;
        knob.corner_radius = std::min(khw, khh); knob.fade = 1.0f; knob.material = Material::Knob;
        g->Submit(knob);
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* lf = FontBody();
    dl->AddText(lf, 15.5f, ImVec2(cur.x + w + 10.0f, cur.y + (h - 15.5f) * 0.5f), kInk, label);
    ImGui::PopID();
    return clicked;
}

bool Slider(const char* label, float* v, float vmin, float vmax, const char* fmt) {
    ImGui::PushID(label);
    const float row_h = 48.0f, knob_r = 9.0f, track_h = 6.0f;
    const float w = ImGui::CalcItemWidth();
    ImVec2 cur = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##sl", ImVec2(w, row_h));
    bool active = ImGui::IsItemActive();
    bool hov    = ImGui::IsItemHovered();
    if (ImGui::IsItemActivated())   PlaySfx(Sfx::SliderGrab);
    if (ImGui::IsItemDeactivated()) PlaySfx(Sfx::SliderRelease);
    ImGuiID gid = ImGui::GetID("g");
    float t = (vmax > vmin) ? (*v - vmin) / (vmax - vmin) : 0.0f;
    t = Clampf(t, 0.0f, 1.0f);
    float tx0 = cur.x + knob_r, travel = std::max(1.0f, w - 2.0f * knob_r);
    if (active) {
        float mx = ImGui::GetIO().MousePos.x;
        t = Clampf((mx - tx0) / travel, 0.0f, 1.0f);
        *v = vmin + t * (vmax - vmin);
    }
    ImGuiStorage* st = ImGui::GetStateStorage();
    ImGuiID tk = gid ^ 0x5A5Au;
    float tShown = st->GetFloat(tk, t);
    if (active) tShown = t;
    else { tShown += (t - tShown) * Clampf(Dt() * 18.0f, 0.0f, 1.0f); if (fabsf(tShown - t) < 0.0005f) tShown = t; }
    st->SetFloat(tk, tShown);
    Spring& grow = g->springs().Get((uint32_t)gid, 4, SpringStyle::Bouncy, 1.0f);
    grow.target = active ? 1.30f : (hov ? 1.10f : 1.0f); grow.Tick(Dt());
    float kr = knob_r * Clampf(grow.x, 0.5f, 1.6f);
    Spring& klag = g->springs().Get((uint32_t)gid, 5, SpringStyle::Overdamped, tShown);
    klag.stiffness = 1980.0f; klag.damping = 142.39f;
    klag.target = tShown; klag.Tick(Dt());
    float kx = tx0 + travel * tShown;
    float kxLag = tx0 + travel * Clampf(klag.x, 0.0f, 1.0f);
    float cy = cur.y + 36.0f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImU32 acc = AccentCol();
    ImFont* lf = FontLabel();
    dl->AddText(lf, 15.5f, ImVec2(cur.x + 1.0f, cur.y + (20.0f - 15.5f) * 0.5f), kInk, label);
    char buf[64]; std::snprintf(buf, sizeof(buf), fmt ? fmt : "%.2f", *v);
    ImFont* cf = FontCaption();
    ImVec2 vts = cf->CalcTextSizeA(13.0f, 99999.0f, 0.0f, buf);
    float pw = vts.x + 16.0f;
    ImVec2 pmin(cur.x + w - pw, cur.y), pmax(cur.x + w, cur.y + 20.0f);
    dl->AddRectFilled(pmin, pmax, WithAlpha(acc, 0.15f), 10.0f);
    dl->AddRect(pmin, pmax, WithAlpha(acc, 0.34f), 10.0f, 0, 1.0f);
    dl->AddText(cf, 13.0f, ImVec2(pmin.x + 8.0f, cur.y + (20.0f - 13.0f) * 0.5f), MixColor(acc, kInk, 0.28f), buf);
    ImU32 trackBg = (g_appearance == 1) ? IM_COL32(20, 22, 30, 26) : IM_COL32(255, 255, 255, 28);
    dl->AddRectFilled(ImVec2(cur.x, cy - track_h * 0.5f), ImVec2(cur.x + w, cy + track_h * 0.5f), trackBg, 3.0f);
    if (kx > cur.x + track_h)
        dl->AddRectFilled(ImVec2(cur.x, cy - track_h * 0.5f), ImVec2(kx, cy + track_h * 0.5f), acc, 3.0f);
    ImU32 knobCol = (g_appearance == 1) ? IM_COL32(255, 255, 255, 255) : IM_COL32(244, 246, 252, 255);
    if (active && std::fabs(kx - kxLag) > 2.5f) {
        float lr = kr * 0.86f;
        dl->AddLine(ImVec2(kxLag, cy), ImVec2(kx, cy), knobCol, lr * 2.0f);
        dl->AddCircleFilled(ImVec2(kxLag, cy), lr, knobCol, 24);
        dl->AddCircle(ImVec2(kxLag, cy), lr, WithAlpha(acc, 0.45f), 24, 1.2f);
    }
    int shA = (g_appearance == 1) ? 42 : 84;
    dl->AddCircleFilled(ImVec2(kx, cy + 2.0f), kr + 0.5f, IM_COL32(0, 0, 0, shA), 26);
    dl->AddCircleFilled(ImVec2(kx, cy + 0.5f), kr + 0.5f, IM_COL32(0, 0, 0, shA), 26);
    dl->AddCircleFilled(ImVec2(kx, cy), kr, knobCol, 28);
    dl->AddCircle(ImVec2(kx, cy), kr + 1.0f, WithAlpha(acc, active ? 0.85f : (hov ? 0.60f : 0.32f)), 28, 1.5f);
    ImGui::PopID();
    return active;
}

ImU32 SmoothCol(uint32_t id, uint32_t slot, ImU32 target, SpringStyle st) {
    float tr = (float)((target >> IM_COL32_R_SHIFT) & 0xFF);
    float tg = (float)((target >> IM_COL32_G_SHIFT) & 0xFF);
    float tb = (float)((target >> IM_COL32_B_SHIFT) & 0xFF);
    float ta = (float)((target >> IM_COL32_A_SHIFT) & 0xFF);
    Spring& sr = g->springs().Get(id, slot+0, st, tr); sr.target = tr; sr.Tick(Dt());
    Spring& sg = g->springs().Get(id, slot+1, st, tg); sg.target = tg; sg.Tick(Dt());
    Spring& sb = g->springs().Get(id, slot+2, st, tb); sb.target = tb; sb.Tick(Dt());
    Spring& sa = g->springs().Get(id, slot+3, st, ta); sa.target = ta; sa.Tick(Dt());
    auto cl = [](float v){ int x = (int)(v + 0.5f); return x < 0 ? 0 : (x > 255 ? 255 : x); };
    return IM_COL32(cl(sr.x), cl(sg.x), cl(sb.x), cl(sa.x));
}

static void DrawSpark(ImDrawList* dl, ImVec2 c, float s, ImU32 col) {
    float a = ((col >> IM_COL32_A_SHIFT) & 0xFF) / 255.0f;
    ImU32 soft = (col & ~IM_COL32_A_MASK) | ((ImU32)(38.0f * a) << IM_COL32_A_SHIFT);
    ImU32 ray  = (col & ~IM_COL32_A_MASK) | ((ImU32)(150.0f * a) << IM_COL32_A_SHIFT);
    auto dia = [&](float dx, float dy, float L, float Wd, ImU32 cc){ float px=-dy, py=dx; ImVec2 q[4]={ ImVec2(c.x+dx*L,c.y+dy*L), ImVec2(c.x+px*Wd,c.y+py*Wd), ImVec2(c.x-dx*L,c.y-dy*L), ImVec2(c.x-px*Wd,c.y-py*Wd) }; dl->AddConvexPolyFilled(q,4,cc); };
    dia(0.0f,1.0f, s*0.62f, s*0.20f, soft); dia(1.0f,0.0f, s*0.62f, s*0.20f, soft);
    const float d=0.70710678f; dia(d,d, s*0.34f, s*0.07f, ray); dia(-d,d, s*0.34f, s*0.07f, ray);
    dia(0.0f,1.0f, s*0.50f, s*0.13f, col); dia(1.0f,0.0f, s*0.50f, s*0.13f, col);
    dl->AddCircleFilled(c, s*0.10f, col, 16);
}
void DrawIcon(ImDrawList* dl, Icon ic, ImVec2 c, float s, ImU32 col, float th) {
    s *= g_ui; th *= g_ui;
    if (ic == Icon::Spark) { DrawSpark(dl, c, s, col); return; }
    {
        ImFont* fnt = IconIsBrand(ic) ? g_icon_font_brands : g_icon_font;
        unsigned cp = IconCodepoint(ic);
        if (fnt && cp) {
            char u[4] = { (char)(0xE0 | (cp >> 12)), (char)(0x80 | ((cp >> 6) & 0x3F)), (char)(0x80 | (cp & 0x3F)), 0 };
            float fs = s * 1.15f;
            ImVec2 ts = fnt->CalcTextSizeA(fs, 99999.0f, 0.0f, u);
            ImVec2 p(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f);
            float ca = ((col >> IM_COL32_A_SHIFT) & 0xFF) / 255.0f;
            dl->AddText(fnt, fs, ImVec2(p.x,        p.y + 1.5f), IM_COL32(0, 0, 0, (int)(64 * ca)),       u);
            dl->AddText(fnt, fs, ImVec2(p.x,        p.y - 1.0f), IM_COL32(255, 255, 255, (int)(30 * ca)), u);
            dl->AddText(fnt, fs, p, col, u);
            return;
        }
    }
    const float r = s * 0.5f;
    const float W = IM_COL32_WHITE == col ? th : th;
    switch (ic) {
    case Icon::Wifi: {
        ImVec2 o(c.x, c.y + r * 0.45f);
        for (int i = 0; i < 3; ++i) { dl->PathArcTo(o, r * (0.42f + 0.28f * i), -2.356f, -0.785f, 18); dl->PathStroke(col, 0, th); }
        dl->AddCircleFilled(o, th * 0.95f, col);
    } break;
    case Icon::Bluetooth: {
        float h = r * 0.9f, w = r * 0.5f;
        ImVec2 A(c.x, c.y - h), B(c.x, c.y + h), P(c.x + w, c.y - h * 0.5f), Q(c.x + w, c.y + h * 0.5f);
        ImVec2 M(c.x - w, c.y + h * 0.5f), N(c.x - w, c.y - h * 0.5f);
        dl->AddLine(A, B, col, th); dl->AddLine(A, Q, col, th); dl->AddLine(Q, N, col, th);
        dl->AddLine(B, P, col, th); dl->AddLine(P, M, col, th);
    } break;
    case Icon::Bolt: {
        dl->PathLineTo(ImVec2(c.x + r * 0.25f, c.y - r));
        dl->PathLineTo(ImVec2(c.x - r * 0.35f, c.y + r * 0.1f));
        dl->PathLineTo(ImVec2(c.x + r * 0.05f, c.y + r * 0.1f));
        dl->PathLineTo(ImVec2(c.x - r * 0.25f, c.y + r));
        dl->PathLineTo(ImVec2(c.x + r * 0.4f, c.y - r * 0.15f));
        dl->PathLineTo(ImVec2(c.x - r * 0.02f, c.y - r * 0.15f));
        dl->PathFillConcave(col);
    } break;
    case Icon::Sun: {
        dl->AddCircle(c, r * 0.42f, col, 18, th);
        for (int k = 0; k < 8; ++k) { float a = k * (kPI / 4.0f); ImVec2 d(cosf(a), sinf(a));
            dl->AddLine(ImVec2(c.x + d.x * r * 0.62f, c.y + d.y * r * 0.62f), ImVec2(c.x + d.x * r * 0.95f, c.y + d.y * r * 0.95f), col, th); }
    } break;
    case Icon::Speaker: {
        dl->AddLine(ImVec2(c.x - r * 0.7f, c.y - r * 0.28f), ImVec2(c.x - r * 0.7f, c.y + r * 0.28f), col, th);
        dl->PathLineTo(ImVec2(c.x - r * 0.7f, c.y - r * 0.28f)); dl->PathLineTo(ImVec2(c.x - r * 0.3f, c.y - r * 0.28f));
        dl->PathLineTo(ImVec2(c.x + r * 0.1f, c.y - r * 0.62f)); dl->PathLineTo(ImVec2(c.x + r * 0.1f, c.y + r * 0.62f));
        dl->PathLineTo(ImVec2(c.x - r * 0.3f, c.y + r * 0.28f)); dl->PathLineTo(ImVec2(c.x - r * 0.7f, c.y + r * 0.28f));
        dl->PathStroke(col, ImDrawFlags_Closed, th);
        dl->PathArcTo(ImVec2(c.x + r * 0.1f, c.y), r * 0.5f, -1.0f, 1.0f, 12); dl->PathStroke(col, 0, th);
        dl->PathArcTo(ImVec2(c.x + r * 0.1f, c.y), r * 0.8f, -0.9f, 0.9f, 12); dl->PathStroke(col, 0, th);
    } break;
    case Icon::Bell: {
        ImVec2 L(c.x - r * 0.55f, c.y + r * 0.4f), R(c.x + r * 0.55f, c.y + r * 0.4f), T(c.x, c.y - r * 0.65f);
        dl->PathLineTo(L);
        dl->PathBezierQuadraticCurveTo(ImVec2(c.x - r * 0.5f, c.y - r * 0.45f), T, 12);
        dl->PathBezierQuadraticCurveTo(ImVec2(c.x + r * 0.5f, c.y - r * 0.45f), R, 12);
        dl->PathStroke(col, 0, th);
        dl->AddLine(L, R, col, th);
        dl->AddCircleFilled(T, th * 0.8f, col);
        dl->AddCircleFilled(ImVec2(c.x, c.y + r * 0.62f), th * 0.9f, col);
    } break;
    case Icon::Moon: {
        dl->PathArcTo(c, r * 0.75f, kPI * 0.42f, kPI * 1.62f, 22); dl->PathStroke(col, 0, th * 1.25f);
    } break;
    case Icon::Display: {
        dl->AddRect(ImVec2(c.x - r * 0.85f, c.y - r * 0.7f), ImVec2(c.x + r * 0.85f, c.y + r * 0.42f), col, 3.0f, 0, th);
        dl->AddLine(ImVec2(c.x, c.y + r * 0.42f), ImVec2(c.x, c.y + r * 0.72f), col, th);
        dl->AddLine(ImVec2(c.x - r * 0.4f, c.y + r * 0.8f), ImVec2(c.x + r * 0.4f, c.y + r * 0.8f), col, th);
    } break;
    case Icon::Palette: {
        dl->AddCircle(c, r * 0.82f, col, 22, th);
        dl->AddCircleFilled(ImVec2(c.x - r * 0.32f, c.y - r * 0.3f), th * 1.05f, col);
        dl->AddCircleFilled(ImVec2(c.x + r * 0.36f, c.y - r * 0.12f), th * 1.05f, col);
        dl->AddCircleFilled(ImVec2(c.x + r * 0.05f, c.y + r * 0.38f), th * 1.05f, col);
    } break;
    case Icon::Person: {
        dl->AddCircleFilled(ImVec2(c.x, c.y - r * 0.4f), r * 0.32f, col);
        dl->PathArcTo(ImVec2(c.x, c.y + r * 1.0f), r * 0.62f, kPI * 1.18f, kPI * 1.82f, 18); dl->PathStroke(col, 0, th * 1.7f);
    } break;
    case Icon::Lock: {
        dl->AddRectFilled(ImVec2(c.x - r * 0.55f, c.y - r * 0.05f), ImVec2(c.x + r * 0.55f, c.y + r * 0.6f), col, 3.0f);
        dl->PathArcTo(ImVec2(c.x, c.y - r * 0.05f), r * 0.36f, kPI, kPI * 2.0f, 14); dl->PathStroke(col, 0, th);
    } break;
    case Icon::Gear: {
        for (int k = 0; k < 8; ++k) { float a = k * (kPI / 4.0f); ImVec2 d(cosf(a), sinf(a));
            dl->AddLine(ImVec2(c.x + d.x * r * 0.45f, c.y + d.y * r * 0.45f), ImVec2(c.x + d.x * r * 0.85f, c.y + d.y * r * 0.85f), col, th * 1.5f); }
        dl->AddCircleFilled(c, r * 0.5f, col); dl->AddCircleFilled(c, r * 0.2f, IM_COL32(0, 0, 0, 0));
        dl->AddCircle(c, r * 0.5f, col, 20, th);
    } break;
    case Icon::Search: {
        ImVec2 sc(c.x - r * 0.12f, c.y - r * 0.12f);
        dl->AddCircle(sc, r * 0.5f, col, 18, th);
        dl->AddLine(ImVec2(sc.x + r * 0.38f, sc.y + r * 0.38f), ImVec2(c.x + r * 0.75f, c.y + r * 0.75f), col, th * 1.3f);
    } break;
    case Icon::Star: {
        ImVec2 p[10];
        for (int k = 0; k < 10; ++k) { float a = -kPI * 0.5f + k * (kPI / 5.0f); float rr = (k & 1) ? r * 0.42f : r * 0.95f;
            p[k] = ImVec2(c.x + cosf(a) * rr, c.y + sinf(a) * rr); }
        for (int k = 0; k < 10; ++k) dl->PathLineTo(p[k]);
        dl->PathStroke(col, ImDrawFlags_Closed, th);
    } break;
    case Icon::Cloud: {
        dl->AddCircleFilled(ImVec2(c.x - r * 0.35f, c.y + r * 0.1f), r * 0.38f, col);
        dl->AddCircleFilled(ImVec2(c.x + r * 0.3f, c.y + r * 0.1f), r * 0.34f, col);
        dl->AddCircleFilled(ImVec2(c.x - r * 0.02f, c.y - r * 0.2f), r * 0.46f, col);
        dl->AddRectFilled(ImVec2(c.x - r * 0.7f, c.y + r * 0.1f), ImVec2(c.x + r * 0.62f, c.y + r * 0.5f), col, 4.0f);
    } break;
    case Icon::Heart: {
        dl->AddCircleFilled(ImVec2(c.x - r * 0.32f, c.y - r * 0.18f), r * 0.4f, col);
        dl->AddCircleFilled(ImVec2(c.x + r * 0.32f, c.y - r * 0.18f), r * 0.4f, col);
        dl->PathLineTo(ImVec2(c.x - r * 0.66f, c.y + r * 0.02f));
        dl->PathLineTo(ImVec2(c.x + r * 0.66f, c.y + r * 0.02f));
        dl->PathLineTo(ImVec2(c.x, c.y + r * 0.78f));
        dl->PathFillConvex(col);
    } break;
    case Icon::Airplane: {
        dl->PathLineTo(ImVec2(c.x, c.y - r));
        dl->PathLineTo(ImVec2(c.x + r * 0.18f, c.y - r * 0.55f));
        dl->PathLineTo(ImVec2(c.x + r * 0.9f, c.y + r * 0.1f));
        dl->PathLineTo(ImVec2(c.x + r * 0.18f, c.y - r * 0.05f));
        dl->PathLineTo(ImVec2(c.x + r * 0.12f, c.y + r * 0.55f));
        dl->PathLineTo(ImVec2(c.x + r * 0.42f, c.y + r * 0.85f));
        dl->PathLineTo(ImVec2(c.x, c.y + r * 0.6f));
        dl->PathLineTo(ImVec2(c.x - r * 0.42f, c.y + r * 0.85f));
        dl->PathLineTo(ImVec2(c.x - r * 0.12f, c.y + r * 0.55f));
        dl->PathLineTo(ImVec2(c.x - r * 0.18f, c.y - r * 0.05f));
        dl->PathLineTo(ImVec2(c.x - r * 0.9f, c.y + r * 0.1f));
        dl->PathLineTo(ImVec2(c.x - r * 0.18f, c.y - r * 0.55f));
        dl->PathStroke(col, ImDrawFlags_Closed, th);
    } break;
    case Icon::Check: {
        dl->AddLine(ImVec2(c.x - r * 0.5f, c.y), ImVec2(c.x - r * 0.1f, c.y + r * 0.45f), col, th * 1.3f);
        dl->AddLine(ImVec2(c.x - r * 0.1f, c.y + r * 0.45f), ImVec2(c.x + r * 0.55f, c.y - r * 0.45f), col, th * 1.3f);
    } break;
    case Icon::ChevronR: {
        dl->AddLine(ImVec2(c.x - r * 0.2f, c.y - r * 0.45f), ImVec2(c.x + r * 0.25f, c.y), col, th);
        dl->AddLine(ImVec2(c.x + r * 0.25f, c.y), ImVec2(c.x - r * 0.2f, c.y + r * 0.45f), col, th);
    } break;
    default: break;
    }
    (void)W;
}

static inline ImU32 TileBase(ImU32 tile) { return tile ? tile : AccentCol(); }
static inline ImU32 TileFill(ImU32 tile) {
    ImU32 c = MixColor(TileBase(tile), IM_COL32(255, 255, 255, 255), 0.04f);
    if (g_appearance == 1) c = MixColor(c, IM_COL32(22, 24, 32, 255), 0.16f);
    return (c & 0x00FFFFFFu) | (255u << 24);
}
static inline ImU32 TileBorder(ImU32 tile) {
    ImU32 c = (g_appearance == 1) ? MixColor(TileBase(tile), IM_COL32(20, 22, 30, 255), 0.22f)
                                  : MixColor(TileBase(tile), IM_COL32(255, 255, 255, 255), 0.20f);
    return WithAlpha(c, 0.40f);
}
static inline ImU32 TileIcon(ImU32 tile) {
    ImU32 c = TileBase(tile);
    if (g_appearance == 1) c = MixColor(c, IM_COL32(20, 22, 30, 255), 0.16f);
    return (c & 0x00FFFFFFu) | (255u << 24);
}
static inline ImU32 LineSoft(float a) {
    if (a < 0.0f) a = 0.0f; else if (a > 1.0f) a = 1.0f;
    return (g_appearance == 1) ? IM_COL32(20, 22, 30, (int)(255.0f * a + 0.5f))
                               : IM_COL32(255, 255, 255, (int)(255.0f * a + 0.5f));
}
static inline ImU32 HoverTint(float lift) {
    lift = Clampf(lift, 0.0f, 1.0f);
    return (g_appearance == 1) ? IM_COL32(20, 22, 30, (int)(22.0f * lift + 0.5f))
                               : IM_COL32(255, 255, 255, (int)(20.0f * lift + 0.5f));
}

static float WrapDraw(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, float maxW, ImU32 col, const char* text, float lineH) {
    if (!font) font = ImGui::GetFont();
    if (!text || !*text) return 0.0f;
    if (maxW < 4.0f) maxW = 4.0f;
    int lines = 0;
    const char* p = text;
    for (;;) {
        const char* paraEnd = p;
        while (*paraEnd && *paraEnd != '\n') ++paraEnd;
        if (p == paraEnd) {
            ++lines;
        } else {
            const char* s = p;
            while (s < paraEnd) {
                while (s < paraEnd && (*s == ' ' || *s == '\t')) ++s;
                if (s >= paraEnd) break;
                const char* lineStart = s;
                const char* lineEnd = s;
                const char* q = s;
                while (q < paraEnd) {
                    const char* ws = q;
                    while (q < paraEnd && *q != ' ' && *q != '\t') ++q;
                    const char* we = q;
                    if (we == ws) { ++q; continue; }
                    float w = font->CalcTextSizeA(size, 99999.0f, 0.0f, lineStart, we).x;
                    if (lineEnd != lineStart && w > maxW) break;
                    if (lineEnd == lineStart && w > maxW) {
                        const char* cut = ws;
                        const char* c = ws;
                        while (c < we) {
                            const char* n = c + 1;
                            while (n < we && ((unsigned char)*n & 0xC0) == 0x80) ++n;
                            float cw = font->CalcTextSizeA(size, 99999.0f, 0.0f, ws, n).x;
                            if (cw > maxW && cut > ws) break;
                            cut = n; c = n;
                        }
                        lineEnd = cut;
                        break;
                    }
                    lineEnd = we;
                    while (q < paraEnd && (*q == ' ' || *q == '\t')) ++q;
                }
                if (lineEnd == lineStart) lineEnd = lineStart + 1;
                if (dl) dl->AddText(font, size, ImVec2(pos.x, pos.y + lines * lineH), col, lineStart, lineEnd);
                ++lines;
                s = lineEnd;
                while (s < paraEnd && (*s == ' ' || *s == '\t')) ++s;
            }
        }
        if (!*paraEnd) break;
        p = paraEnd + 1;
        if (!*p) break;
    }
    return (float)lines * lineH;
}

void PageHeader(Icon ic, ImU32 tint, const char* title, const char* subtitle) {
    float w = ImGui::GetContentRegionAvail().x;
    ImVec2 cur = ImGui::GetCursorScreenPos();
    const float h = 72.0f;
    Primitive p; p.cx = cur.x + w * 0.5f; p.cy = cur.y + h * 0.5f; p.hw = w * 0.5f; p.hh = h * 0.5f;
    p.corner_radius = 18.0f; p.fade = 1.0f; p.elevate = 1.25f; p.material = Material::Thin;
    g->Submit(p);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImU32 base = TileBase(tint);
    dl->AddLine(ImVec2(cur.x + 16.0f, cur.y + 1.2f), ImVec2(cur.x + w - 16.0f, cur.y + 1.2f), LineSoft(0.09f), 1.0f);
    int shA = (g_appearance == 1) ? 24 : 54;
    ImVec2 tp(cur.x + 16.0f, cur.y + 12.0f);
    ImVec2 tq(tp.x + 48.0f, tp.y + 48.0f);
    dl->AddRectFilled(ImVec2(tp.x + 2.0f, tp.y + 4.0f), ImVec2(tq.x + 2.0f, tq.y + 4.0f), IM_COL32(0, 0, 0, shA), 14.0f);
    dl->AddRectFilled(tp, tq, TileFill(tint), 14.0f);
    dl->AddRectFilled(ImVec2(tp.x + 1.5f, tp.y + 1.5f), ImVec2(tq.x - 1.5f, tp.y + 21.0f), IM_COL32(255, 255, 255, 24), 12.5f);
    dl->AddRect(tp, tq, TileBorder(tint), 14.0f, 0, 1.0f);
    DrawIcon(dl, ic, ImVec2(tp.x + 24.0f, tp.y + 24.0f), 22.0f, OnColor(base), 2.1f);
    dl->AddText(FontDisplay(), 24.0f, ImVec2(cur.x + 80.0f, cur.y + 10.0f), kInk, title ? title : "");
    if (subtitle && *subtitle)
        dl->AddText(FontSmall(), 13.5f, ImVec2(cur.x + 81.0f, cur.y + 42.0f), kInkSoft, subtitle);
    ImGui::Dummy(ImVec2(w, h));
    ImGui::SetCursorScreenPos(ImVec2(cur.x, cur.y + h + 4.0f));
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
}

void FieldLabel(const char* text, const char* hint) {
    float w = ImGui::GetContentRegionAvail().x;
    ImVec2 cur = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddText(FontLabel(), 15.5f, ImVec2(cur.x + 1.0f, cur.y), kInk, text ? text : "");
    if (hint && *hint) {
        ImFont* sf = FontSmall();
        ImVec2 hs = sf->CalcTextSizeA(13.0f, 99999.0f, 0.0f, hint);
        dl->AddText(sf, 13.0f, ImVec2(cur.x + w - hs.x, cur.y + 2.5f), kInkSoft, hint);
    }
    ImGui::Dummy(ImVec2(w, 20.5f));
}

void Note(Icon ic, const char* text, ImU32 tint, float width) {
    float w = width > 0.0f ? width : ImGui::GetContentRegionAvail().x;
    ImVec2 cur = ImGui::GetCursorScreenPos();
    ImU32 col = tint ? tint : AccentCol();
    ImFont* sf = FontSmall();
    float tw = std::max(20.0f, w - 66.0f);
    float th = WrapDraw(nullptr, sf, 13.0f, ImVec2(cur.x + 46.0f, cur.y), tw, kInk, text, 18.0f);
    float boxH = std::max(40.0f, th + 20.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(cur, ImVec2(cur.x + w, cur.y + boxH), WithAlpha(col, g_appearance == 1 ? 0.10f : 0.08f), 12.0f);
    dl->AddRect(cur, ImVec2(cur.x + w, cur.y + boxH), WithAlpha(col, 0.24f), 12.0f, 0, 1.0f);
    DrawIcon(dl, ic, ImVec2(cur.x + 28.0f, cur.y + boxH * 0.5f), 16.0f, col, 1.8f);
    WrapDraw(dl, sf, 13.0f, ImVec2(cur.x + 46.0f, cur.y + (boxH - th) * 0.5f), tw, MixColor(kInkSoft, kInk, 0.45f), text, 18.0f);
    ImGui::Dummy(ImVec2(w, boxH + 4.0f));
}

float BulletListInColumn(float x, float y, float width, const char* const* lines, int count, Icon ic, ImU32 tint) {
    ImU32 col = tint ? tint : AccentCol();
    ImFont* bf = FontBody();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float cy = y;
    float maxW = std::max(20.0f, width - 32.0f);
    ImU32 tcol = MixColor(kInkSoft, kInk, 0.66f);
    for (int i = 0; i < count; ++i) {
        const char* t = lines[i];
        if (!t || !*t) continue;
        float th = WrapDraw(nullptr, bf, 15.5f, ImVec2(x + 30.0f, cy), maxW, kInk, t, 22.0f);
        DrawIcon(dl, ic, ImVec2(x + 10.0f, cy + 11.0f), 16.0f, col, 1.9f);
        WrapDraw(dl, bf, 15.5f, ImVec2(x + 30.0f, cy), maxW, tcol, t, 22.0f);
        cy += th + 8.0f;
    }
    float total = cy - y;
    if (total > 0.0f) total -= 8.0f;
    return total;
}

void BulletList(const char* const* lines, int count, Icon ic, ImU32 tint) {
    float w = ImGui::GetContentRegionAvail().x;
    ImVec2 cur = ImGui::GetCursorScreenPos();
    float total = BulletListInColumn(cur.x, cur.y, w, lines, count, ic, tint);
    ImGui::Dummy(ImVec2(w, total + 2.0f));
}

bool StepperField(const char* label, int* v, int step, int vmin, int vmax, const char* suffix) {
    ImGui::PushID(label);
    FieldLabel(label);
    float w = ImGui::GetContentRegionAvail().x;
    ImVec2 cur = ImGui::GetCursorScreenPos();
    const float bh = 44.0f, btn = 44.0f, gap = 8.0f;
    float fw = std::max(40.0f, w - 104.0f);
    ImGui::SetCursorScreenPos(cur);
    ImGui::InvisibleButton("##minus", ImVec2(btn, bh));
    bool hovM = ImGui::IsItemHovered(), actM = ImGui::IsItemActive();
    bool dec = ImGui::IsItemDeactivated() && ImGui::IsItemHovered();
    if (ImGui::IsItemActivated()) PlaySfx(Sfx::StepperDown);
    ImGuiID idM = ImGui::GetID("##minus");
    Spring& liftM = g->springs().Get((uint32_t)idM, 20, SpringStyle::Critical, 0.0f);
    liftM.target = (hovM || actM) ? 1.0f : 0.0f; liftM.Tick(Dt());
    ImVec2 pp(cur.x + w - btn, cur.y);
    ImGui::SetCursorScreenPos(pp);
    ImGui::InvisibleButton("##plus", ImVec2(btn, bh));
    bool hovP = ImGui::IsItemHovered(), actP = ImGui::IsItemActive();
    bool inc = ImGui::IsItemDeactivated() && ImGui::IsItemHovered();
    if (ImGui::IsItemActivated()) PlaySfx(Sfx::StepperUp);
    ImGuiID idP = ImGui::GetID("##plus");
    Spring& liftP = g->springs().Get((uint32_t)idP, 20, SpringStyle::Critical, 0.0f);
    liftP.target = (hovP || actP) ? 1.0f : 0.0f; liftP.Tick(Dt());
    auto submitThin = [&](float x, float y, float sw, float sh, float rad) {
        Primitive p; p.cx = x + sw * 0.5f; p.cy = y + sh * 0.5f; p.hw = sw * 0.5f; p.hh = sh * 0.5f;
        p.corner_radius = rad; p.fade = 1.0f; p.material = Material::Thin; g->Submit(p);
    };
    submitThin(cur.x, cur.y, btn, bh, 12.0f);
    submitThin(cur.x + btn + gap, cur.y, fw, bh, 12.0f);
    submitThin(cur.x + w - btn, cur.y, btn, bh, 12.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float lM = Clampf(liftM.x, 0.0f, 1.0f), lP = Clampf(liftP.x, 0.0f, 1.0f);
    ImU32 acc = AccentCol();
    if (lM > 0.01f) {
        dl->AddRectFilled(cur, ImVec2(cur.x + btn, cur.y + bh), WithAlpha(acc, 0.14f * lM), 12.0f);
        dl->AddRect(cur, ImVec2(cur.x + btn, cur.y + bh), WithAlpha(acc, 0.42f * lM), 12.0f, 0, 1.0f);
    }
    if (lP > 0.01f) {
        dl->AddRectFilled(pp, ImVec2(pp.x + btn, pp.y + bh), WithAlpha(acc, 0.14f * lP), 12.0f);
        dl->AddRect(pp, ImVec2(pp.x + btn, pp.y + bh), WithAlpha(acc, 0.42f * lP), 12.0f, 0, 1.0f);
    }
    DrawIcon(dl, Icon::Minus, ImVec2(cur.x + btn * 0.5f, cur.y + bh * 0.5f), 16.0f, MixColor(kInkSoft, acc, lM), 2.0f);
    DrawIcon(dl, Icon::Plus, ImVec2(pp.x + btn * 0.5f, pp.y + bh * 0.5f), 16.0f, MixColor(kInkSoft, acc, lP), 2.0f);
    char buf[32]; std::snprintf(buf, sizeof(buf), "%d", *v);
    ImFont* lf = FontLabel(); ImFont* sf = FontSmall();
    ImVec2 vs = lf->CalcTextSizeA(15.5f, 99999.0f, 0.0f, buf);
    float sw = 0.0f;
    if (suffix && *suffix) { ImVec2 ss = sf->CalcTextSizeA(13.0f, 99999.0f, 0.0f, suffix); sw = 6.0f + ss.x; }
    float vx = cur.x + btn + gap + fw * 0.5f - (vs.x + sw) * 0.5f;
    dl->AddText(lf, 15.5f, ImVec2(vx, cur.y + (bh - 15.5f) * 0.5f), kInk, buf);
    if (suffix && *suffix)
        dl->AddText(sf, 13.0f, ImVec2(vx + vs.x + 6.0f, cur.y + (bh - 13.0f) * 0.5f + 1.0f), kInkSoft, suffix);
    bool changed = false;
    if (dec) { int nv = *v - step; if (nv < vmin) nv = vmin; if (nv != *v) { *v = nv; changed = true; } }
    if (inc) { int nv = *v + step; if (nv > vmax) nv = vmax; if (nv != *v) { *v = nv; changed = true; } }
    ImGui::SetCursorScreenPos(ImVec2(cur.x, cur.y + bh));
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
    ImGui::PopID();
    return changed;
}

bool RowToggle(Icon ic, ImU32 tile, const char* label, bool* v, float width) {
    ImGui::PushID(label);
    const float rowh = 48.0f, tsz = 32.0f, sw = 44.0f, sh = 26.0f, pad = 3.0f;
    float avail = ImGui::GetContentRegionAvail().x;
    float rowW = width > 0.0f ? width : avail;
    ImVec2 cur = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##row", ImVec2(rowW, rowh));
    ImGuiID id = ImGui::GetID("##row");
    bool hov = ImGui::IsItemHovered();
    bool act = ImGui::IsItemActive();
    bool clicked = ImGui::IsItemDeactivated() && ImGui::IsItemHovered();
    if (ImGui::IsItemActivated()) PlaySfx(*v ? Sfx::ToggleOff : Sfx::ToggleOn);
    if (clicked) *v = !*v;
    Spring& lif = g->springs().Get((uint32_t)id, 20, SpringStyle::Critical, 0.0f);
    lif.target = (hov || act) ? 1.0f : 0.0f; lif.Tick(Dt());
    Spring& tsc = g->springs().Get((uint32_t)id, 22, SpringStyle::Bouncy, 1.0f);
    tsc.target = act ? 0.90f : (hov ? 1.045f : 1.0f); tsc.Tick(Dt());
    float lift = Clampf(lif.x, 0.0f, 1.0f);
    float ts = Clampf(tsc.x, 0.82f, 1.15f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImU32 base = TileBase(tile);
    if (lift > 0.01f) {
        ImVec2 a(cur.x + 2.0f, cur.y + 1.0f), b(cur.x + rowW - 1.0f, cur.y + rowh - 1.0f);
        dl->AddRectFilled(a, b, HoverTint(lift), 12.0f);
        dl->AddRect(a, b, WithAlpha(base, 0.22f * lift), 12.0f, 0, 1.0f);
    }
    float swX = cur.x + rowW - sw - 10.0f, swY = cur.y + (rowh - sh) * 0.5f;
    {
        ImVec2 tc(cur.x + 8.0f + tsz * 0.5f, cur.y + rowh * 0.5f);
        float hs = tsz * 0.5f * ts;
        dl->AddRectFilled(ImVec2(tc.x - hs + 0.5f, tc.y - hs + 2.5f), ImVec2(tc.x + hs + 0.5f, tc.y + hs + 2.5f),
                          IM_COL32(0, 0, 0, g_appearance == 1 ? 26 : 46), 10.0f * ts);
        dl->AddRectFilled(ImVec2(tc.x - hs, tc.y - hs), ImVec2(tc.x + hs, tc.y + hs), TileFill(tile), 10.0f * ts);
        dl->AddLine(ImVec2(tc.x - hs + 3.0f, tc.y - hs + 1.2f), ImVec2(tc.x + hs - 3.0f, tc.y - hs + 1.2f),
                    IM_COL32(255, 255, 255, g_appearance == 1 ? 70 : 24), 1.0f);
        dl->AddRect(ImVec2(tc.x - hs, tc.y - hs), ImVec2(tc.x + hs, tc.y + hs), WithAlpha(OnColor(base), 0.16f), 10.0f * ts, 0, 1.0f);
        DrawIcon(dl, ic, tc, 16.0f * ts, OnColor(base), 2.0f);
    }
    {
        float clipR = std::max(cur.x + 53.0f, swX - 8.0f);
        dl->PushClipRect(ImVec2(cur.x + 52.0f, cur.y), ImVec2(clipR, cur.y + rowh), true);
        dl->AddText(FontLabel(), 15.5f, ImVec2(cur.x + 52.0f, cur.y + (rowh - 15.5f) * 0.5f), kInk, label ? label : "");
        dl->PopClipRect();
    }
    Spring& k = g->springs().Get((uint32_t)id, 2, SpringStyle::Critical, *v ? 1.0f : 0.0f);
    k.target = *v ? 1.0f : 0.0f; k.Tick(Dt());
    float kc = Clampf(k.x, 0.0f, 1.0f);
    Spring& grab = g->springs().Get((uint32_t)id, 24, SpringStyle::Critical, 1.0f);
    grab.target = act ? 1.12f : 1.0f; grab.Tick(Dt());
    Spring& lag = g->springs().Get((uint32_t)id, 23, SpringStyle::Overdamped, kc);
    lag.target = kc; lag.Tick(Dt());
    Primitive tr; tr.cx = swX + sw * 0.5f; tr.cy = swY + sh * 0.5f; tr.hw = sw * 0.5f; tr.hh = sh * 0.5f;
    tr.corner_radius = sh * 0.5f; tr.fade = 1.0f; tr.material = Material::Thin; g->Submit(tr);
    Primitive on = tr; on.material = Material::Accent; on.fade = kc; g->Submit(on);
    float kr = (sh * 0.5f - pad) * Clampf(grab.x, 0.5f, 1.4f);
    float speed = Clampf(std::fabs(k.v) * 0.06f, 0.0f, 0.45f);
    float ky = swY + sh * 0.5f;
    float kxh = swX + sh * 0.5f + (sw - sh) * kc;
    float kxt = swX + sh * 0.5f + (sw - sh) * Clampf(lag.x, 0.0f, 1.0f);
    float khw = kr * (1.0f + speed), khh = kr * (1.0f - speed * 0.5f);
    if (std::fabs(kxh - kxt) > 2.0f) {
        SubmitBlob(kxh, ky, khw, khh, kxt, ky, khw * 0.82f, khh * 0.82f, std::min(khw, khh), 9.0f, 1.0f, Material::Knob);
    } else {
        Primitive kn; kn.cx = kxh; kn.cy = ky; kn.hw = khw; kn.hh = khh;
        kn.corner_radius = std::min(khw, khh); kn.fade = 1.0f; kn.material = Material::Knob; g->Submit(kn);
    }
    dl->AddRect(ImVec2(swX, swY), ImVec2(swX + sw, swY + sh),
                WithAlpha(MixColor(kInkSoft, AccentCol(), kc), 0.30f + 0.25f * lift), sh * 0.5f, 0, 1.0f);
    ImGui::PopID();
    return clicked;
}

void RowValue(Icon ic, ImU32 tile, const char* label, const char* value) {
    ImGui::PushID(label);
    const float rowh = 48.0f, tsz = 32.0f;
    float w = ImGui::GetContentRegionAvail().x;
    ImVec2 cur = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(w, rowh));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImU32 base = TileBase(tile);
    {
        ImVec2 tc(cur.x + 8.0f + tsz * 0.5f, cur.y + rowh * 0.5f);
        float hs = tsz * 0.5f;
        dl->AddRectFilled(ImVec2(tc.x - hs + 0.5f, tc.y - hs + 2.5f), ImVec2(tc.x + hs + 0.5f, tc.y + hs + 2.5f),
                          IM_COL32(0, 0, 0, g_appearance == 1 ? 26 : 46), 10.0f);
        dl->AddRectFilled(ImVec2(tc.x - hs, tc.y - hs), ImVec2(tc.x + hs, tc.y + hs), TileFill(tile), 10.0f);
        dl->AddLine(ImVec2(tc.x - hs + 3.0f, tc.y - hs + 1.2f), ImVec2(tc.x + hs - 3.0f, tc.y - hs + 1.2f),
                    IM_COL32(255, 255, 255, g_appearance == 1 ? 70 : 24), 1.0f);
        dl->AddRect(ImVec2(tc.x - hs, tc.y - hs), ImVec2(tc.x + hs, tc.y + hs), WithAlpha(OnColor(base), 0.16f), 10.0f, 0, 1.0f);
        DrawIcon(dl, ic, tc, 16.0f, OnColor(base), 2.0f);
    }
    ImFont* sf = FontSmall();
    bool hasVal = value && *value;
    ImVec2 vs(0.0f, 0.0f);
    float valueR = cur.x + w - 2.0f;
    float valueX = valueR;
    if (hasVal) {
        vs = sf->CalcTextSizeA(13.5f, 99999.0f, 0.0f, value);
        valueX = valueR - vs.x;
    }
    float labelR = hasVal ? std::max(cur.x + 54.0f, valueX - 16.0f) : cur.x + w - 4.0f;
    dl->PushClipRect(ImVec2(cur.x + 52.0f, cur.y), ImVec2(std::max(cur.x + 53.0f, labelR), cur.y + rowh), true);
    dl->AddText(FontLabel(), 15.5f, ImVec2(cur.x + 52.0f, cur.y + (rowh - 15.5f) * 0.5f), kInk, label ? label : "");
    dl->PopClipRect();
    if (hasVal)
        dl->AddText(sf, 13.5f, ImVec2(valueX, cur.y + (rowh - 13.5f) * 0.5f + 1.0f), kInkSoft, value);
    ImGui::PopID();
}

struct Notif {
    Icon  ic; ImU32 tile;
    char  app[32], title[48], msg[96];
    float age; float life; Spring sp;
};
static std::vector<Notif> g_notifs;

static void SafeCopy(char* dst, const char* src, int n) {
    int i = 0; for (; src[i] && i < n - 1; ++i) dst[i] = src[i]; dst[i] = 0;
}

void Notify(Icon, ImU32, const char*, const char*, const char*) {

}

void DrawNotifications(float win_w, float ) {
    if (g_notifs.empty()) return;
    float dt = ImGui::GetIO().DeltaTime;
    ImDrawList* fdl = ImGui::GetForegroundDrawList();
    float bw = win_w * 0.30f; if (bw < 240.0f) bw = 240.0f; if (bw > 360.0f) bw = 360.0f;
    const float bh = 64.0f;
    const float right = win_w - 16.0f;
    float y = 16.0f;
    for (size_t idx = 0; idx < g_notifs.size(); ++idx) {
        Notif& n = g_notifs[idx];
        n.age += dt;
        n.sp.target = (n.age > n.life) ? 0.0f : 1.0f; n.sp.Tick(dt);
        float a = Clampf(n.sp.x, 0.0f, 1.0f);
        int A = (int)(255.0f * a);
        float ease = a * a * (3.0f - 2.0f * a);
        float x  = right - bw;
        float xx = x + (1.0f - ease) * (bw + 50.0f);
        Primitive bg; bg.cx = xx + bw * 0.5f; bg.cy = y + bh * 0.5f;
        bg.hw = bw * 0.5f; bg.hh = bh * 0.5f; bg.corner_radius = 18.0f; bg.fade = a; bg.material = Material::Thick;
        g->SubmitOverlay(bg);
        fdl->PushClipRect(ImVec2(xx, y), ImVec2(xx + bw - 8.0f, y + bh), true);
        float tsz = 38.0f;
        ImVec2 tp(xx + 12.0f, y + (bh - tsz) * 0.5f);
        fdl->AddRectFilled(tp, ImVec2(tp.x + tsz, tp.y + tsz), (n.tile & 0x00FFFFFF) | (A << 24), 11.0f);
        DrawIcon(fdl, n.ic, ImVec2(tp.x + tsz * 0.5f, tp.y + tsz * 0.5f), tsz * 0.58f, IM_COL32(255,255,255,A), 2.2f);
        float tx = xx + tsz + 22.0f;
        int as = (int)(170.0f * a);
        fdl->AddText(ImVec2(tx, y + 9.0f),  IM_COL32(151,154,168,as), n.app);
        fdl->AddText(ImVec2(tx, y + 24.0f), (kInk & 0x00FFFFFF) | (A << 24), n.title);
        fdl->AddText(ImVec2(tx, y + 42.0f), IM_COL32(151,154,168,as), n.msg);
        fdl->AddText(ImVec2(xx + bw - 40.0f, y + 9.0f), IM_COL32(140,142,156,as), "now");
        fdl->PopClipRect();
        y += bh + 12.0f;
    }
    for (int i = (int)g_notifs.size() - 1; i >= 0; --i)
        if (g_notifs[i].age > g_notifs[i].life && g_notifs[i].sp.x < 0.02f)
            g_notifs.erase(g_notifs.begin() + i);
}
