/*
    nanogui/slider.cpp -- Fractional slider widget with mouse control

    NanoGUI was developed by Wenzel Jakob <wenzel.jakob@epfl.ch>.
    The widget drawing code is based on the NanoVG demo application
    by Mikko Mononen.

    All rights reserved. Use of this source code is governed by a
    BSD-style license that can be found in the LICENSE.txt file.
*/

#include <nanogui/slider.h>
#include <nanogui/theme.h>
#include <nanogui/opengl.h>

NAMESPACE_BEGIN(nanogui)

Slider::Slider(Widget *parent)
    : Widget(parent), m_value(0.0f), m_range(0.f, 1.f),
      m_highlighted_range(0.f, 0.f) {
    m_highlight_color = Color(255, 80, 80, 70);
}

Vector2i Slider::preferred_size_impl(NVGcontext *) const {
    return Vector2i(70, 16);
}

bool Slider::mouse_drag_event(const Vector2i &p, const Vector2i & /* rel */,
                              int /* button */, int /* modifiers */) {
    if (!m_enabled)
        return false;

    const float kr = (int) (m_size.y() * 0.4f), kshadow = 3;
    const float start_x = kr + kshadow + m_pos.x() - 1;
    const float width_x = m_size.x() - 2 * (kr + kshadow);

    float value = (p.x() - start_x) / width_x, old_value = m_value;
    value = value * (m_range.second - m_range.first) + m_range.first;
    m_value = std::min(std::max(value, m_range.first), m_range.second);
    if (m_callback && m_value != old_value)
        m_callback(m_value);
    return true;
}

bool Slider::mouse_button_event(const Vector2i &p, int /* button */, bool down, int /* modifiers */) {
    if (!m_enabled)
        return false;

    if (!down) {
        if (m_final_callback)
            m_final_callback(m_value);
        return false;
    }

    const float kr = (int) (m_size.y() * 0.4f), kshadow = 3;
    const float start_x = kr + kshadow + m_pos.x() - 1;
    const float width_x = m_size.x() - 2 * (kr + kshadow);

    float value = (p.x() - start_x) / width_x, old_value = m_value;
    value = value * (m_range.second - m_range.first) + m_range.first;
    m_value = std::min(std::max(value, m_range.first), m_range.second);
    if (m_callback && m_value != old_value)
        m_callback(m_value);
    return true;
}

void Slider::draw(NVGcontext* ctx) {
    Vector2f center = Vector2f(m_pos) + Vector2f(m_size) * 0.5f;
    float kr = (int) (m_size.y() * 0.4f), kshadow = 3;

    float start_x = kr + kshadow + m_pos.x();
    float width_x = m_size.x() - 2*(kr+kshadow);

    Vector2f knob_pos(start_x + (m_value - m_range.first) /
            (m_range.second - m_range.first) * width_x,
            center.y() + 0.5f);

    nvgBeginPath(ctx);
    nvgRect(ctx, start_x, center.y() - 0.5f, width_x, 1.5f);
    nvgFillColor(ctx, Color(255, m_enabled ? 63 : 24));
    nvgFill(ctx);
    if (m_enabled) {
        nvgBeginPath(ctx);
        nvgRect(ctx, start_x, center.y() - 0.5f, knob_pos.x() - start_x, 1.5f);
        nvgFillColor(ctx, Color(243, 195, 104, 245));
        nvgFill(ctx);
    }

    if (m_highlighted_range.second != m_highlighted_range.first) {
        nvgBeginPath(ctx);
        nvgRoundedRect(ctx, start_x + m_highlighted_range.first * m_size.x(),
                       center.y() - kshadow + 1,
                       width_x *
                           (m_highlighted_range.second - m_highlighted_range.first),
                       kshadow * 2, 2);
        nvgFillColor(ctx, m_highlight_color);
        nvgFill(ctx);
    }

    nvgBeginPath(ctx);
    nvgCircle(ctx, knob_pos.x(), knob_pos.y(), m_mouse_focus && m_enabled ? 5.f : 4.f);
    nvgFillColor(ctx, Color(238, m_enabled ? 255 : 95));
    nvgFill(ctx);
}

NAMESPACE_END(nanogui)
