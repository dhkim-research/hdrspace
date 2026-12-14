/*
    src/button.cpp -- [Normal/Toggle/Radio/Popup] Button widget

    NanoGUI was developed by Wenzel Jakob <wenzel.jakob@epfl.ch>.
    The widget drawing code is based on the NanoVG demo application
    by Mikko Mononen.

    All rights reserved. Use of this source code is governed by a
    BSD-style license that can be found in the LICENSE.txt file.
*/

#include <nanogui/button.h>
#include <nanogui/popupbutton.h>
#include <nanogui/theme.h>
#include <nanogui/opengl.h>

NAMESPACE_BEGIN(nanogui)

Button::Button(Widget *parent, std::string_view caption, int icon)
    : Widget(parent), m_caption(caption), m_icon(icon),
      m_icon_position(IconPosition::LeftCentered), m_pushed(false),
      m_flags(NormalButton), m_background_color(Color(0, 0)),
      m_text_color(Color(0, 0)) { }

Vector2i Button::preferred_size_impl(NVGcontext *ctx) const {
    int font_size = m_font_size == -1 ? m_theme->m_button_font_size : m_font_size;
    nvgFontSize(ctx, font_size);
    nvgFontFace(ctx, m_theme->m_button_font.c_str());
    float tw = nvgTextBounds(ctx, 0,0, m_caption.c_str(), nullptr, nullptr);
    float iw = 0.0f, ih = font_size;

    if (m_icon) {
        if (nvg_is_font_icon(m_icon)) {
            ih *= icon_scale();
            nvgFontFace(ctx, "icons");
            nvgFontSize(ctx, ih);
            iw = nvgTextBounds(ctx, 0, 0, utf8(m_icon).data(), nullptr, nullptr)
                + font_size * 0.15f;
        } else {
            int w, h;
            ih *= 0.9f;
            nvgImageSize(ctx, m_icon, &w, &h);
            iw = w * ih / h;
        }
    }
    return Vector2i((int)(tw + iw), font_size) + m_padding;;
}

bool Button::mouse_enter_event(const Vector2i &p, bool enter) {
    Widget::mouse_enter_event(p, enter);
    return true;
}

bool Button::mouse_button_event(const Vector2i &p, int button, bool down, int modifiers) {
    Widget::mouse_button_event(p, button, down, modifiers);
    /* Temporarily increase the reference count of the button in case the
       button causes the parent window to be destructed */
    ref<Button> self = this;

    if (m_enabled == 1 &&
        ((button == GLFW_MOUSE_BUTTON_1 && !(m_flags & MenuButton)) ||
         (button == GLFW_MOUSE_BUTTON_2 &&  (m_flags & MenuButton)))) {
        bool pushed_backup = m_pushed;
        if (down) {
            if (m_flags & RadioButton) {
                if (m_button_group.empty()) {
                    for (auto widget : parent()->children()) {
                        Button *b = dynamic_cast<Button *>(widget);
                        if (b != this && b && (b->flags() & RadioButton) && b->m_pushed) {
                            b->m_pushed = false;
                            if (b->m_change_callback)
                                b->m_change_callback(false);
                        }
                    }
                } else {
                    for (auto b : m_button_group) {
                        if (b != this && (b->flags() & RadioButton) && b->m_pushed) {
                            b->m_pushed = false;
                            if (b->m_change_callback)
                                b->m_change_callback(false);
                        }
                    }
                }
            }
            if (m_flags & PopupButton) {
                for (auto widget : parent()->children()) {
                    Button *b = dynamic_cast<Button *>(widget);
                    if (b != this && b && (b->flags() & PopupButton) && b->m_pushed) {
                        b->m_pushed = false;
                        if (b->m_change_callback)
                            b->m_change_callback(false);
                    }
                }
                dynamic_cast<nanogui::PopupButton*>(this)->popup()->request_focus();
            }
            if (m_flags & ToggleButton)
                m_pushed = !m_pushed;
            else
                m_pushed = true;
        } else if (m_pushed || (m_flags & MenuButton)) {
            if (contains(p) && m_callback)
                m_callback();
            if (m_flags & NormalButton)
                m_pushed = false;
        }
        if (pushed_backup != m_pushed && m_change_callback)
            m_change_callback(m_pushed);

        return true;
    }
    return false;
}

void Button::draw(NVGcontext *ctx) {
    Widget::draw(ctx);

    // Distinguish a change of view from an action without a bevel on each control.
    const bool choice = (m_flags & RadioButton) || ((m_flags & ToggleButton) && !(m_flags & PopupButton));
    const bool hot = m_mouse_focus && m_enabled;
    const bool primary = m_background_color.w() > .95f;
    const bool active = choice && m_pushed && m_enabled;
    const float x = m_pos.x(), y = m_pos.y(), w = m_size.x(), h = m_size.y();
    const bool disclosure = m_icon && m_icon_position == IconPosition::Right && w > 250;
    if (primary || hot || (!choice && h > 20) || active) {
        nvgBeginPath(ctx);
        nvgRoundedRect(ctx, x, y, w, h, 2.5f);
        Color fill = primary ? m_background_color :
                     hot ? Color(62,65,69,255) : choice ? Color(255,255,255,8) :
                     Color(255,255,255, m_background_color.w() > .06f ? 22 : 14);
        if (!m_enabled) fill.w() *= .48f;
        if (primary && hot) {
            for (int i = 0; i < 3; ++i) fill[i] *= m_pushed ? .84f : 1.05f;
        }
        nvgFillColor(ctx, fill);
        nvgFill(ctx);
    }
    if (choice) {
        nvgBeginPath(ctx);
        nvgRect(ctx,x,y+h-1,w,1);
        nvgFillColor(ctx,active && !disclosure ? Color(250,198,101,255) : Color(255,255,255,30));
        nvgFill(ctx);
    }

    int font_size = m_font_size == -1 ? m_theme->m_button_font_size : m_font_size;
    nvgFontSize(ctx, font_size);
    nvgFontFace(ctx, (primary || active) ? "sans-bold" : m_theme->m_button_font.c_str());
    float tw = nvgTextBounds(ctx, 0,0, m_caption.c_str(), nullptr, nullptr);

    Vector2f center = Vector2f(m_pos) + Vector2f(m_size) * 0.5f;
    Vector2f text_pos(center.x() - tw * 0.5f, center.y() - 1);
    NVGcolor text_color =
        m_text_color.w() == 0 ? m_theme->m_text_color : m_text_color;
    if (active && !disclosure) text_color = Color(255,213,132,255);
    if (!m_enabled) text_color = primary ? Color(24,25,27,255) : m_theme->m_disabled_text_color;
    if (disclosure) text_pos.x() = x+1;

    if (m_icon) {
        auto icon = utf8(m_icon);

        float iw, ih = font_size;
        if (nvg_is_font_icon(m_icon)) {
            ih *= icon_scale();
            nvgFontSize(ctx, ih);
            nvgFontFace(ctx, "icons");
            iw = nvgTextBounds(ctx, 0, 0, icon.data(), nullptr, nullptr);
        } else {
            int w, h;
            ih *= 0.9f;
            nvgImageSize(ctx, m_icon, &w, &h);
            iw = w * ih / h;
        }
        if (m_caption != "")
            iw += font_size * 0.15f;
        nvgFillColor(ctx, text_color);
        nvgTextAlign(ctx, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        Vector2f icon_pos = center;
        icon_pos.y() -= 1;

        if (m_icon_position == IconPosition::LeftCentered) {
            icon_pos.x() -= (tw + iw) * 0.5f;
            text_pos.x() += iw * 0.5f;
        } else if (m_icon_position == IconPosition::RightCentered) {
            text_pos.x() -= iw * 0.5f;
            icon_pos.x() += tw * 0.5f;
        } else if (m_icon_position == IconPosition::Left) {
            icon_pos.x() = m_pos.x() + 8;
        } else if (m_icon_position == IconPosition::Right) {
            icon_pos.x() = m_pos.x() + m_size.x() - iw - 8;
        }

        if (nvg_is_font_icon(m_icon)) {
            nvgText(ctx, icon_pos.x(), icon_pos.y()+1, icon.data(), nullptr);
        } else {
            NVGpaint img_paint = nvgImagePattern(ctx,
                    icon_pos.x(), icon_pos.y() - ih/2, iw, ih, 0, m_icon, m_enabled ? 0.5f : 0.25f);

            nvgFillPaint(ctx, img_paint);
            nvgFill(ctx);
        }
    }

    nvgFontSize(ctx, font_size);
    nvgFontFace(ctx, (primary || active) ? "sans-bold" : m_theme->m_button_font.c_str());
    nvgTextAlign(ctx, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(ctx, m_theme->m_text_color_shadow);
    nvgText(ctx, text_pos.x(), text_pos.y(), m_caption.c_str(), nullptr);
    nvgFillColor(ctx, text_color);
    nvgText(ctx, text_pos.x(), text_pos.y() + 1, m_caption.c_str(), nullptr);
}

NAMESPACE_END(nanogui)
