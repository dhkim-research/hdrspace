#pragma once

#include <nanogui/widget.h>
#include <nanogui/screen.h>
#include <array>
#include <algorithm>
#include <functional>
#include <string>
#include <vector>

namespace hdrspace::help {

// A frame-local view of the controls. There is deliberately no command or
// mutable processing object in the model, including when exploring alternatives.
struct Stage {
    std::string name, detail;
};
struct Route {
    std::string tool;
    std::array<Stage, 4> steps;
    std::vector<std::pair<std::string, std::string>> settings;
    int fork = 2;
    int rejoin = 0;
    Stage alternative;
    std::string warning;
    void field(std::string name, std::string value) {
        settings.emplace_back(std::move(name), value.empty() ? "Auto" : std::move(value));
    }
};

class WorkflowMap final : public nanogui::Widget {
    struct Hit {
        float x, y, w, h;
        int action;
    };
    std::vector<Hit> hits;
    int selected = -1, hover = -1, pressed = -1, offset = 0, pageSize = 1, lastPage = 0;
    std::string tool, alternative;
    std::function<Route()> snapshot;
    std::function<void(int)> reference;
    enum { More = 5, Prev, Next, Keys, About, Close, Fold };
    std::function<void()> layout;
    bool expanded = false, compact = false;
    int target(nanogui::Vector2i p) const {
        p -= m_pos;
        for (auto &hit : hits)
            if (p.x() >= hit.x && p.y() >= hit.y && p.x() < hit.x + hit.w && p.y() < hit.y + hit.h)
                return hit.action;
        return -1;
    }
    void activate(int id) {
        if (id >= 0 && id < 5)
            selected = id;
        if (id == More) {
            expanded = !expanded;
            offset = 0;
        }
        if (id == Prev || id == Next)
            offset = std::clamp(offset + (id == Prev ? -1 : 1) * pageSize, 0, lastPage);
        if (id == Fold || (compact && id >= 0 && id < 4))
            setCompact(!compact);
        if (id == Close)
            set_visible(false);
        if (id == Keys || id == About)
            reference(id == About ? 1 : 0);
        screen()->redraw();
    }

  public:
    WorkflowMap(Widget *parent, std::function<Route()> read, std::function<void(int)> show,
                std::function<void()> place)
        : Widget(parent), snapshot(std::move(read)), reference(std::move(show)), layout(std::move(place)) {}

    bool isCompact() const { return compact; }
    void setCompact(bool compactLayout) {
        compact = compactLayout;
        hover = pressed = -1;
        hits.clear();
        layout();
        screen()->redraw();
    }

    nanogui::Vector2i foldTarget() const { return testTarget(Fold); }
    nanogui::Vector2i testTarget(int action) const {
        for (const auto &h : hits)
            if (h.action == action)
                return {int(h.x + h.w / 2), int(h.y + h.h / 2)};
        return {-1, -1};
    }
    bool settingsVisible() const { return expanded; }
    bool alternativeSelected() const { return selected == 4; }

    bool mouse_button_event(const nanogui::Vector2i &p, int button, bool down, int) override {
        if (button == 0) {
            int hit = target(p);
            if (down)
                pressed = hit;
            else {
                if (pressed == hit && hit >= 0)
                    activate(hit);
                pressed = -1;
            }
        }
        return true;
    }
    bool mouse_motion_event(const nanogui::Vector2i &p, const nanogui::Vector2i &, int, int) override {
        int hit = target(p);
        if (hit != hover) {
            hover = hit;
            screen()->redraw();
        }
        return true;
    }
    bool scroll_event(const nanogui::Vector2i &, const nanogui::Vector2f &delta) override {
        if (expanded && delta.y() != 0) {
            offset = std::clamp(offset + (delta.y() < 0 ? 1 : -1), 0, lastPage);
            screen()->redraw();
        }
        return true;
    }

    void draw(NVGcontext *c) override {
        const Route r = snapshot();
        if (r.tool != tool) {
            tool = r.tool;
            selected = -1;
            expanded = false;
            offset = 0;
            hover = pressed = -1;
        }
        if (alternative != r.alternative.name && selected == 4)
            selected = -1;
        alternative = r.alternative.name;
        const int active = selected < 0 ? r.fork : selected;
        hits.clear();
        nvgSave(c);
        nvgTranslate(c, m_pos.x(), m_pos.y());
        const float W = width(), H = height();
        const bool compactLayout = W < 590 || H < 635;
        const float pad = compactLayout ? 18 : 30, inner = std::min(W - 2 * pad, 870.f), x = std::round((W - inner) / 2),
                    end = x + inner;
        const auto fg = nvgRGB(234, 236, 237), muted = nvgRGB(165, 174, 179), mint = nvgRGB(99, 218, 188),
                   edge = nvgRGB(56, 62, 65), alt = nvgRGB(116, 126, 130), clear = nvgRGBA(0, 0, 0, 0);
        auto box = [&](float a, float b, float w, float h, NVGcolor fill, NVGcolor border, float radius) {
            nvgBeginPath(c);
            nvgRoundedRect(c, a, b, w, h, radius);
            nvgFillColor(c, fill);
            nvgFill(c);
            if (border.a) {
                nvgStrokeWidth(c, 1);
                nvgStrokeColor(c, border);
                nvgStroke(c);
            }
        };
        auto line = [&](float a, float b, float d, float e, NVGcolor ink, bool dashed = false) {
            const float length = std::max(1.f, std::max(std::abs(d - a), std::abs(e - b)));
            nvgBeginPath(c);
            for (float i = 0; i < length; i += dashed ? 7.f : length) {
                float j = dashed ? std::min(length, i + 3.5f) : length;
                nvgMoveTo(c, a + (d - a) * i / length, b + (e - b) * i / length);
                nvgLineTo(c, a + (d - a) * j / length, b + (e - b) * j / length);
            }
            nvgStrokeWidth(c, 1.2f);
            nvgStrokeColor(c, ink);
            nvgStroke(c);
        };
        auto text = [&](float a, float b, float w, std::string s, float size, NVGcolor ink, bool bold = false,
                        int align = NVG_ALIGN_LEFT) {
            nvgFontFace(c, bold ? "sans-bold" : "sans");
            nvgFontSize(c, size);
            nvgTextAlign(c, align | NVG_ALIGN_MIDDLE);
            nvgFillColor(c, ink);
            auto measure = [&](const std::string &t) {
                return nvgTextBounds(c, 0, 0, t.c_str(), nullptr, nullptr);
            };
            if (s.size() > 192) {
                size_t n = 192;
                while (n && (s[n] & 0xc0) == 0x80)
                    --n;
                s.resize(n);
                s += "…";
            }
            if (measure(s) > w) {
                do {
                    auto n = s.size() - 1;
                    while (n && (s[n] & 0xc0) == 0x80)
                        --n;
                    s.resize(n);
                } while (!s.empty() && measure(s + "…") > w);
                s += "…";
            }
            nvgText(c, std::round(a), std::round(b), s.c_str(), nullptr);
        };
        auto link = [&](float a, float b, float w, int id, const std::string &s) {
            hits.push_back({a, b - 15, w, 30, id});
            if (hover == id)
                box(a, b - 14, w, 28, edge, clear, 4);
            text(a + w / 2, b, w - 4, s, id == Close ? 20 : 13, hover == id ? fg : muted, false, NVG_ALIGN_CENTER);
        };
        box(0, 0, W, H, nvgRGB(25, 27, 29), clear, 0);
        if (compact) {
            const float mid = H / 2, cell = (W - 108) / 4;
            line(0, 0, W, 0, edge);
            link(5, mid, 53, Fold, "Expand");
            for (int i = 0; i < 4; ++i) {
                const float a = 63 + i * cell;
                hits.push_back({a, 0, cell - 10, H, i});
                if (i)
                    text(a - 8, mid, 14, "→", 13, mint, false, NVG_ALIGN_CENTER);
                text(a + cell / 2 - 5, mid, cell - 16, r.steps[i].name, 12, hover == i ? fg : mint, i == active,
                     NVG_ALIGN_CENTER);
            }
            link(W - 36, mid, 31, Close, "×");
            nvgRestore(c);
            return;
        }
        const float y = compactLayout ? 23 : 29;
        text(x, y, 110, "Help", 14, fg, true);
        link(end - 282, y, 88, Fold, "Collapse");
        link(end - 192, y, 88, Keys, "Shortcuts");
        link(end - 102, y, 62, About, "About");
        link(end - 32, y, 32, Close, "×");
        line(x, 2 * y, end, 2 * y, edge);
        const float title = 2 * y + (compactLayout ? 27 : 40);
        text(x, title, inner - 165, r.tool, compactLayout ? 20 : 23, fg, true);
        line(end - 157, title, end - 139, title, mint);
        text(end - 132, title, 52, "Live", 12, mint);
        line(end - 94, title, end - 74, title, alt, true);
        text(end - 67, title, 68, "Alternative", 12, muted);
        const float fields = title + (compactLayout ? 33 : 46);
        for (int i = 0; i < 3 && i < (int)r.settings.size(); ++i) {
            float a = x + i * inner / 3;
            text(a, fields, inner / 3 - 8, r.settings[i].first, 12, muted);
            text(a, fields + 21, inner / 3 - 8, r.settings[i].second, compactLayout ? 13 : 15, fg, true);
        }
        const float gap = compactLayout ? 19 : 29, w = (inner - gap * 3) / 4, h = compactLayout ? 43 : 51;
        const float row = fields + (compactLayout ? 70 : 94), branch = row + h + (compactLayout ? 21 : 32);
        auto arrow = [&](float a, float b, float d, float e, NVGcolor col, bool dash) {
            line(a, b, d, e, col, dash);
            nvgBeginPath(c);
            nvgMoveTo(c, d, e);
            nvgLineTo(c, d - 6, e - 3.5f);
            nvgLineTo(c, d - 6, e + 3.5f);
            nvgClosePath(c);
            nvgFillColor(c, col);
            nvgFill(c);
        };
        auto node = [&](int id, float a, float b, const Stage &step) {
            const bool other = id == 4, chosen = active == id;
            hits.push_back({a, b - h / 2, w, h, id});
            auto color = other ? alt : mint;
            box(a, b - h / 2, w, h,
                chosen        ? (other ? edge : nvgRGB(35, 70, 63))
                : hover == id ? nvgRGB(42, 55, 54)
                : other       ? clear
                              : nvgRGB(29, 43, 42),
                chosen || hover == id ? color
                : other               ? clear
                                      : nvgRGB(54, 122, 107),
                5);
            if (other && hover != id && !chosen) {
                for (int i : {-1, 1}) {
                    line(a + 2, b + i * h / 2, a + w - 2, b + i * h / 2, alt, true);
                    line(a + w * (1 + i) / 2, b - h / 2 + 2, a + w * (1 + i) / 2, b + h / 2 - 2, alt, true);
                }
            }
            const float font = compactLayout ? 13 : 14;
            nvgFontFace(c, "sans");
            nvgFontSize(c, font);
            std::string label = step.name;
            auto split = label.find(' ', label.size() / 3);
            if (split == std::string::npos)
                split = label.find(' ');
            if (split != std::string::npos && nvgTextBounds(c, 0, 0, label.c_str(), nullptr, nullptr) > w - 14) {
                text(a + w / 2, b - 8, w - 8, label.substr(0, split), 12, fg, chosen, NVG_ALIGN_CENTER);
                text(a + w / 2, b + 8, w - 8, label.substr(split + 1), 12, fg, chosen, NVG_ALIGN_CENTER);
            } else
                text(a + w / 2, b, w - 8, label, font, other && !chosen ? muted : fg, chosen, NVG_ALIGN_CENTER);
        };
        for (int i = 0; i < 4; ++i) {
            const float a = x + i * (w + gap);
            node(i, a, row, r.steps[i]);
            if (i < 3)
                arrow(a + w, row, a + w + gap - 1, row, mint, false);
        }
        const float a = x + r.fork * (w + gap);
        node(4, a, branch, r.alternative);
        line(a - gap / 2, row, a - gap / 2, branch, alt, true);
        arrow(a - gap / 2, branch, a - 1, branch, alt, true);
        if (r.fork < 3) {
            const float join = a + w + gap / 2 + (r.rejoin ? r.rejoin - r.fork - 1 : 0) * (gap + w);
            line(a + w, branch, join, branch, alt, true);
            line(join, branch, join, row, alt, true);
        }
        if (r.steps[3].name == "Blocked") {
            box(x + 3 * (w + gap), row - h / 2, w, h, nvgRGB(67, 49, 31), nvgRGB(231, 178, 103), 5);
            text(end - w / 2, row, w - 6, "Blocked", 14, fg, true, NVG_ALIGN_CENTER);
        }
        const float divider = branch + h / 2 + (compactLayout ? 20 : 30);
        line(x, divider, end, divider, edge);
        auto &stage = active == 4 ? r.alternative : r.steps[active];
        text(x, divider + 26, inner - 112, stage.name, 16, fg, true);
        text(end, divider + 26, 110, active == 4 ? "Alternative" : std::to_string(active + 1) + "  /  4", 13,
             active == 4 ? muted : mint, false, NVG_ALIGN_RIGHT);
        nvgFontFace(c, "sans");
        nvgFontSize(c, compactLayout ? 13 : 14);
        nvgTextLineHeight(c, 1.24f);
        nvgTextAlign(c, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
        nvgFillColor(c, fg);
        nvgTextBox(c, x, divider + 45, inner, stage.detail.c_str(), nullptr);
        const float details = divider + (compactLayout ? 104 : 116);
        if (!r.warning.empty())
            text(x, details - 19, inner, r.warning, 12, nvgRGB(250, 197, 100));
        line(x, details, end, details, edge);
        link(x - 6, details + 20, 119, More, expanded ? "−   Settings" : "+   Settings");
        const int count = int(r.settings.size());
        if (expanded) {
            pageSize = std::max(1, int((H - details - 47) / 25)) * 2;
            lastPage = std::max(0, ((count - 1) / pageSize) * pageSize);
            offset = std::clamp(offset, 0, lastPage);
            if (count > pageSize) {
                link(end - 96, details + 20, 46, Prev, "Prev");
                link(end - 46, details + 20, 46, Next, "Next");
                text(end - 105, details + 20, 112,
                     std::to_string(offset + 1) + "–" + std::to_string(std::min(count, offset + pageSize)) +
                         " / " + std::to_string(count),
                     12, muted, false, NVG_ALIGN_RIGHT);
            }
            for (int i = 0; i < pageSize && i + offset < count; ++i) {
                auto &f = r.settings[i + offset];
                float col = inner / 2 - 13, l = x + (i % 2) * (col + 26), top = details + 50 + i / 2 * 25;
                text(l, top, col * .49f, f.first, 12, muted);
                text(l + col, top, col * .49f, f.second, 13, fg, false, NVG_ALIGN_RIGHT);
            }
        } else
            text(end, details + 20, inner - 130, "Select a step to see what it does.", 12, muted, false,
                 NVG_ALIGN_RIGHT);
        nvgRestore(c);
    }
};
} // namespace hdrspace::help
