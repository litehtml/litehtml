#ifndef LITEHTML_FLEX_LINE_H
#define LITEHTML_FLEX_LINE_H

#include "formatting_context.h"

namespace litehtml
{
    class flex_item;

    class flex_line
    {
      public:
        std::vector<std::shared_ptr<flex_item>> items;
        pixel_t                               cross_start = 0; // for row direction: top. for column direction: left
        pixel_t  first_baseline_left = 0_px; // column direction: common left border edge of first-baseline items
        pixel_t  last_baseline_left  = 0_px; // column direction: common left border edge of last-baseline items
        pixel_t  main_size            = 0; // sum of all items main size, initially the sum of hypothetical main sizes
        pixel_t  cross_size           = 0; // sum of all items cross size
        pixel_t  intrinsic_cross_size = 0_px; // item-derived cross size used for intrinsic width
        pixel_t  base_size            = 0;
        int      num_auto_margin_main_start = 0; // number of items with auto margin left/top
        int      num_auto_margin_main_end   = 0; // number of items with auto margin right/bottom
        baseline first_baseline;
        baseline last_baseline;
        bool     reverse_main;
        bool     reverse_cross;
        bool     logical_main_reverse;
        bool     logical_cross_reverse;
        bool     cross_is_horizontal;
        pixel_t  main_gap;

        flex_line(bool _reverse_main, bool _reverse_cross, bool _logical_main_reverse, bool _logical_cross_reverse,
                  bool _cross_is_horizontal, pixel_t _main_gap) :
            reverse_main(_reverse_main),
            reverse_cross(_reverse_cross),
            logical_main_reverse(_logical_main_reverse),
            logical_cross_reverse(_logical_cross_reverse),
            cross_is_horizontal(_cross_is_horizontal),
            main_gap(_main_gap)
        {
        }

        pixel_t gap_size() const
        {
            return items.size() > 1 ? main_gap * static_cast<int>(items.size() - 1) : 0_px;
        }

        void    init(pixel_t container_main_size, bool fit_container, bool is_row_direction, bool single_line,
                     bool stretch_to_height, const litehtml::containing_block_context& self_size,
                     litehtml::formatting_context* fmt_ctx);
        bool    distribute_main_auto_margins(pixel_t free_main_size);
        pixel_t calculate_items_position(pixel_t container_main_size, flex_justify_content justify_content,
                                         bool is_row_direction, const containing_block_context& self_size,
                                         formatting_context* fmt_ctx);

      protected:
        void calc_baseline_positions();
        void distribute_free_space(pixel_t container_main_size);
        void distribute_free_space_grow(pixel_t container_main_size);
        void distribute_free_space_shrink(pixel_t container_main_size);
        bool fix_min_max_violations();
    };
} // namespace litehtml

#endif // LITEHTML_FLEX_LINE_H
