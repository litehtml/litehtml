#include "el_canvas.h"
#include "html_microsyntaxes.h"
#include "render_image.h"

litehtml::el_canvas::el_canvas(const document::ptr& doc) :
    html_tag(doc)
{
    m_css->set_display(display_inline_block);
}

bool litehtml::el_canvas::is_replaced() const
{
    return true;
}

void litehtml::el_canvas::parse_attributes()
{
    html_tag::parse_attributes();

    // The HTML canvas intrinsic dimensions default to 300x150 and come from the width/height
    // content attributes; they are not presentational hints for the CSS width/height properties.
    m_intrinsic_width  = 300_px;
    m_intrinsic_height = 150_px;

    if(const char* str = get_attr("width"))
    {
        int value = 300;
        if(html_parse_non_negative_integer(str, value))
        {
            m_intrinsic_width = pixel_t(value);
        }
    }
    if(const char* str = get_attr("height"))
    {
        int value = 150;
        if(html_parse_non_negative_integer(str, value))
        {
            m_intrinsic_height = pixel_t(value);
        }
    }
}

void litehtml::el_canvas::get_content_size(size& sz, pixel_t /*max_width*/)
{
    sz.width  = m_intrinsic_width;
    sz.height = m_intrinsic_height;
}

std::string litehtml::el_canvas::dump_get_name()
{
    return "canvas";
}

std::shared_ptr<litehtml::render_item> litehtml::el_canvas::create_render_item(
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
