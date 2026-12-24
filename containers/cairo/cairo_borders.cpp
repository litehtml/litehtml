#include "cairo_borders.h"
#include "litehtml/pixel_type.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <litehtml.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

using litehtml::operator""_px;

namespace
{
    // Finds where the ray from the outer sharp border corner (p0) through the inner sharp padding corner (p1)
    // cuts the ellipse centered at (cx, cy) with radii (rx, ry) and returns its parameter angle.
    bool seam_arc_angle(double p0x, double p0y, double p1x, double p1y, double cx, double cy, double rx, double ry,
                        double& angle)
    {
        if(rx <= 0.0 || ry <= 0.0)
        {
            return false;
        }
        const double dx = p1x - p0x;
        const double dy = p1y - p0y;
        const double ox = p0x - cx;
        const double oy = p0y - cy;
        const double a  = (dx * dx) / (rx * rx) + (dy * dy) / (ry * ry);
        if(a <= 0.0)
        {
            return false;
        }
        const double b    = 2.0 * ((ox * dx) / (rx * rx) + (oy * dy) / (ry * ry));
        const double c    = (ox * ox) / (rx * rx) + (oy * oy) / (ry * ry) - 1.0;
        double       disc = b * b - 4.0 * a * c;
        if(disc < 0.0)
        {
            // A tangent ray (an adjacent border of width 0) can lose the exact zero to rounding.
            if(disc < -1e-12 * (b * b + 4.0 * a * std::abs(c) + 1.0))
            {
                return false;
            }
            disc = 0.0;
        }
        const double root = std::sqrt(disc);
        double       t    = (-b - root) / (2.0 * a);
        if(t < 0.0)
        {
            t = (-b + root) / (2.0 * a);
        }
        if(t < 0.0)
        {
            return false;
        }
        angle = std::atan2(((p0y + t * dy) - cy) / ry, ((p0x + t * dx) - cx) / rx);
        return true;
    }

    // Maps an atan2 result into [0, 2π) for the arc sweeps that start at π.
    double normalize_arc_angle(double angle)
    {
        angle = std::fmod(angle, 2.0 * M_PI);
        if(angle < 0.0)
        {
            angle += 2.0 * M_PI;
        }
        return angle;
    }
} // namespace

void cairo::add_path_arc(cairo_t* cr, double x, double y, double rx, double ry, double a1, double a2, bool neg)
{
    if(rx > 0 && ry > 0)
    {
        cairo_save(cr);

        cairo_translate(cr, x, y);
        cairo_scale(cr, 1, ry / rx);
        cairo_translate(cr, -x, -y);

        if(neg)
        {
            cairo_arc_negative(cr, x, y, rx, a1, a2);
        } else
        {
            cairo_arc(cr, x, y, rx, a1, a2);
        }

        cairo_restore(cr);
    } else
    {
        cairo_move_to(cr, x, y);
    }
}

/**
 * Draw border at the left side. Use the only function to draw all border by using rotation transfer
 * @param cr cairo context
 * @param left left position of the border
 * @param top top position of the border
 * @param bottom bottom position of the border
 * @param data border data
 */
void cairo::border::draw_border()
{
    cairo_save(cr);

    const double left_value   = left.value();
    const double top_value    = top.value();
    const double bottom_value = bottom.value();
    const double width        = border_width.value();

    if(radius_top_x != 0_px && radius_top_y != 0_px)
    {
        const double center_x = left + radius_top_x;
        const double center_y = top + radius_top_y;
        const double outer_rx = radius_top_x.value();
        const double outer_ry = radius_top_y.value();
        // If either inner radius clamps to zero the CSS inner corner is sharp at the padding corner.
        const double inner_rx = std::max(0.0, static_cast<double>(radius_top_x - border_width));
        const double inner_ry = std::max(0.0, static_cast<double>(radius_top_y - top_border_width));

        double outer_angle = M_PI + M_PI / 4.0;
        if(seam_arc_angle(left_value, top_value, left_value + width, top_value + top_border_width.value(), center_x,
                          center_y, outer_rx, outer_ry, outer_angle))
        {
            outer_angle = normalize_arc_angle(outer_angle);
        }

        if(inner_rx > 0.0 && inner_ry > 0.0)
        {
            double inner_angle = outer_angle;
            if(seam_arc_angle(left_value, top_value, left_value + width, top_value + top_border_width.value(), center_x,
                              center_y, inner_rx, inner_ry, inner_angle))
            {
                inner_angle = normalize_arc_angle(inner_angle);
            }
            add_path_arc(cr, center_x, center_y, inner_rx, inner_ry, M_PI, inner_angle, false);
        } else
        {
            cairo_move_to(cr, left_value + width, top_value + top_border_width.value());
            cairo_line_to(cr, center_x + outer_rx * std::cos(outer_angle), center_y + outer_ry * std::sin(outer_angle));
        }

        add_path_arc(cr, center_x, center_y, outer_rx, outer_ry, outer_angle, M_PI, true);
    } else
    {
        cairo_move_to(cr, left + border_width, top + top_border_width);
        cairo_line_to(cr, left, top);
    }

    if(radius_bottom_x != 0_px && radius_bottom_y != 0_px)
    {
        const double center_x = left + radius_bottom_x;
        const double center_y = bottom - radius_bottom_y;
        const double outer_rx = radius_bottom_x.value();
        const double outer_ry = radius_bottom_y.value();
        const double inner_rx = std::max(0.0, static_cast<double>(radius_bottom_x - border_width));
        const double inner_ry = std::max(0.0, static_cast<double>(radius_bottom_y - bottom_border_width));

        cairo_line_to(cr, left, bottom - radius_bottom_y);

        double outer_angle = M_PI - M_PI / 4.0;
        if(seam_arc_angle(left_value, bottom_value, left_value + width, bottom_value - bottom_border_width.value(),
                          center_x, center_y, outer_rx, outer_ry, outer_angle))
        {
            outer_angle = normalize_arc_angle(outer_angle);
        }
        add_path_arc(cr, center_x, center_y, outer_rx, outer_ry, M_PI, outer_angle, true);

        if(inner_rx > 0.0 && inner_ry > 0.0)
        {
            double inner_angle = outer_angle;
            if(seam_arc_angle(left_value, bottom_value, left_value + width, bottom_value - bottom_border_width.value(),
                              center_x, center_y, inner_rx, inner_ry, inner_angle))
            {
                inner_angle = normalize_arc_angle(inner_angle);
            }
            add_path_arc(cr, center_x, center_y, inner_rx, inner_ry, inner_angle, M_PI, false);
        } else
        {
            cairo_line_to(cr, left_value + width, bottom_value - bottom_border_width.value());
        }
    } else
    {
        cairo_line_to(cr, left, bottom);
        cairo_line_to(cr, left + border_width, bottom - bottom_border_width);
    }
    // A rounded corner next to a border of a different width widens the band past this side's stroke,
    // so fill the exact border region instead of clipping a uniform stroke.
    const bool exact_fill =
        style == litehtml::border_style_solid &&
        ((radius_top_x != 0_px && radius_top_y != 0_px && top_border_width != border_width) ||
         (radius_bottom_x != 0_px && radius_bottom_y != 0_px && bottom_border_width != border_width));
    if(exact_fill)
    {
        cairo_close_path(cr);
        set_color(cr, color);
        cairo_fill(cr);
    } else
    {
        cairo_clip(cr);

        switch(style)
        {
        case litehtml::border_style_dotted:
            draw_dotted();
            break;
        case litehtml::border_style_dashed:
            draw_dashed();
            break;
        case litehtml::border_style_double:
            draw_double();
            break;
        case litehtml::border_style_inset:
            draw_inset_outset(true);
            break;
        case litehtml::border_style_outset:
            draw_inset_outset(false);
            break;
        case litehtml::border_style_groove:
            draw_groove_ridge(true);
            break;
        case litehtml::border_style_ridge:
            draw_groove_ridge(false);
            break;
        default:
            draw_solid();
            break;
        }
    }

    cairo_restore(cr);
}

void cairo::border::draw_line(double line_offset, double top_line_offset, double bottom_line_offset)
{
    const double left_value   = left.value();
    const double top_value    = top.value();
    const double bottom_value = bottom.value();
    const double width        = border_width.value();

    const double top_rx = radius_top_x.value() - line_offset;
    const double top_ry = radius_top_y.value() - top_line_offset;
    if(radius_top_x != 0_px && radius_top_y != 0_px && top_rx > 0.0 && top_ry > 0.0)
    {
        const double center_x = left + radius_top_x;
        const double center_y = top + radius_top_y;
        double       angle    = M_PI + M_PI / 4.0;
        if(seam_arc_angle(left_value, top_value, left_value + width, top_value + top_border_width.value(), center_x,
                          center_y, top_rx, top_ry, angle))
        {
            angle = normalize_arc_angle(angle);
        }
        add_path_arc(cr, center_x, center_y, top_rx, top_ry, angle, M_PI, true);
    } else
    {
        cairo_move_to(cr, left_value + line_offset, top_value);
    }

    const double bottom_rx = radius_bottom_x.value() - line_offset;
    const double bottom_ry = radius_bottom_y.value() - bottom_line_offset;
    if(radius_bottom_x != 0_px && radius_bottom_y != 0_px && bottom_rx > 0.0 && bottom_ry > 0.0)
    {
        cairo_line_to(cr, left_value + line_offset, bottom_value - radius_bottom_y.value());

        const double center_x = left + radius_bottom_x;
        const double center_y = bottom - radius_bottom_y;
        double       angle    = M_PI - M_PI / 4.0;
        if(seam_arc_angle(left_value, bottom_value, left_value + width, bottom_value - bottom_border_width.value(),
                          center_x, center_y, bottom_rx, bottom_ry, angle))
        {
            angle = normalize_arc_angle(angle);
        }
        add_path_arc(cr, center_x, center_y, bottom_rx, bottom_ry, M_PI, angle, true);
    } else
    {
        cairo_line_to(cr, left_value + line_offset, bottom_value);
    }
}

void cairo::border::draw_inset_outset(bool is_inset)
{
    litehtml::web_color line_color;
    litehtml::web_color light_color = color;
    litehtml::web_color dark_color  = color.darken(0.33);
    if(color.red == 0 && color.green == 0 && color.blue == 0)
    {
        dark_color.red = dark_color.green = dark_color.blue = 0x4C;
        light_color.red = light_color.green = light_color.blue = 0xB2;
    }

    if(real_side == left_side || real_side == top_side)
    {
        line_color = is_inset ? dark_color : light_color;
    } else
    {
        line_color = is_inset ? light_color : dark_color;
    }
    draw_line(border_width.value() / 2.0, top_border_width.value() / 2.0, bottom_border_width.value() / 2.0);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
    cairo_set_dash(cr, nullptr, 0, 0);
    set_color(cr, line_color);
    cairo_set_line_width(cr, border_width.value());
    cairo_stroke(cr);
}

void cairo::border::draw_double()
{
    if(border_width < 3_px)
    {
        draw_solid();
    } else
    {
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
        cairo_set_dash(cr, nullptr, 0, 0);
        set_color(cr, color);

        double line_width = border_width.value() / 3.0;
        cairo_set_line_width(cr, line_width);
        // draw external line
        draw_line(line_width / 2.0, top_border_width.value() / 6.0, bottom_border_width.value() / 6.0);
        cairo_stroke(cr);
        // draw internal line
        draw_line(border_width.value() - line_width / 2.0, top_border_width.value() - top_border_width.value() / 6.0,
                  bottom_border_width.value() - bottom_border_width.value() / 6.0);
        cairo_stroke(cr);
    }
}

void cairo::border::draw_dashed()
{
    litehtml::pixel_t line_length = std::abs(bottom.value() - top.value());
    if(line_length == 0_px)
    {
        return;
    }

    draw_line(border_width.value() / 2.0, top_border_width.value() / 2.0, bottom_border_width.value() / 2.0);

    litehtml::pixel_t segment_length = border_width * 3;
    int               seg_nums       = static_cast<int>(line_length / segment_length);
    seg_nums                         = std::max(seg_nums, 2);
    if(seg_nums % 2 != 0)
    {
        seg_nums = seg_nums + 1;
    }
    seg_nums++;
    double seg_len = static_cast<double>(line_length) / static_cast<double>(seg_nums);

    std::array<double, 2> dashes = {seg_len, seg_len};
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
    cairo_set_dash(cr, dashes.data(), 2, 0);
    set_color(cr, color);
    cairo_set_line_width(cr, border_width);
    cairo_stroke(cr);
}

void cairo::border::draw_solid()
{
    draw_line(border_width.value() / 2.0, top_border_width.value() / 2.0, bottom_border_width.value() / 2.0);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
    cairo_set_dash(cr, nullptr, 0, 0);
    set_color(cr, color);
    cairo_set_line_width(cr, border_width);
    cairo_stroke(cr);
}

void cairo::border::draw_dotted()
{
    // Zero length line
    if(bottom == top)
    {
        return;
    }

    draw_line(border_width.value() / 2.0, top_border_width.value() / 2.0, bottom_border_width.value() / 2.0);

    double line_length = std::abs(bottom.value() - top.value());

    double dot_size = border_width;
    int    num_dots = static_cast<int>(std::nearbyint(line_length / (dot_size * 2.0)));
    num_dots        = std::max(num_dots, 2);
    if(num_dots % 2 != 0)
    {
        num_dots = num_dots + 1;
    }
    num_dots++;
    double space_len = (line_length - static_cast<double>(border_width)) / (num_dots - 1.0);

    std::array<double, 2> dashes = {0, space_len};
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_dash(cr, dashes.data(), 2, -dot_size / 2.0);

    set_color(cr, color);
    cairo_set_line_width(cr, border_width);
    cairo_stroke(cr);
}

void cairo::border::draw_groove_ridge(bool is_groove)
{
    if(border_width == 1_px)
    {
        draw_solid();
    } else
    {
        litehtml::web_color inner_line_color;
        litehtml::web_color outer_line_color;
        litehtml::web_color light_color = color;
        litehtml::web_color dark_color  = color.darken(0.33);
        if(color.red == 0 && color.green == 0 && color.blue == 0)
        {
            dark_color.red = dark_color.green = dark_color.blue = 0x4C;
            light_color.red = light_color.green = light_color.blue = 0xB2;
        }

        if(real_side == left_side || real_side == top_side)
        {
            outer_line_color = is_groove ? dark_color : light_color;
            inner_line_color = is_groove ? light_color : dark_color;
        } else
        {
            outer_line_color = is_groove ? light_color : dark_color;
            inner_line_color = is_groove ? dark_color : light_color;
        }

        cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
        cairo_set_dash(cr, nullptr, 0, 0);

        double line_width = border_width.value() / 2.0;
        cairo_set_line_width(cr, line_width);
        // draw external line
        draw_line(line_width / 2.0, top_border_width.value() / 4.0, bottom_border_width.value() / 4.0);
        set_color(cr, outer_line_color);
        cairo_stroke(cr);
        // draw internal line
        set_color(cr, inner_line_color);
        draw_line(border_width.value() - line_width / 2.0, top_border_width.value() - top_border_width.value() / 4.0,
                  bottom_border_width.value() - bottom_border_width.value() / 4.0);
        cairo_stroke(cr);
    }
}
