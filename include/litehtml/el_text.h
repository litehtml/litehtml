#ifndef LITEHTML_EL_TEXT_H
#define LITEHTML_EL_TEXT_H

#include "element.h"
#include "document.h"
#include <optional>

namespace litehtml
{
    class el_text : public element
    {
      protected:
        std::string m_text;
        // Text to render instead of m_text (text-transform, collapsed white space, tabs)
        std::optional<std::string> m_transformed_text;
        size                       m_size;
        bool                       m_draw_spaces;
        bool                       m_allows_soft_wrap_before = false;

        const std::string& display_text() const
        {
            return m_transformed_text ? *m_transformed_text : m_text;
        }

      public:
        el_text(const char* text, const document::ptr& doc, bool allows_soft_wrap_before = false);

        void get_text(std::string& text) const override;

        bool allows_soft_wrap_before() const override
        {
            return m_allows_soft_wrap_before;
        }

        const std::string* rendered_text() const override
        {
            return &display_text();
        }
        void compute_styles(bool recursive) override;
        bool is_text() const override
        {
            return true;
        }

        void        draw(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip, const clipping* clip_chain,
                         const std::shared_ptr<render_item>& ri) override;
        std::string dump_get_name() override;

        std::vector<std::tuple<std::string, std::string>> dump_get_attrs() override;

      protected:
        void get_content_size(size& sz, pixel_t max_width) override;
    };
} // namespace litehtml

#endif // LITEHTML_EL_TEXT_H
