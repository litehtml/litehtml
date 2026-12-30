#ifndef LITEHTML_FLEX_ITEM_H
#define LITEHTML_FLEX_ITEM_H

#include "formatting_context.h"
#include "render_item.h"
#include <optional>

namespace litehtml
{
    class flex_line;

    // Returns whether the item's used flex-basis depends on its content size: an intrinsic
    // flex-basis keyword, or flex-basis:auto with an auto main size.
    bool flex_content_basis(const render_item& el);

    // Clamps a content-box height by the item's definite min/max-height constraints. A
    // percentage constraint is ignored when percentage_base is not definite.
    pixel_t clamp_flex_content_height(const render_item& el, pixel_t content_height,
                                      std::optional<pixel_t> percentage_base);

    enum flex_clamp_state
    {
        flex_clamp_state_unclamped,
        flex_clamp_state_inflexible,
        flex_clamp_state_min_violation,
        flex_clamp_state_max_violation
    };

    /**
     * Base class for flex item
     */
    class flex_item
    {
        std::optional<containing_block_context> m_last_layout;
        position                                m_last_position;
        margins                                 m_last_margins;

      public:
        std::shared_ptr<render_item> el;

        // All sizes should be interpreted as outer/margin-box sizes.
        pixel_t            base_size = 0_px;
        pixel_t            min_size  = 0_px;
        def_value<pixel_t> max_size  = 0_px;
        pixel_t main_size = 0_px; // Holds the outer hypothetical main size before distribute_free_space, and the used
                                  // outer main size after.
        // Whether the post-flexing main size is a definite percentage base (CSS Flexbox 9.8).
        bool main_size_definite = false;

        int     grow                      = 0;
        int     shrink                    = 0;
        pixel_t scaled_flex_shrink_factor = 0;

        bool             frozen               = false;
        bool             stretch_full_width   = false;
        pixel_t          stretch_render_width = 0_px;
        flex_clamp_state clamp_state          = flex_clamp_state_unclamped;

        int order     = 0;
        int src_order = 0;

        def_value<pixel_t> auto_margin_main_start  = 0_px;
        def_value<pixel_t> auto_margin_main_end    = 0_px;
        bool               auto_margin_cross_start = false;
        bool               auto_margin_cross_end   = false;

        flex_align_items align = flex_align_items_auto;

        explicit flex_item(std::shared_ptr<render_item>& _el) :
            el(_el)
        {
        }

        virtual ~flex_item() = default;

        bool operator<(const flex_item& b) const
        {
            if(order < b.order)
            {
                return true;
            }
            if(order == b.order)
            {
                return src_order < b.src_order;
            }
            return false;
        }
        void            init(const litehtml::containing_block_context& self_size, flex_align_items align_items,
                             litehtml::formatting_context* fmt_ctx);
        void            render(pixel_t x, pixel_t y, const containing_block_context& size, formatting_context* fmt_ctx);
        bool            can_reuse_layout() const;
        virtual void    apply_main_auto_margins()                     = 0;
        virtual bool    apply_cross_auto_margins(const flex_line& ln) = 0;
        virtual void    set_main_position(pixel_t pos)                = 0;
        virtual void    set_cross_position(pixel_t pos)               = 0;
        virtual pixel_t get_el_main_size()                            = 0;
        virtual pixel_t get_el_cross_size()                           = 0;

        void    place(flex_line& ln, pixel_t main_pos, const containing_block_context& self_size,
                      formatting_context* fmt_ctx);
        bool    is_stretched_in_single_line() const;
        bool    is_stretched_replaced_width() const;
        bool    is_stretched_replaced_height() const;
        pixel_t get_last_baseline(baseline::_baseline_type type) const;
        pixel_t get_first_baseline(baseline::_baseline_type type) const;

      protected:
        virtual void direction_specific_init(const litehtml::containing_block_context& self_size,
                                             litehtml::formatting_context*             fmt_ctx) = 0;
        virtual void apply_main_size(const containing_block_context& /*self_size*/, formatting_context* /*fmt_ctx*/) {}
        virtual void align_stretch(flex_line& ln, const containing_block_context& self_size,
                                   formatting_context* fmt_ctx)  = 0;
        virtual void align_baseline(flex_line& ln, const containing_block_context& self_size,
                                    formatting_context* fmt_ctx) = 0;
    };

    /**
     * Flex item with "flex-direction: row" or " flex-direction: row-reverse"
     */
    class flex_item_row_direction : public flex_item
    {
      public:
        explicit flex_item_row_direction(std::shared_ptr<render_item>& _el) :
            flex_item(_el)
        {
        }

        void    apply_main_auto_margins() override;
        bool    apply_cross_auto_margins(const flex_line& ln) override;
        void    set_main_position(pixel_t pos) override;
        void    set_cross_position(pixel_t pos) override;
        pixel_t get_el_main_size() override;
        pixel_t get_el_cross_size() override;

      protected:
        void direction_specific_init(const litehtml::containing_block_context& self_size,
                                     litehtml::formatting_context*             fmt_ctx) override;
        void align_stretch(flex_line& ln, const containing_block_context& self_size,
                           formatting_context* fmt_ctx) override;
        void align_baseline(flex_line& ln, const containing_block_context& self_size,
                            formatting_context* fmt_ctx) override;
    };

    /**
     * Flex item with "flex-direction: column" or " flex-direction: column-reverse"
     */
    class flex_item_column_direction : public flex_item
    {
      public:
        explicit flex_item_column_direction(std::shared_ptr<render_item>& _el) :
            flex_item(_el)
        {
        }

        void    apply_main_auto_margins() override;
        bool    apply_cross_auto_margins(const flex_line& ln) override;
        void    set_main_position(pixel_t pos) override;
        void    set_cross_position(pixel_t pos) override;
        pixel_t get_el_main_size() override;
        pixel_t get_el_cross_size() override;

      protected:
        void direction_specific_init(const litehtml::containing_block_context& self_size,
                                     litehtml::formatting_context*             fmt_ctx) override;
        void apply_main_size(const containing_block_context& self_size, formatting_context* fmt_ctx) override;
        void align_stretch(flex_line& ln, const containing_block_context& self_size,
                           formatting_context* fmt_ctx) override;
        void align_baseline(flex_line& ln, const containing_block_context& self_size,
                            formatting_context* fmt_ctx) override;
    };
} // namespace litehtml

#endif // LITEHTML_FLEX_ITEM_H
