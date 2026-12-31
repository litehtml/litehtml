#ifndef LITEHTML_EL_IFRAME_H
#define LITEHTML_EL_IFRAME_H

#include "html_tag.h"
#include "document.h"
#include "types.h"

namespace litehtml
{
    class el_iframe : public html_tag
    {
      public:
        explicit el_iframe(const document::ptr& doc);

        bool is_replaced() const override;
        bool has_intrinsic_ratio() const override;
        void parse_attributes() override;
        void get_content_size(size& sz, pixel_t max_width) override;

        std::string dump_get_name() override;

        std::shared_ptr<render_item> create_render_item(const std::shared_ptr<render_item>& parent_ri) override;
    };
} // namespace litehtml

#endif // LITEHTML_EL_IFRAME_H
