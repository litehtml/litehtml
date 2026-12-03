#ifndef LITEHTML_EL_SVG_H
#define LITEHTML_EL_SVG_H

#include "html_tag.h"
#include "document.h"
#include "types.h"

namespace litehtml
{
    class el_svg : public html_tag
    {
        std::string m_source;
        uint_ptr    m_svg_id = 0;

        void ensure_loaded();

      public:
        explicit el_svg(const document::ptr& doc);

        bool is_replaced() const override;
        void parse_attributes() override;
        void compute_styles(bool recursive = true) override;
        void draw(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip, const clipping* clip_chain,
                  const std::shared_ptr<render_item>& ri) override;
        void get_content_size(size& sz, pixel_t max_width) override;

        void        set_svg_source(std::string source) override;
        std::string dump_get_name() override;

        std::shared_ptr<render_item> create_render_item(const std::shared_ptr<render_item>& parent_ri) override;
    };
} // namespace litehtml

#endif // LITEHTML_EL_SVG_H
