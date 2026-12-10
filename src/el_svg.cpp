#include "el_svg.h"
#include "render_image.h"
#include "document_container.h"
#include "css_parser.h"

litehtml::el_svg::el_svg(const document::ptr& doc) :
    html_tag(doc)
{
    m_css->set_display(display_inline_block);
}

void litehtml::el_svg::ensure_loaded()
{
    if(m_svg_id == 0 && !m_source.empty())
    {
        m_svg_id = get_document()->container()->svg_load(m_source.c_str());
    }
}

void litehtml::el_svg::set_svg_source(std::string source)
{
    m_source = std::move(source);
}

void litehtml::el_svg::get_content_size(size& sz, pixel_t /*max_width*/)
{
    ensure_loaded();
    sz = {};
    if(m_svg_id)
    {
        sz = get_document()->container()->svg_size(m_svg_id);
    }
}

bool litehtml::el_svg::is_replaced() const
{
    return true;
}

void litehtml::el_svg::parse_attributes()
{
    html_tag::parse_attributes();
    // https://www.w3.org/TR/SVG2/struct.html#SVGElementWidthAttribute
    const char* str = get_attr("width");
    if(str)
    {
        map_to_dimension_property(_width_, str);
    }

    str = get_attr("height");
    if(str)
    {
        map_to_dimension_property(_height_, str);
    }

    // The fill presentation attribute is a presentational hint: stylesheet rules override it.
    // https://www.w3.org/TR/SVG2/painting.html#FillProperty
    str = get_attr("fill");
    if(str)
    {
        add_attr_property(_fill_, normalize(str, f_componentize | f_remove_whitespace));
    }
}

void litehtml::el_svg::draw(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip, const clipping* clip_chain,
                            const std::shared_ptr<render_item>& ri)
{
    html_tag::draw(hdc, x, y, clip, clip_chain, ri);
    position pos  = ri->pos();
    pos.x        += x;
    pos.y        += y;
    pos.round();

    if(pos.does_intersect(clip) && pos.width > 0_px && pos.height > 0_px)
    {
        ensure_loaded();
        if(m_svg_id)
        {
            // The computed fill carries currentColor unresolved; the container gets the final color.
            const web_color color = css().get_color();
            svg_paint       fill  = css().get_fill();
            if(fill.type == svg_paint::paint_color && fill.color.is_current_color)
            {
                fill = svg_paint(color);
            }
            get_document()->container()->svg_draw(hdc, m_svg_id, pos, color, fill, clip_chain);
        }
    }
}

void litehtml::el_svg::compute_styles(bool recursive)
{
    html_tag::compute_styles(recursive);
    ensure_loaded();
}

std::string litehtml::el_svg::dump_get_name()
{
    return "svg";
}

std::shared_ptr<litehtml::render_item> litehtml::el_svg::create_render_item(
    const std::shared_ptr<render_item>& parent_ri)
{
    if(css().get_display() == display_none)
    {
        return nullptr;
    }
    auto ret = std::make_shared<render_item_image>(shared_from_this());
    ret->parent(parent_ri);
    return ret;
}
