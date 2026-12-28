#include "ui/note_art.h"

#include <algorithm>

#include "ui/fluent_geometry.h"

namespace kamil {

namespace {

ComPtr<ID2D1Factory> factory_of(ID2D1RenderTarget* rt) {
    ComPtr<ID2D1Factory> f;
    rt->GetFactory(f.GetAddressOf());
    return f;
}

D2D1_COLOR_F faded(D2D1_COLOR_F c, float a) {
    c.a *= a;
    return c;
}

}  // namespace

ID2D1StrokeStyle* NoteArt::round(ID2D1RenderTarget* rt) {
    if (!round_)
        factory_of(rt)->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND), nullptr, 0,
                                          round_.GetAddressOf());
    return round_.Get();
}

void NoteArt::icon(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, wchar_t glyph, float x, float y, float size, D2D1_COLOR_F color) {
    const FluentIcon* f = find_fluent_icon(glyph);
    if (!f) return;
    auto& geometry = icons_[glyph];
    if (!geometry) geometry = build_fluent_geometry(factory_of(rt).Get(), *f);
    if (!geometry) return;
    D2D1_MATRIX_3X2_F old;
    rt->GetTransform(&old);
    const float k = size / f->view;
    rt->SetTransform(D2D1::Matrix3x2F::Scale(k, k) * D2D1::Matrix3x2F::Translation(x, y) * *D2D1::Matrix3x2F::ReinterpretBaseType(&old));
    brush->SetColor(color);
    rt->FillGeometry(geometry.Get(), brush);
    rt->SetTransform(old);
}

void NoteArt::state(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, const Note& n, float cx, float cy, float size, const NoteColors& c, bool hot, float tick) {
    if (n.info) {
        icon(rt, brush, kMarkNote, cx - size * 0.45f, cy - size * 0.45f, size * 0.9f, c.text_tertiary);
        return;
    }
    const float u = size / 20.f, r = 7.6f * u, stroke = 1.6f * u;
    // The tick, drawn from its short arm on: (6.4, 10.3) (8.9, 12.8) (13.6, 7.6) in a box of 20.
    auto draw_tick = [&](D2D1_COLOR_F color, float k) {
        const D2D1_POINT_2F a = D2D1::Point2F(cx - 3.6f * u, cy + 0.3f * u), b = D2D1::Point2F(cx - 1.1f * u, cy + 2.8f * u), e = D2D1::Point2F(cx + 3.6f * u, cy - 2.4f * u);
        auto part = [](D2D1_POINT_2F p, D2D1_POINT_2F q, float t) { return D2D1::Point2F(p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t); };
        brush->SetColor(color);
        const float first = std::clamp(k / 0.35f, 0.f, 1.f), second = std::clamp((k - 0.35f) / 0.65f, 0.f, 1.f);
        if (first > 0.f) rt->DrawLine(a, part(a, b, first), brush, 1.7f * u, round(rt));
        if (second > 0.f) rt->DrawLine(b, part(b, e, second), brush, 1.7f * u, round(rt));
    };
    if (n.state == NoteState::Done) {
        brush->SetColor(c.green);
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 8.4f * u, 8.4f * u), brush);
        draw_tick(c.surface, tick);
        return;
    }
    const D2D1_COLOR_F ring = hot ? c.green : n.state == NoteState::Doing ? c.accent : n.priority ? c.orange : c.text_tertiary;
    brush->SetColor(ring);
    rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), brush, stroke);
    if (hot) {
        draw_tick(faded(c.green, 0.8f), 1.f);
        return;
    }
    if (n.state == NoteState::Doing) {  // half full
        if (!half_) {
            ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(factory_of(rt)->CreatePathGeometry(half_.GetAddressOf())) && SUCCEEDED(half_->Open(sink.GetAddressOf()))) {
                sink->BeginFigure(D2D1::Point2F(0, -1), D2D1_FIGURE_BEGIN_FILLED);
                constexpr float k = 0.5523f;  // a quarter circle as a curve
                sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(k, -1), D2D1::Point2F(1, -k), D2D1::Point2F(1, 0)));
                sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(1, k), D2D1::Point2F(k, 1), D2D1::Point2F(0, 1)));
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->Close();
            }
        }
        D2D1_MATRIX_3X2_F old;
        rt->GetTransform(&old);
        const float h = 4.9f * u;
        rt->SetTransform(D2D1::Matrix3x2F::Scale(h, h) * D2D1::Matrix3x2F::Translation(cx, cy) * *D2D1::Matrix3x2F::ReinterpretBaseType(&old));
        rt->FillGeometry(half_.Get(), brush);
        rt->SetTransform(old);
    } else if (n.state == NoteState::Waiting) {
        for (const float dx : {-1.8f, 1.8f}) rt->DrawLine(D2D1::Point2F(cx + dx * u, cy - 2.6f * u), D2D1::Point2F(cx + dx * u, cy + 2.6f * u), brush, stroke, round(rt));
    }
}

}  // namespace kamil
