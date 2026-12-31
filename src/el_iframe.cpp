#include "el_iframe.h"
#include "render_image.h"

litehtml::el_iframe::el_iframe(const document::ptr& doc) :
    html_tag(doc)
{
    m_css->set_display(display_inline_block);
}

bool litehtml::el_iframe::is_replaced() const
{
    return true;
}

bool litehtml::el_iframe::has_intrinsic_ratio() const
{
    return false;
}

void litehtml::el_iframe::parse_attributes()
{
    html_tag::parse_attributes();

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
}

void litehtml::el_iframe::get_content_size(size& sz, pixel_t /*max_width*/)
{
    // CSS 2.1 10.3.2 and 10.6.2: the default object size for a replaced element with no
    // intrinsic dimensions is 300x150.
    sz.width  = 300_px;
    sz.height = 150_px;
}

std::string litehtml::el_iframe::dump_get_name()
{
    return "iframe";
}

std::shared_ptr<litehtml::render_item> litehtml::el_iframe::create_render_item(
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
