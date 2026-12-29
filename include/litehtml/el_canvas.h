#ifndef LITEHTML_EL_CANVAS_H
#define LITEHTML_EL_CANVAS_H

#include "html_tag.h"
#include "document.h"
#include "types.h"

namespace litehtml
{
    class el_canvas : public html_tag
    {
        pixel_t m_intrinsic_width  = 300_px;
        pixel_t m_intrinsic_height = 150_px;

      public:
        explicit el_canvas(const document::ptr& doc);

        bool is_replaced() const override;
        void parse_attributes() override;
        void get_content_size(size& sz, pixel_t max_width) override;

        std::string dump_get_name() override;

        std::shared_ptr<render_item> create_render_item(const std::shared_ptr<render_item>& parent_ri) override;
    };
} // namespace litehtml

#endif // LITEHTML_EL_CANVAS_H
