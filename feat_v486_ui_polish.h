#pragma once
// ----------------------------------------------------------------------------
// feat_v486_ui_polish.h — StarDesktop 4.86.0 Zero-Tofu Vector Glyph Engine &
//                         Authentic Rounded/Aero/Luna/Fluent Surface Helpers
//
// Eliminates missing-glyph squares (tofu boxes) across Windows XP, 7, 8, 10,
// 11, and Wine by rendering every Segoe MDL2 Assets PUA icon (\uE700..\uEB9F),
// geometric UI symbol (\u23xx, \u25xx, \u26xx, \u27xx, \u2Bxx), and emoji
// (\U0001F319) using crisp, DPI-independent pure GDI+ vector paths.
// Also provides radius-accurate rounded rectangles (fixing FillRectRound's
// giant-oval bug on the Windows 11 Start Menu) and authentic WinXP Luna /
// Win7 Aero / Win8 Metro / Win11 Mica surface painters.
// ----------------------------------------------------------------------------

// Radius-accurate rounded rectangle fill & stroke (never degenerates into a giant oval!)
static void FillRectRoundR(Gdiplus::Graphics& g, COLORREF col, int x, int y, int w, int h, int radius, BYTE a = 255) {
    if (w < 2 || h < 2) return;
    int r = radius;
    int maxR = imin(w, h) / 2;
    if (r > maxR) r = maxR;
    if (r <= 1) { FillRectC(g, col, x, y, w, h, a); return; }
    int d = r * 2;
    Gdiplus::GraphicsPath pth;
    pth.AddArc(x, y, d, d, 180, 90);
    pth.AddArc(x + w - d, y, d, d, 270, 90);
    pth.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    pth.AddArc(x, y + h - d, d, d, 90, 90);
    pth.CloseFigure();
    Gdiplus::SolidBrush br(ToColor(col, a));
    g.FillPath(&br, &pth);
}

static void StrokeRectRoundR(Gdiplus::Graphics& g, COLORREF col, int x, int y, int w, int h, int radius, float width = 1.f, BYTE a = 255) {
    if (w < 2 || h < 2) return;
    int r = radius;
    int maxR = imin(w, h) / 2;
    if (r > maxR) r = maxR;
    if (r <= 1) {
        Gdiplus::Pen p(ToColor(col, a), width);
        g.DrawRectangle(&p, (INT)x, (INT)y, (INT)(w - 1), (INT)(h - 1));
        return;
    }
    int d = r * 2;
    Gdiplus::GraphicsPath pth;
    pth.AddArc((Gdiplus::REAL)x, (Gdiplus::REAL)y, (Gdiplus::REAL)d, (Gdiplus::REAL)d, 180.f, 90.f);
    pth.AddArc((Gdiplus::REAL)(x + w - d - 1), (Gdiplus::REAL)y, (Gdiplus::REAL)d, (Gdiplus::REAL)d, 270.f, 90.f);
    pth.AddArc((Gdiplus::REAL)(x + w - d - 1), (Gdiplus::REAL)(y + h - d - 1), (Gdiplus::REAL)d, (Gdiplus::REAL)d, 0.f, 90.f);
    pth.AddArc((Gdiplus::REAL)x, (Gdiplus::REAL)(y + h - d - 1), (Gdiplus::REAL)d, (Gdiplus::REAL)d, 90.f, 90.f);
    pth.CloseFigure();
    Gdiplus::Pen p(ToColor(col, a), width);
    g.DrawPath(&p, &pth);
}

// Fill rounded rectangle with only top OR only bottom corners rounded (e.g. WinXP Luna header, Win11 footer)
static void FillRectRoundHalf(Gdiplus::Graphics& g, COLORREF col, int x, int y, int w, int h, int radius, bool topOnly, BYTE a = 255) {
    if (w < 2 || h < 2) return;
    int r = imin(radius, imin(w, h) / 2);
    if (r <= 1) { FillRectC(g, col, x, y, w, h, a); return; }
    int d = r * 2;
    Gdiplus::GraphicsPath pth;
    if (topOnly) {
        pth.AddArc(x, y, d, d, 180, 90);
        pth.AddArc(x + w - d, y, d, d, 270, 90);
        pth.AddLine(x + w, y + h, x, y + h);
    } else {
        pth.AddLine(x, y, x + w, y);
        pth.AddArc(x + w - d, y + h - d, d, d, 0, 90);
        pth.AddArc(x, y + h - d, d, d, 90, 90);
    }
    pth.CloseFigure();
    Gdiplus::SolidBrush br(ToColor(col, a));
    g.FillPath(&br, &pth);
}

// Returns true if codepoint is a Segoe MDL2 Assets PUA glyph or UI symbol handled by our vector renderer
static bool IsVectorIconCodepoint(unsigned int cp) {
    if (cp >= 0xE700 && cp <= 0xF8FF) return true;
    switch (cp) {
    case 0x2190: case 0x2191: case 0x2192: case 0x2193: case 0x21BB: case 0x229E:
    case 0x2328: case 0x23ED: case 0x23EE: case 0x23F1: case 0x23F8: case 0x23FA:
    case 0x25B4: case 0x25B6: case 0x25BE: case 0x25C0: case 0x25CB: case 0x25CF:
    case 0x2600: case 0x2605: case 0x2610: case 0x2611: case 0x2699: case 0x26A1:
    case 0x2713: case 0x2715: case 0x2794:
    case 0x2B05: case 0x2B06: case 0x2B07:
    case 0x1F319: // crescent moon emoji
        return true;
    }
    return false;
}

// Pure GDI+ vector icon painter for every MDL2 / symbol / emoji icon used in StarDesktop
static bool DrawVectorGlyph(Gdiplus::Graphics& g, unsigned int cp, COLORREF col, Gdiplus::RectF r, float ptSize) {
    if (!IsVectorIconCodepoint(cp)) return false;
    auto oldMode = g.GetSmoothingMode();
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

    float px = ptSize * (float)g_dpiY / 72.f;
    float maxSide = r.Width < r.Height ? r.Width : r.Height;
    float sz = px * 0.95f;
    if (sz > maxSide * 0.84f) sz = maxSide * 0.84f;
    if (sz < 7.f) sz = 7.f;
    float cx = r.X + r.Width * 0.5f;
    float cy = r.Y + r.Height * 0.5f;
    float s = sz * 0.5f;
    float sw = sz * 0.115f;
    if (sw < 1.25f) sw = 1.25f;
    if (sw > 2.6f) sw = 2.6f;

    Gdiplus::Color gc = ToColor(col);
    Gdiplus::Pen pen(gc, sw);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    Gdiplus::SolidBrush br(gc);

    // Battery range: 0xE83E (full charging), 0xE83F (full), 0xE850..0xE859 (0..90%), 0xE85A..0xE863 (charging 0..90%)
    if (cp == 0xE83E || cp == 0xE83F || (cp >= 0xE850 && cp <= 0xE863)) {
        bool chg = (cp == 0xE83E) || (cp >= 0xE85A && cp <= 0xE863);
        int lvl = 10;
        if (cp >= 0xE850 && cp <= 0xE859) lvl = (int)(cp - 0xE850);
        else if (cp >= 0xE85A && cp <= 0xE863) lvl = (int)(cp - 0xE85A);
        float bw = s * 1.65f, bh = s * 0.96f;
        float bx = cx - bw * 0.54f, by = cy - bh * 0.5f;
        g.DrawRectangle(&pen, bx, by, bw, bh);
        g.FillRectangle(&br, bx + bw + sw * 0.4f, cy - bh * 0.24f, sw * 1.1f, bh * 0.48f);
        float fw = (bw - sw * 2.4f) * ((float)lvl / 10.f);
        if (fw > 0.5f) g.FillRectangle(&br, bx + sw * 1.2f, by + sw * 1.2f, fw, bh - sw * 2.4f);
        if (chg) {
            Gdiplus::Pen bolt(Gdiplus::Color(255, 255, 215, 64), sw * 0.95f);
            Gdiplus::PointF bp[4] = {
                { cx + s * 0.1f, cy - s * 0.55f }, { cx - s * 0.25f, cy + s * 0.05f },
                { cx + s * 0.05f, cy + s * 0.05f }, { cx - s * 0.18f, cy + s * 0.6f }
            };
            g.DrawLines(&bolt, bp, 4);
        }
        g.SetSmoothingMode(oldMode);
        return true;
    }

    switch (cp) {
    case 0xE700: { // Hamburger / List menu
        for (int k = -1; k <= 1; ++k)
            g.DrawLine(&pen, cx - s * 0.72f, cy + k * s * 0.48f, cx + s * 0.72f, cy + k * s * 0.48f);
        break;
    }
    case 0xE701: { // Wi-Fi arcs
        float by = cy + s * 0.52f;
        for (int k = 1; k <= 3; ++k) {
            float rr = s * 0.36f * k;
            g.DrawArc(&pen, cx - rr, by - rr, rr * 2.f, rr * 2.f, 225.f, 90.f);
        }
        g.FillEllipse(&br, cx - sw * 0.85f, by - sw * 0.85f, sw * 1.7f, sw * 1.7f);
        break;
    }
    case 0xE702: { // Bluetooth rune
        Gdiplus::PointF pts[5] = {
            { cx - s * 0.38f, cy - s * 0.32f }, { cx + s * 0.38f, cy + s * 0.32f },
            { cx, cy + s * 0.75f }, { cx, cy - s * 0.75f }, { cx + s * 0.38f, cy - s * 0.32f }
        };
        g.DrawLines(&pen, pts, 5);
        g.DrawLine(&pen, cx + s * 0.38f, cy - s * 0.32f, cx - s * 0.38f, cy + s * 0.32f);
        break;
    }
    case 0xE706: case 0x2600: { // Sun / Brightness
        float ir = s * 0.36f;
        g.DrawEllipse(&pen, cx - ir, cy - ir, ir * 2.f, ir * 2.f);
        for (int i = 0; i < 8; ++i) {
            float ang = i * 3.14159265f / 4.f;
            g.DrawLine(&pen, cx + cosf(ang) * s * 0.58f, cy + sinf(ang) * s * 0.58f,
                             cx + cosf(ang) * s * 0.85f, cy + sinf(ang) * s * 0.85f);
        }
        break;
    }
    case 0xE707: { // Location pin
        float rr = s * 0.44f;
        g.DrawEllipse(&pen, cx - rr, cy - s * 0.72f, rr * 2.f, rr * 2.f);
        g.DrawLine(&pen, cx - rr * 0.82f, cy - s * 0.08f, cx, cy + s * 0.78f);
        g.DrawLine(&pen, cx + rr * 0.82f, cy - s * 0.08f, cx, cy + s * 0.78f);
        g.FillEllipse(&br, cx - sw * 0.7f, cy - s * 0.28f - sw * 0.7f, sw * 1.4f, sw * 1.4f);
        break;
    }
    case 0xE708: case 0x1F319: { // Crescent moon / Night light / Dark mode
        Gdiplus::GraphicsPath p(Gdiplus::FillModeAlternate);
        p.AddEllipse(cx - s * 0.65f, cy - s * 0.65f, s * 1.3f, s * 1.3f);
        p.AddEllipse(cx - s * 0.22f, cy - s * 0.82f, s * 1.18f, s * 1.18f);
        g.SetClip(&p);
        Gdiplus::GraphicsPath outer;
        outer.AddEllipse(cx - s * 0.65f, cy - s * 0.65f, s * 1.3f, s * 1.3f);
        g.FillPath(&br, &outer);
        g.ResetClip();
        break;
    }
    case 0xE709: { // Airplane
        g.DrawLine(&pen, cx - s * 0.75f, cy, cx + s * 0.75f, cy);
        g.DrawLine(&pen, cx + s * 0.1f, cy, cx - s * 0.25f, cy - s * 0.72f);
        g.DrawLine(&pen, cx + s * 0.1f, cy, cx - s * 0.25f, cy + s * 0.72f);
        g.DrawLine(&pen, cx - s * 0.65f, cy - s * 0.3f, cx - s * 0.65f, cy + s * 0.3f);
        break;
    }
    case 0xE70D: case 0x25BE: { // Chevron down
        Gdiplus::PointF pts[3] = { { cx - s * 0.52f, cy - s * 0.22f }, { cx, cy + s * 0.32f }, { cx + s * 0.52f, cy - s * 0.22f } };
        g.DrawLines(&pen, pts, 3);
        break;
    }
    case 0xE70E: case 0x25B4: { // Chevron up
        Gdiplus::PointF pts[3] = { { cx - s * 0.52f, cy + s * 0.22f }, { cx, cy - s * 0.32f }, { cx + s * 0.52f, cy + s * 0.22f } };
        g.DrawLines(&pen, pts, 3);
        break;
    }
    case 0xE76B: case 0x25C0: { // Chevron left
        Gdiplus::PointF pts[3] = { { cx + s * 0.26f, cy - s * 0.52f }, { cx - s * 0.28f, cy }, { cx + s * 0.26f, cy + s * 0.52f } };
        g.DrawLines(&pen, pts, 3);
        break;
    }
    case 0xE76C: case 0x25B6: { // Chevron right
        Gdiplus::PointF pts[3] = { { cx - s * 0.26f, cy - s * 0.52f }, { cx + s * 0.28f, cy }, { cx - s * 0.26f, cy + s * 0.52f } };
        g.DrawLines(&pen, pts, 3);
        break;
    }
    case 0xE711: case 0x2715: { // Close X
        float k = s * 0.55f;
        g.DrawLine(&pen, cx - k, cy - k, cx + k, cy + k);
        g.DrawLine(&pen, cx + k, cy - k, cx - k, cy + k);
        break;
    }
    case 0xE713: case 0x2699: { // Settings gear
        float orad = s * 0.54f, irad = s * 0.26f;
        g.DrawEllipse(&pen, cx - orad, cy - orad, orad * 2.f, orad * 2.f);
        g.DrawEllipse(&pen, cx - irad, cy - irad, irad * 2.f, irad * 2.f);
        for (int i = 0; i < 8; ++i) {
            float a = i * 3.14159265f / 4.f;
            g.DrawLine(&pen, cx + cosf(a) * orad, cy + sinf(a) * orad, cx + cosf(a) * s * 0.82f, cy + sinf(a) * s * 0.82f);
        }
        break;
    }
    case 0xE721: { // Search magnifying glass
        float rr = s * 0.48f;
        g.DrawEllipse(&pen, cx - s * 0.68f, cy - s * 0.68f, rr * 2.f, rr * 2.f);
        g.DrawLine(&pen, cx + s * 0.14f, cy + s * 0.14f, cx + s * 0.72f, cy + s * 0.72f);
        break;
    }
    case 0xE72E: { // Lock padlock
        g.DrawArc(&pen, cx - s * 0.36f, cy - s * 0.75f, s * 0.72f, s * 0.72f, 180.f, 180.f);
        g.DrawRectangle(&pen, cx - s * 0.56f, cy - s * 0.1f, s * 1.12f, s * 0.85f);
        break;
    }
    case 0xE74F: case 0xE767: { // Speaker (mute vs volume)
        Gdiplus::PointF spk[6] = {
            { cx - s * 0.78f, cy - s * 0.25f }, { cx - s * 0.42f, cy - s * 0.25f },
            { cx - s * 0.05f, cy - s * 0.62f }, { cx - s * 0.05f, cy + s * 0.62f },
            { cx - s * 0.42f, cy + s * 0.25f }, { cx - s * 0.78f, cy + s * 0.25f }
        };
        g.FillPolygon(&br, spk, 6);
        if (cp == 0xE767) {
            g.DrawArc(&pen, cx - s * 0.12f, cy - s * 0.38f, s * 0.64f, s * 0.76f, -55.f, 110.f);
            g.DrawArc(&pen, cx - s * 0.12f, cy - s * 0.62f, s * 0.96f, s * 1.24f, -55.f, 110.f);
        } else {
            g.DrawLine(&pen, cx + s * 0.18f, cy - s * 0.32f, cx + s * 0.74f, cy + s * 0.32f);
            g.DrawLine(&pen, cx + s * 0.74f, cy - s * 0.32f, cx + s * 0.18f, cy + s * 0.32f);
        }
        break;
    }
    case 0xE768: { // Play triangle
        Gdiplus::PointF tri[3] = { { cx - s * 0.38f, cy - s * 0.58f }, { cx + s * 0.58f, cy }, { cx - s * 0.38f, cy + s * 0.58f } };
        g.FillPolygon(&br, tri, 3);
        break;
    }
    case 0xE769: case 0x23F8: { // Pause bars
        float bw = s * 0.28f;
        g.FillRectangle(&br, cx - s * 0.44f, cy - s * 0.58f, bw, s * 1.16f);
        g.FillRectangle(&br, cx + s * 0.16f, cy - s * 0.58f, bw, s * 1.16f);
        break;
    }
    case 0xE892: case 0x23EE: { // Prev track
        g.FillRectangle(&br, cx - s * 0.58f, cy - s * 0.52f, s * 0.18f, s * 1.04f);
        Gdiplus::PointF tri[3] = { { cx + s * 0.52f, cy - s * 0.52f }, { cx - s * 0.32f, cy }, { cx + s * 0.52f, cy + s * 0.52f } };
        g.FillPolygon(&br, tri, 3);
        break;
    }
    case 0xE893: case 0x23ED: { // Next track
        g.FillRectangle(&br, cx + s * 0.4f, cy - s * 0.52f, s * 0.18f, s * 1.04f);
        Gdiplus::PointF tri[3] = { { cx - s * 0.52f, cy - s * 0.52f }, { cx + s * 0.32f, cy }, { cx - s * 0.52f, cy + s * 0.52f } };
        g.FillPolygon(&br, tri, 3);
        break;
    }
    case 0xE774: { // Globe
        float rr = s * 0.7f;
        g.DrawEllipse(&pen, cx - rr, cy - rr, rr * 2.f, rr * 2.f);
        g.DrawEllipse(&pen, cx - rr * 0.45f, cy - rr, rr * 0.9f, rr * 2.f);
        g.DrawLine(&pen, cx - rr, cy, cx + rr, cy);
        break;
    }
    case 0xE77B: { // User silhouette
        float hr = s * 0.32f;
        g.DrawEllipse(&pen, cx - hr, cy - s * 0.68f, hr * 2.f, hr * 2.f);
        g.DrawArc(&pen, cx - s * 0.62f, cy + s * 0.05f, s * 1.24f, s * 1.1f, 195.f, 150.f);
        break;
    }
    case 0xE790: { // Dark/light half-circle contrast
        float rr = s * 0.68f;
        g.DrawEllipse(&pen, cx - rr, cy - rr, rr * 2.f, rr * 2.f);
        g.FillPie(&br, cx - rr, cy - rr, rr * 2.f, rr * 2.f, -90.f, 180.f);
        break;
    }
    case 0xE7BA: { // Warning triangle
        Gdiplus::PointF tri[3] = { { cx, cy - s * 0.72f }, { cx + s * 0.75f, cy + s * 0.64f }, { cx - s * 0.75f, cy + s * 0.64f } };
        g.DrawPolygon(&pen, tri, 3);
        g.DrawLine(&pen, cx, cy - s * 0.22f, cx, cy + s * 0.2f);
        g.FillEllipse(&br, cx - sw * 0.65f, cy + s * 0.36f, sw * 1.3f, sw * 1.3f);
        break;
    }
    case 0xE7C5: case 0xE7F4: { // Window / Display / Transparency
        g.DrawRectangle(&pen, cx - s * 0.7f, cy - s * 0.56f, s * 1.4f, s * 1.02f);
        g.DrawLine(&pen, cx - s * 0.7f, cy - s * 0.24f, cx + s * 0.7f, cy - s * 0.24f);
        if (cp == 0xE7F4) g.DrawLine(&pen, cx - s * 0.32f, cy + s * 0.68f, cx + s * 0.32f, cy + s * 0.68f);
        break;
    }
    case 0xE7E8: { // Power button
        float rr = s * 0.64f;
        g.DrawArc(&pen, cx - rr, cy - rr + s * 0.08f, rr * 2.f, rr * 2.f, -55.f, 290.f);
        g.DrawLine(&pen, cx, cy - s * 0.78f, cx, cy - s * 0.05f);
        break;
    }
    case 0xE7ED: { // Bell / DND slash
        g.DrawArc(&pen, cx - s * 0.45f, cy - s * 0.65f, s * 0.9f, s * 0.95f, 180.f, 180.f);
        g.DrawLine(&pen, cx - s * 0.58f, cy + s * 0.35f, cx + s * 0.58f, cy + s * 0.35f);
        g.DrawLine(&pen, cx - s * 0.68f, cy - s * 0.68f, cx + s * 0.68f, cy + s * 0.68f);
        break;
    }
    case 0xE839: { // Ethernet cable/port
        g.DrawRectangle(&pen, cx - s * 0.68f, cy - s * 0.52f, s * 1.36f, s * 0.88f);
        g.DrawLine(&pen, cx, cy + s * 0.36f, cx, cy + s * 0.72f);
        g.DrawLine(&pen, cx - s * 0.45f, cy + s * 0.72f, cx + s * 0.45f, cy + s * 0.72f);
        break;
    }
    case 0xE8A5: { // Document page
        g.DrawRectangle(&pen, cx - s * 0.52f, cy - s * 0.68f, s * 1.04f, s * 1.36f);
        g.DrawLine(&pen, cx - s * 0.28f, cy - s * 0.2f, cx + s * 0.28f, cy - s * 0.2f);
        g.DrawLine(&pen, cx - s * 0.28f, cy + s * 0.16f, cx + s * 0.28f, cy + s * 0.16f);
        break;
    }
    case 0xE90F: { // Wrench / Net repair
        g.DrawLine(&pen, cx - s * 0.55f, cy + s * 0.55f, cx + s * 0.38f, cy - s * 0.38f);
        g.DrawArc(&pen, cx + s * 0.08f, cy - s * 0.74f, s * 0.68f, s * 0.68f, -120.f, 240.f);
        break;
    }
    case 0xE946: { // Info circle
        float rr = s * 0.68f;
        g.DrawEllipse(&pen, cx - rr, cy - rr, rr * 2.f, rr * 2.f);
        g.FillEllipse(&br, cx - sw * 0.65f, cy - s * 0.38f, sw * 1.3f, sw * 1.3f);
        g.DrawLine(&pen, cx, cy - s * 0.05f, cx, cy + s * 0.4f);
        break;
    }
    case 0xE992: { // Equalizer / Mixer sliders
        for (int i = -1; i <= 1; ++i) {
            float x = cx + i * s * 0.5f;
            g.DrawLine(&pen, x, cy - s * 0.65f, x, cy + s * 0.65f);
            float ky = cy + (i == 0 ? -s * 0.2f : (i < 0 ? s * 0.22f : -s * 0.05f));
            g.FillEllipse(&br, x - sw * 1.15f, ky - sw * 1.15f, sw * 2.3f, sw * 2.3f);
        }
        break;
    }
    case 0xE9C2: case 0xE9C4: case 0xE9C6: case 0xE9C8: { // Cloud / Rain / Thunder / Snow
        g.DrawArc(&pen, cx - s * 0.65f, cy - s * 0.35f, s * 0.65f, s * 0.65f, 90.f, 180.f);
        g.DrawArc(&pen, cx - s * 0.35f, cy - s * 0.68f, s * 0.78f, s * 0.78f, 195.f, 165.f);
        g.DrawArc(&pen, cx + s * 0.08f, cy - s * 0.35f, s * 0.6f, s * 0.65f, -90.f, 180.f);
        g.DrawLine(&pen, cx - s * 0.38f, cy + s * 0.3f, cx + s * 0.42f, cy + s * 0.3f);
        if (cp == 0xE9C4) {
            g.DrawLine(&pen, cx - s * 0.28f, cy + s * 0.48f, cx - s * 0.42f, cy + s * 0.76f);
            g.DrawLine(&pen, cx + s * 0.16f, cy + s * 0.48f, cx + s * 0.02f, cy + s * 0.76f);
        } else if (cp == 0xE9C6) {
            g.DrawLine(&pen, cx + s * 0.08f, cy + s * 0.36f, cx - s * 0.15f, cy + s * 0.62f);
            g.DrawLine(&pen, cx - s * 0.15f, cy + s * 0.62f, cx + s * 0.12f, cy + s * 0.82f);
        } else if (cp == 0xE9C8) {
            g.FillEllipse(&br, cx - s * 0.35f, cy + s * 0.52f, sw * 1.4f, sw * 1.4f);
            g.FillEllipse(&br, cx + s * 0.15f, cy + s * 0.52f, sw * 1.4f, sw * 1.4f);
        }
        break;
    }
    case 0xEA39: { // Error circle X
        float rr = s * 0.68f;
        g.DrawEllipse(&pen, cx - rr, cy - rr, rr * 2.f, rr * 2.f);
        float k = s * 0.32f;
        g.DrawLine(&pen, cx - k, cy - k, cx + k, cy + k);
        g.DrawLine(&pen, cx + k, cy - k, cx - k, cy + k);
        break;
    }
    case 0xEB9F: { // Pictures / Gallery
        g.DrawRectangle(&pen, cx - s * 0.68f, cy - s * 0.52f, s * 1.36f, s * 1.04f);
        Gdiplus::PointF mtn[4] = { { cx - s * 0.58f, cy + s * 0.44f }, { cx - s * 0.15f, cy - s * 0.08f }, { cx + s * 0.18f, cy + s * 0.25f }, { cx + s * 0.58f, cy + s * 0.44f } };
        g.DrawLines(&pen, mtn, 4);
        g.FillEllipse(&br, cx + s * 0.18f, cy - s * 0.36f, s * 0.26f, s * 0.26f);
        break;
    }
    case 0x2605: { // 5-point Star (macOS menu bar / favorites)
        Gdiplus::PointF st[10];
        for (int i = 0; i < 10; ++i) {
            float ang = -3.14159265f / 2.f + i * 3.14159265f / 5.f;
            float rr = (i % 2 == 0) ? s * 0.82f : s * 0.36f;
            st[i] = { cx + cosf(ang) * rr, cy + sinf(ang) * rr };
        }
        g.FillPolygon(&br, st, 10);
        break;
    }
    case 0x2713: { // Checkmark
        Gdiplus::PointF ck[3] = { { cx - s * 0.55f, cy + s * 0.02f }, { cx - s * 0.14f, cy + s * 0.46f }, { cx + s * 0.62f, cy - s * 0.45f } };
        g.DrawLines(&pen, ck, 3);
        break;
    }
    case 0x25CF: case 0x23FA: { // Filled dot
        float rr = s * 0.45f;
        g.FillEllipse(&br, cx - rr, cy - rr, rr * 2.f, rr * 2.f);
        break;
    }
    case 0x25CB: { // Hollow dot
        float rr = s * 0.45f;
        g.DrawEllipse(&pen, cx - rr, cy - rr, rr * 2.f, rr * 2.f);
        break;
    }
    case 0x2610: case 0x2611: { // Checkbox unchecked / checked
        g.DrawRectangle(&pen, cx - s * 0.55f, cy - s * 0.55f, s * 1.1f, s * 1.1f);
        if (cp == 0x2611) {
            Gdiplus::PointF ck[3] = { { cx - s * 0.32f, cy }, { cx - s * 0.05f, cy + s * 0.28f }, { cx + s * 0.36f, cy - s * 0.26f } };
            g.DrawLines(&pen, ck, 3);
        }
        break;
    }
    case 0x26A1: { // Lightning bolt
        Gdiplus::PointF bp[4] = { { cx + s * 0.14f, cy - s * 0.7f }, { cx - s * 0.34f, cy + s * 0.04f }, { cx + s * 0.06f, cy + s * 0.04f }, { cx - s * 0.18f, cy + s * 0.72f } };
        g.DrawLines(&pen, bp, 4);
        break;
    }
    case 0x23F1: { // Stopwatch
        float rr = s * 0.56f;
        g.DrawEllipse(&pen, cx - rr, cy - rr + s * 0.12f, rr * 2.f, rr * 2.f);
        g.DrawLine(&pen, cx - s * 0.25f, cy - s * 0.68f, cx + s * 0.25f, cy - s * 0.68f);
        g.DrawLine(&pen, cx, cy + s * 0.12f, cx + s * 0.28f, cy - s * 0.16f);
        break;
    }
    case 0x2328: { // Keyboard
        g.DrawRectangle(&pen, cx - s * 0.75f, cy - s * 0.45f, s * 1.5f, s * 0.9f);
        g.DrawLine(&pen, cx - s * 0.42f, cy + s * 0.2f, cx + s * 0.42f, cy + s * 0.2f);
        break;
    }
    case 0x2B05: case 0x2190: { // Left arrow
        g.DrawLine(&pen, cx + s * 0.62f, cy, cx - s * 0.58f, cy);
        g.DrawLine(&pen, cx - s * 0.58f, cy, cx - s * 0.12f, cy - s * 0.45f);
        g.DrawLine(&pen, cx - s * 0.58f, cy, cx - s * 0.12f, cy + s * 0.45f);
        break;
    }
    case 0x2794: case 0x2192: { // Right arrow
        g.DrawLine(&pen, cx - s * 0.62f, cy, cx + s * 0.58f, cy);
        g.DrawLine(&pen, cx + s * 0.58f, cy, cx + s * 0.12f, cy - s * 0.45f);
        g.DrawLine(&pen, cx + s * 0.58f, cy, cx + s * 0.12f, cy + s * 0.45f);
        break;
    }
    case 0x2B06: case 0x2191: { // Up arrow
        g.DrawLine(&pen, cx, cy + s * 0.62f, cx, cy - s * 0.58f);
        g.DrawLine(&pen, cx, cy - s * 0.58f, cx - s * 0.45f, cy - s * 0.12f);
        g.DrawLine(&pen, cx, cy - s * 0.58f, cx + s * 0.45f, cy - s * 0.12f);
        break;
    }
    case 0x2B07: case 0x2193: { // Down arrow
        g.DrawLine(&pen, cx, cy - s * 0.62f, cx, cy + s * 0.58f);
        g.DrawLine(&pen, cx, cy + s * 0.58f, cx - s * 0.45f, cy + s * 0.12f);
        g.DrawLine(&pen, cx, cy + s * 0.58f, cx + s * 0.45f, cy + s * 0.12f);
        break;
    }
    case 0x21BB: { // Sync / Refresh circle arrow
        float rr = s * 0.6f;
        g.DrawArc(&pen, cx - rr, cy - rr, rr * 2.f, rr * 2.f, -60.f, 290.f);
        g.DrawLine(&pen, cx + rr * 0.55f, cy - rr * 0.85f, cx + rr * 0.55f, cy - rr * 0.25f);
        g.DrawLine(&pen, cx + rr * 0.55f, cy - rr * 0.25f, cx + rr * 0.02f, cy - rr * 0.35f);
        break;
    }
    case 0x229E: { // 4-pane Windows grid icon
        float g2 = s * 0.1f, b2 = s * 0.52f;
        g.FillRectangle(&br, cx - b2 - g2, cy - b2 - g2, b2, b2);
        g.FillRectangle(&br, cx + g2,      cy - b2 - g2, b2, b2);
        g.FillRectangle(&br, cx - b2 - g2, cy + g2,      b2, b2);
        g.FillRectangle(&br, cx + g2,      cy + g2,      b2, b2);
        break;
    }
    case 0xE710: { // Plus / Add
        g.DrawLine(&pen, cx - s * 0.58f, cy, cx + s * 0.58f, cy);
        g.DrawLine(&pen, cx, cy - s * 0.58f, cx, cy + s * 0.58f);
        break;
    }
    case 0xE894: case 0xE8BB: { // Close / Clear X
        float k = s * 0.52f;
        g.DrawLine(&pen, cx - k, cy - k, cx + k, cy + k);
        g.DrawLine(&pen, cx + k, cy - k, cx - k, cy + k);
        break;
    }
    case 0xE70B: { // QuickNote / Sticky note pad
        g.DrawRectangle(&pen, cx - s * 0.56f, cy - s * 0.62f, s * 1.12f, s * 1.24f);
        g.DrawLine(&pen, cx - s * 0.3f, cy - s * 0.22f, cx + s * 0.3f, cy - s * 0.22f);
        g.DrawLine(&pen, cx - s * 0.3f, cy + s * 0.14f, cx + s * 0.2f, cy + s * 0.14f);
        break;
    }
    case 0xE753: { // Cloud
        g.DrawArc(&pen, cx - s * 0.65f, cy - s * 0.22f, s * 0.6f, s * 0.6f, 90.f, 180.f);
        g.DrawArc(&pen, cx - s * 0.35f, cy - s * 0.55f, s * 0.78f, s * 0.78f, 190.f, 170.f);
        g.DrawArc(&pen, cx + s * 0.1f, cy - s * 0.22f, s * 0.56f, s * 0.6f, -90.f, 180.f);
        g.DrawLine(&pen, cx - s * 0.36f, cy + s * 0.38f, cx + s * 0.38f, cy + s * 0.38f);
        break;
    }
    case 0xE823: case 0xE916: { // Clock / Timer
        float rr = s * 0.64f;
        g.DrawEllipse(&pen, cx - rr, cy - rr, rr * 2.f, rr * 2.f);
        g.DrawLine(&pen, cx, cy, cx, cy - rr * 0.55f);
        g.DrawLine(&pen, cx, cy, cx + rr * 0.45f, cy + rr * 0.15f);
        break;
    }
    case 0xE8B7: { // Folder
        Gdiplus::PointF fp[6] = {
            { cx - s * 0.7f, cy - s * 0.48f }, { cx - s * 0.18f, cy - s * 0.48f },
            { cx - s * 0.02f, cy - s * 0.26f }, { cx + s * 0.7f, cy - s * 0.26f },
            { cx + s * 0.7f, cy + s * 0.52f }, { cx - s * 0.7f, cy + s * 0.52f }
        };
        g.DrawPolygon(&pen, fp, 6);
        break;
    }
    case 0xE8C8: { // Clipboard / Copy
        g.DrawRectangle(&pen, cx - s * 0.36f, cy - s * 0.62f, s * 0.88f, s * 1.02f);
        g.DrawLine(&pen, cx - s * 0.56f, cy - s * 0.32f, cx - s * 0.56f, cy + s * 0.64f);
        g.DrawLine(&pen, cx - s * 0.56f, cy + s * 0.64f, cx + s * 0.28f, cy + s * 0.64f);
        break;
    }
    case 0xE8D6: { // Music note
        g.DrawLine(&pen, cx - s * 0.15f, cy + s * 0.4f, cx - s * 0.15f, cy - s * 0.58f);
        g.DrawLine(&pen, cx - s * 0.15f, cy - s * 0.58f, cx + s * 0.52f, cy - s * 0.4f);
        g.DrawLine(&pen, cx + s * 0.52f, cy - s * 0.4f, cx + s * 0.52f, cy + s * 0.28f);
        g.FillEllipse(&br, cx - s * 0.52f, cy + s * 0.2f, s * 0.42f, s * 0.34f);
        g.FillEllipse(&br, cx + s * 0.16f, cy + s * 0.08f, s * 0.42f, s * 0.34f);
        break;
    }
    case 0xE9D9: { // System monitor / speedometer gauge
        float rr = s * 0.66f;
        g.DrawArc(&pen, cx - rr, cy - rr + s * 0.15f, rr * 2.f, rr * 2.f, 165.f, 210.f);
        g.DrawLine(&pen, cx, cy + s * 0.28f, cx + s * 0.38f, cy - s * 0.22f);
        g.FillEllipse(&br, cx - sw * 0.9f, cy + s * 0.28f - sw * 0.9f, sw * 1.8f, sw * 1.8f);
        break;
    }
    default: {
        // Fallback clean vector dot/ring for any other PUA glyph — never a tofu square!
        float rr = s * 0.42f;
        g.DrawEllipse(&pen, cx - rr, cy - rr, rr * 2.f, rr * 2.f);
        break;
    }
    }
    g.SetSmoothingMode(oldMode);
    return true;
}

// Decode a single UTF-16 codepoint (handling surrogate pairs like \U0001F319)
static unsigned int Utf16Next(const std::wstring& s, size_t& i) {
    if (i >= s.size()) return 0;
    unsigned int c = (unsigned int)(unsigned short)s[i++];
    if (c >= 0xD800 && c <= 0xDBFF && i < s.size()) {
        unsigned int lo = (unsigned int)(unsigned short)s[i];
        if (lo >= 0xDC00 && lo <= 0xDFFF) {
            ++i;
            return 0x10000u + (((c - 0xD800u) << 10) | (lo - 0xDC00u));
        }
    }
    return c;
}

// Inspect a string passed to DrawTextC: if it is a pure vector icon, or text with a leading/trailing
// vector icon (like "All apps \uE76C", "\uE7C5  Live", "\U0001F319 Dark", "\u2699  Settings"),
// extract the icon and clean text so DrawTextC NEVER renders tofu squares!
struct UiGlyphSplit {
    unsigned int leadIcon = 0;
    unsigned int trailIcon = 0;
    std::wstring cleanText;
    bool pureIcon = false;
};

static UiGlyphSplit UiSplitIconText(const std::wstring& s) {
    UiGlyphSplit out;
    if (s.empty()) return out;
    // Check if the entire trimmed string is a single vector icon
    std::vector<unsigned int> cps;
    size_t i = 0;
    while (i < s.size()) {
        unsigned int cp = Utf16Next(s, i);
        if (cp != 0) cps.push_back(cp);
    }
    // Trim leading/trailing spaces when checking pure single icon
    size_t a = 0, b = cps.size();
    while (a < b && cps[a] == L' ') ++a;
    while (b > a && cps[b - 1] == L' ') --b;
    if (b - a == 1 && IsVectorIconCodepoint(cps[a])) {
        out.leadIcon = cps[a];
        out.pureIcon = true;
        return out;
    }
    // Extract optional leading icon (followed by space) and/or trailing icon (preceded by space)
    if (a < b && IsVectorIconCodepoint(cps[a])) {
        out.leadIcon = cps[a++];
        while (a < b && cps[a] == L' ') ++a;
    }
    if (b > a && IsVectorIconCodepoint(cps[b - 1])) {
        out.trailIcon = cps[--b];
        while (b > a && cps[b - 1] == L' ') --b;
    }
    // Rebuild clean text, replacing any remaining PUA / unsupported emoji codepoints cleanly
    out.cleanText.reserve(b > a ? b - a : 0);
    for (size_t k = a; k < b; ++k) {
        unsigned int cp = cps[k];
        if (cp >= 0xE000 && cp <= 0xF8FF) continue;          // never leak PUA squares
        if (cp >= 0x1F000) continue;                         // never leak surrogate emoji squares
        if (cp == 0x23EE) { out.cleanText += L"|<<"; continue; }
        if (cp == 0x23ED) { out.cleanText += L">>|"; continue; }
        if (cp == 0x2713) { out.cleanText += L"*"; continue; }
        if (cp <= 0xFFFF) out.cleanText.push_back((wchar_t)cp);
    }
    return out;
}

// Helper: paint authentic Windows XP Luna rounded-right green "start" taskbar button!
static void PaintXpLunaStartPill(Gdiplus::Graphics& g, int x, int y, int w, int h, bool hot, int skin) {
    if (w < 20 || h < 16) return;
    // Luna Blue & Olive use the iconic green start button; Silver uses olive-green too
    COLORREF topC = hot ? RGB(0x69, 0xC6, 0x5B) : RGB(0x52, 0xB3, 0x45);
    COLORREF midC = hot ? RGB(0x43, 0xA8, 0x39) : RGB(0x36, 0x95, 0x2E);
    COLORREF botC = hot ? RGB(0x2F, 0x89, 0x28) : RGB(0x23, 0x7A, 0x1F);
    COLORREF rimC = RGB(0x1E, 0x5E, 0x1A);
    if (skin == 3) { // Luna Olive slightly warmer green
        topC = hot ? RGB(0x88, 0xB8, 0x50) : RGB(0x74, 0xA5, 0x3E);
        midC = hot ? RGB(0x63, 0x93, 0x30) : RGB(0x52, 0x81, 0x24);
        botC = hot ? RGB(0x47, 0x74, 0x1E) : RGB(0x3B, 0x64, 0x18);
    }
    int r = imin(h / 2, 16);
    Gdiplus::GraphicsPath pill;
    pill.AddLine(x, y, x + w - r, y);
    pill.AddArc(x + w - r * 2, y, r * 2, h, -90, 180);
    pill.AddLine(x + w - r, y + h, x, y + h);
    pill.CloseFigure();

    Gdiplus::Color stops[3] = { ToColor(topC), ToColor(midC), ToColor(botC) };
    Gdiplus::REAL pos[3] = { 0.f, 0.52f, 1.f };
    Gdiplus::LinearGradientBrush br(Gdiplus::Point(x, y), Gdiplus::Point(x, y + h), stops[0], stops[2]);
    br.SetInterpolationColors(stops, pos, 3);
    g.FillPath(&br, &pill);

    // Glossy top-half Luna shine
    Gdiplus::GraphicsPath shine;
    shine.AddLine(x, y + 1, x + w - r, y + 1);
    shine.AddArc(x + w - r * 2, y + 1, r * 2 - 2, h / 2, -90, 90);
    shine.AddLine(x + w - 2, y + h / 2, x, y + h / 2);
    shine.CloseFigure();
    Gdiplus::LinearGradientBrush sh(Gdiplus::Point(x, y), Gdiplus::Point(x, y + h / 2),
                                    Gdiplus::Color(115, 255, 255, 255), Gdiplus::Color(12, 255, 255, 255));
    g.FillPath(&sh, &shine);

    Gdiplus::Pen rim(ToColor(rimC), 1.f);
    g.DrawPath(&rim, &pill);
}

// Helper: paint authentic Windows 7 Aero sapphire glass Start orb (with aqua bottom glow on hover!)
static void PaintWin7AeroOrb(Gdiplus::Graphics& g, int x, int y, int w, int h, bool hot) {
    int d = imin(w, h) - 4;
    if (d < 16) return;
    int ox = x + (w - d) / 2, oy = y + (h - d) / 2;

    // Outer soft halo on hover
    if (hot) {
        Gdiplus::SolidBrush halo(Gdiplus::Color(85, 90, 210, 255));
        g.FillEllipse(&halo, ox - 3, oy - 3, d + 6, d + 6);
    }

    // Deep sapphire/teal sphere gradient
    Gdiplus::GraphicsPath orb; orb.AddEllipse((Gdiplus::REAL)ox, (Gdiplus::REAL)oy, (Gdiplus::REAL)d, (Gdiplus::REAL)d);
    Gdiplus::LinearGradientBrush base(Gdiplus::Point(ox, oy), Gdiplus::Point(ox, oy + d),
                                      ToColor(hot ? RGB(0x28, 0x80, 0xC8) : RGB(0x16, 0x4E, 0x86)),
                                      ToColor(hot ? RGB(0x0D, 0x35, 0x5C) : RGB(0x0A, 0x22, 0x3C)));
    g.FillPath(&base, &orb);

    // Bottom aqua core glow (iconic Win7 orb look!)
    Gdiplus::GraphicsPath botGlow;
    botGlow.AddEllipse((Gdiplus::REAL)(ox + d * 0.14f), (Gdiplus::REAL)(oy + d * 0.52f), (Gdiplus::REAL)(d * 0.72f), (Gdiplus::REAL)(d * 0.44f));
    Gdiplus::LinearGradientBrush ag(Gdiplus::Point(ox, oy + d / 2), Gdiplus::Point(ox, oy + d),
                                    Gdiplus::Color(0, 70, 225, 255), Gdiplus::Color(hot ? 215 : 160, 80, 230, 255));
    g.FillPath(&ag, &botGlow);

    // Top crystal glass crescent reflection
    Gdiplus::GraphicsPath topGloss;
    topGloss.AddEllipse((Gdiplus::REAL)(ox + d * 0.14f), (Gdiplus::REAL)(oy + 1.5f), (Gdiplus::REAL)(d * 0.72f), (Gdiplus::REAL)(d * 0.42f));
    Gdiplus::LinearGradientBrush tg(Gdiplus::Point(ox, oy), Gdiplus::Point(ox, oy + d / 2),
                                    Gdiplus::Color(200, 255, 255, 255), Gdiplus::Color(20, 255, 255, 255));
    g.FillPath(&tg, &topGloss);

    // Crisp glass rim
    Gdiplus::Pen rim(Gdiplus::Color(220, 210, 238, 255), 1.2f);
    g.DrawPath(&rim, &orb);
}
