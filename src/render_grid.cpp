#include "render_grid.h"
#include <algorithm>
#include <functional>

namespace litehtml
{
    namespace
    {
        grid_item_placement item_placement(const std::shared_ptr<render_item>& item)
        {
            grid_item_placement placement{
                {item->css().get_grid_column_start(), item->css().get_grid_column_end()},
                {item->css().get_grid_row_start(),    item->css().get_grid_row_end()   },
                item->css().get_order()
            };
            if(is_one_of(item->css().get_display(), display_grid, display_inline_grid))
            {
                auto apply_subgrid_span = [](grid_placement& axis, const grid_track_list& tracks) {
                    if(!tracks.is_subgrid())
                    {
                        return;
                    }
                    const auto span = static_cast<int>(std::min<size_t>(tracks.subgrid_explicit_span(), 1024));
                    if(axis.start.type != grid_line_type::span && axis.end.type == grid_line_type::automatic)
                    {
                        axis.end = {grid_line_type::span, span};
                    } else if(axis.start.type == grid_line_type::automatic && axis.end.type == grid_line_type::line)
                    {
                        axis.start = {grid_line_type::span, span};
                    }
                };
                apply_subgrid_span(placement.columns, item->css().get_grid_template_columns());
                apply_subgrid_span(placement.rows, item->css().get_grid_template_rows());
            }
            return placement;
        }

        void add_area_line_names(grid_track_list& columns, grid_track_list& rows, const grid_template_areas& areas)
        {
            for(const auto& entry : areas.areas)
            {
                const auto& area  = entry.second;
                const auto  start = entry.first + "-start";
                const auto  end   = entry.first + "-end";
                columns.add_line_names(static_cast<size_t>(area.column_start), {start});
                columns.add_line_names(static_cast<size_t>(area.column_end), {end});
                rows.add_line_names(static_cast<size_t>(area.row_start), {start});
                rows.add_line_names(static_cast<size_t>(area.row_end), {end});
            }
        }

        struct track_state
        {
            grid_track_size definition;
            pixel_t         size;
            pixel_t         target;
            bool            collapsed = false;
        };

        bool has_percentage_track(const std::vector<track_state>& tracks)
        {
            for(const auto& track : tracks)
            {
                const auto has_percentage = [](const grid_breadth& breadth) {
                    return is_one_of(breadth.type, grid_breadth_type::length, grid_breadth_type::fit_content) &&
                           breadth.length.has_percentage();
                };
                if(has_percentage(track.definition.min) || has_percentage(track.definition.max))
                {
                    return true;
                }
            }
            return false;
        }

        struct flex_row_contribution
        {
            int     first;
            int     last;
            pixel_t contribution;
        };

        pixel_t gap_before(const std::vector<track_state>& tracks, int index, pixel_t gap)
        {
            if(index <= 0 || index >= static_cast<int>(tracks.size()) ||
               tracks[static_cast<size_t>(index)].collapsed)
            {
                return 0_px;
            }
            // Collapsed tracks take no gutter, but the remaining non-collapsed tracks keep one
            // gutter between them even when collapsed tracks originally separated them.
            for(int previous = index - 1; previous >= 0; --previous)
            {
                if(!tracks[static_cast<size_t>(previous)].collapsed)
                {
                    return gap;
                }
            }
            return 0_px;
        }

        pixel_t gap_extent(const std::vector<track_state>& tracks, pixel_t gap)
        {
            pixel_t extent = 0_px;
            for(int index = 1; index < static_cast<int>(tracks.size()); ++index)
            {
                extent += gap_before(tracks, index, gap);
            }
            return extent;
        }

        bool spans_flexible_track(const std::vector<track_state>& tracks, int first, int last)
        {
            for(int index = first; index < last; ++index)
            {
                if(tracks[static_cast<size_t>(index)].definition.max.type == grid_breadth_type::fraction)
                {
                    return true;
                }
            }
            return false;
        }

        bool contribution_eligible(const grid_track_size& definition, bool definite, bool max_content_only,
                                   bool max_intrinsic, bool skip_automatic_minimum)
        {
            const auto type = definition.min.type;
            return (type != grid_breadth_type::length || (definition.min.length.has_percentage() && !definite)) &&
                   (!max_content_only || type == grid_breadth_type::max_content) &&
                   (!max_intrinsic || definition.max.type != grid_breadth_type::min_content) &&
                   (!skip_automatic_minimum || type != grid_breadth_type::automatic);
        }

        void add_flexible_contribution(std::vector<track_state>& tracks, int first, int last, pixel_t contribution,
                                       pixel_t gap, bool definite, bool max_content_only, bool max_intrinsic,
                                       bool skip_automatic_minimum)
        {
            pixel_t             current    = gap * std::max(0, last - first - 1);
            float               factor_sum = 0;
            std::vector<size_t> affected;
            for(int index = first; index < last; ++index)
            {
                auto& track = tracks[static_cast<size_t>(index)];
                current += track.size;
                if(track.definition.max.type == grid_breadth_type::fraction &&
                   contribution_eligible(track.definition, definite, max_content_only, max_intrinsic,
                                         skip_automatic_minimum))
                {
                    affected.push_back(static_cast<size_t>(index));
                    factor_sum += track.definition.max.fraction;
                }
            }
            if(affected.empty() || current >= contribution)
            {
                return;
            }
            const auto extra = contribution - current;
            if(factor_sum >= 1.0f)
            {
                for(const auto index : affected)
                {
                    tracks[index].size += extra * tracks[index].definition.max.fraction / factor_sum;
                }
            } else
            {
                // CSS Grid 11.5.4: below a total flex factor of one, the remaining space is split equally.
                const auto equally = extra * ((1.0f - factor_sum) / static_cast<float>(affected.size()));
                for(const auto index : affected)
                {
                    tracks[index].size += extra * tracks[index].definition.max.fraction + equally;
                }
            }
        }

        pixel_t breadth_length(const grid_breadth& breadth, pixel_t available, bool definite)
        {
            if((breadth.type != grid_breadth_type::length && breadth.type != grid_breadth_type::fit_content) ||
               (breadth.length.has_percentage() && !definite))
            {
                return 0_px;
            }
            return breadth.length.calc_percent(available);
        }

        std::vector<track_state> make_tracks(const grid_track_list& explicit_tracks, const grid_track_list& implicit,
                                             int first, int last, pixel_t available, bool definite)
        {
            std::vector<track_state> tracks;
            const grid_track_size    auto_track{};
            for(int index = first; index < last; ++index)
            {
                const grid_track_size* definition = &auto_track;
                if(index >= 0 && index < static_cast<int>(explicit_tracks.size()))
                {
                    definition = &explicit_tracks[static_cast<size_t>(index)];
                } else if(!implicit.empty())
                {
                    const auto pattern_size  = static_cast<int>(implicit.size());
                    const auto pattern_index = index < 0
                                                   ? (index % pattern_size + pattern_size) % pattern_size
                                                   : (index - static_cast<int>(explicit_tracks.size())) % pattern_size;
                    definition               = &implicit[static_cast<size_t>(pattern_index)];
                }
                auto initial = breadth_length(definition->min, available, definite);
                tracks.push_back({*definition, initial, initial, false});
            }
            return tracks;
        }

        void add_contribution(std::vector<track_state>& tracks, int first, int last, pixel_t contribution, pixel_t gap,
                              pixel_t available, bool definite, bool max_content_only = false,
                              bool max_intrinsic = false, bool skip_automatic_minimum = false)
        {
            if(spans_flexible_track(tracks, first, last))
            {
                // CSS Grid 11.5.4: items spanning flexible tracks only grow those tracks, with the
                // other spanned tracks treated as fixed.
                add_flexible_contribution(tracks, first, last, contribution, gap, definite, max_content_only,
                                          max_intrinsic, skip_automatic_minimum);
                return;
            }
            const auto eligible = [&](const grid_track_size& definition) {
                return contribution_eligible(definition, definite, max_content_only, max_intrinsic,
                                             skip_automatic_minimum);
            };
            for(int iteration = first; iteration < last; ++iteration)
            {
                pixel_t current  = gap * std::max(0, last - first - 1);
                int     growable = 0;
                for(int index = first; index < last; ++index)
                {
                    auto& track  = tracks[static_cast<size_t>(index)];
                    current     += track.size;
                    bool capped  = track.definition.min.type == grid_breadth_type::automatic &&
                                   (track.definition.max.type == grid_breadth_type::length ||
                                    (max_intrinsic && track.definition.max.type == grid_breadth_type::fit_content)) &&
                                   (!track.definition.max.length.has_percentage() || definite) &&
                                   track.size >= breadth_length(track.definition.max, available, definite);
                    if(eligible(track.definition) && !capped)
                    {
                        ++growable;
                    }
                }
                if(growable == 0 || current >= contribution)
                {
                    return;
                }
                auto addition = (contribution - current) / growable;
                for(int index = first; index < last; ++index)
                {
                    auto& track = tracks[static_cast<size_t>(index)];
                    auto  type  = track.definition.min.type;
                    if(!eligible(track.definition))
                    {
                        continue;
                    }
                    if(type == grid_breadth_type::automatic &&
                       (track.definition.max.type == grid_breadth_type::length ||
                        (max_intrinsic && track.definition.max.type == grid_breadth_type::fit_content)) &&
                       (!track.definition.max.length.has_percentage() || definite))
                    {
                        auto limit = breadth_length(track.definition.max, available, definite);
                        track.size = std::min(track.size + addition, std::max(track.size, limit));
                    } else
                    {
                        track.size += addition;
                    }
                }
            }
        }

        void add_column_minimum(std::vector<track_state>& tracks, int first, int last,
                                const std::shared_ptr<render_item>& item, pixel_t gap, pixel_t available, bool definite)
        {
            const auto  intrinsic = item->get_intrinsic_min_size().width;
            const auto& min_width = item->css().get_min_width();
            const auto& width     = item->css().get_width();
            if(last - first <= 1 || !spans_flexible_track(tracks, first, last) ||
               (!width.is_auto_or_none() && !width.has_percentage()))
            {
                add_contribution(tracks, first, last, intrinsic, gap, available, definite);
                return;
            }

            // A multi-track item crossing a flexible track has a zero automatic minimum. Its outer
            // offsets and explicit minimum still contribute, while intrinsic track minimums use content.
            auto minimum = item->content_offset_width();
            if(!min_width.is_auto_or_none())
            {
                const auto value = min_width.is_intrinsic_sizing()
                                       ? item->resolve_intrinsic_width(min_width, available)
                                       : min_width.calc_percent(min_width.has_percentage() ? 0_px : available);
                minimum = std::max(value, item->box_sizing_width()) + item->render_offset_width();
            }
            add_contribution(tracks, first, last, minimum, gap, available, definite);
            add_contribution(tracks, first, last, intrinsic, gap, available, definite, false, false, true);
        }

        void add_max_contribution(std::vector<track_state>& tracks, int first, int last, pixel_t contribution,
                                  pixel_t gap, pixel_t available, bool definite, bool max_content_only)
        {
            if(spans_flexible_track(tracks, first, last))
            {
                return;
            }
            for(int iteration = first; iteration < last; ++iteration)
            {
                pixel_t current  = gap * std::max(0, last - first - 1);
                int     growable = 0;
                for(int index = first; index < last; ++index)
                {
                    auto& track    = tracks[static_cast<size_t>(index)];
                    track.target   = std::max(track.target, track.size);
                    current       += track.target;
                    auto type      = track.definition.max.type;
                    bool eligible  = type == grid_breadth_type::automatic || type == grid_breadth_type::max_content ||
                                     type == grid_breadth_type::fit_content ||
                                     (!max_content_only && type == grid_breadth_type::min_content);
                    bool capped =
                        type == grid_breadth_type::fit_content &&
                        (!track.definition.max.length.has_percentage() || definite) &&
                        track.target >= std::max(track.size, breadth_length(track.definition.max, available, definite));
                    if(eligible && !capped)
                    {
                        ++growable;
                    }
                }
                if(growable == 0 || current >= contribution)
                {
                    return;
                }
                auto addition = (contribution - current) / growable;
                for(int index = first; index < last; ++index)
                {
                    auto& track = tracks[static_cast<size_t>(index)];
                    auto  type  = track.definition.max.type;
                    if(type == grid_breadth_type::fit_content &&
                       (!track.definition.max.length.has_percentage() || definite))
                    {
                        auto limit   = std::max(track.size, breadth_length(track.definition.max, available, definite));
                        track.target = std::min(track.target + addition, std::max(track.target, limit));
                    } else if(type == grid_breadth_type::automatic || type == grid_breadth_type::max_content ||
                              type == grid_breadth_type::fit_content ||
                              (!max_content_only && type == grid_breadth_type::min_content))
                    {
                        track.target += addition;
                    }
                }
            }
        }

        // CSS Grid 12.7: when the block-size is indefinite, flexible tracks use the largest "find the
        // size of an fr" result from the flexible-track base sizes and every item crossing a flexible
        // track. This is the row-axis counterpart of the intrinsic-column pass in calc_intrinsic_size().
        void apply_indefinite_flexible_rows(std::vector<track_state>& tracks,
                                            const std::vector<flex_row_contribution>& items, pixel_t gap)
        {
            if(tracks.empty())
            {
                return;
            }
            for(auto& track : tracks)
            {
                if(track.definition.max.type != grid_breadth_type::fraction)
                {
                    track.size = std::max(track.size, track.target);
                    if(track.definition.max.type == grid_breadth_type::length &&
                       !track.definition.max.length.has_percentage())
                    {
                        track.size = std::max(track.size, breadth_length(track.definition.max, 0_px, false));
                    }
                }
            }

            float fraction_size = 0;
            for(const auto& track : tracks)
            {
                const auto fraction = track.definition.max.fraction;
                if(track.definition.max.type != grid_breadth_type::fraction || fraction <= 0)
                {
                    continue;
                }
                const float candidate = fraction > 1.0f ? track.size.value() / fraction : track.size.value();
                fraction_size            = std::max(fraction_size, candidate);
            }
            for(const auto& item : items)
            {
                if(item.first >= item.last || item.first < 0 || item.last > static_cast<int>(tracks.size()))
                {
                    continue;
                }
                float   factor_sum = 0;
                pixel_t inflexible = gap * std::max(0, item.last - item.first - 1);
                for(int index = item.first; index < item.last; ++index)
                {
                    const auto& track = tracks[static_cast<size_t>(index)];
                    if(track.definition.max.type == grid_breadth_type::fraction)
                    {
                        factor_sum += track.definition.max.fraction;
                    } else
                    {
                        inflexible += track.size;
                    }
                }
                if(factor_sum <= 0)
                {
                    continue;
                }
                const auto space = std::max(0_px, item.contribution - inflexible);
                fraction_size    = std::max(fraction_size, space.value() / std::max(1.0f, factor_sum));
            }
            for(auto& track : tracks)
            {
                const auto fraction = track.definition.max.fraction;
                if(track.definition.max.type != grid_breadth_type::fraction || fraction <= 0)
                {
                    continue;
                }
                track.size   = std::max(track.size, pixel_t(fraction_size * fraction));
                track.target = std::max(track.target, track.size);
            }
        }

        void finish_tracks(std::vector<track_state>& tracks, pixel_t available, pixel_t gap, bool definite,
                           bool stretch)
        {
            if(tracks.empty())
            {
                return;
            }
            if(!definite)
            {
                float fraction_size = 0;
                for(auto& track : tracks)
                {
                    track.size = std::max(track.size, track.target);
                    if(track.definition.max.type == grid_breadth_type::length &&
                       !track.definition.max.length.has_percentage())
                    {
                        track.size = std::max(track.size, breadth_length(track.definition.max, available, false));
                    } else if(track.definition.max.type == grid_breadth_type::fraction &&
                              track.definition.max.fraction > 0)
                    {
                        const auto fraction = track.definition.max.fraction;
                        const float candidate =
                            fraction > 1.0f ? track.size.value() / fraction : track.size.value();
                        fraction_size = std::max(fraction_size, candidate);
                    }
                }
                for(auto& track : tracks)
                {
                    if(track.definition.max.type == grid_breadth_type::fraction)
                    {
                        track.size = std::max(track.size, pixel_t(fraction_size * track.definition.max.fraction));
                    }
                }
                return;
            }
            auto                 space     = std::max(0_px, available - gap_extent(tracks, gap));
            pixel_t              remaining = space;
            std::vector<pixel_t> limits;
            for(const auto& track : tracks)
            {
                remaining -= track.size;
                limits.push_back(track.definition.max.type == grid_breadth_type::length
                                     ? std::max(track.size, breadth_length(track.definition.max, available, true))
                                     : std::max(track.size, track.target));
            }
            for(size_t iteration = 0; iteration < tracks.size() && remaining > 0_px; ++iteration)
            {
                int growable = 0;
                for(size_t index = 0; index < tracks.size(); ++index)
                {
                    if(tracks[index].size < limits[index])
                    {
                        ++growable;
                    }
                }
                if(growable == 0)
                {
                    break;
                }
                const auto share = remaining / growable;
                pixel_t    grown = 0_px;
                for(size_t index = 0; index < tracks.size(); ++index)
                {
                    auto addition       = std::min(share, limits[index] - tracks[index].size);
                    tracks[index].size += addition;
                    grown              += addition;
                }
                remaining -= grown;
            }
            std::vector<float>   fractions;
            std::vector<pixel_t> sizes;
            int                  auto_tracks = 0;
            for(const auto& track : tracks)
            {
                fractions.push_back(
                    track.definition.max.type == grid_breadth_type::fraction ? track.definition.max.fraction : 0);
                sizes.push_back(track.size);
                if(track.definition.max.type == grid_breadth_type::automatic)
                {
                    ++auto_tracks;
                }
            }
            distribute_grid_fractions(space, fractions, sizes);
            pixel_t used = 0_px;
            for(auto size : sizes)
            {
                used += size;
            }
            auto extra = stretch && auto_tracks > 0 ? std::max(0_px, space - used) / auto_tracks : 0_px;
            for(size_t index = 0; index < tracks.size(); ++index)
            {
                tracks[index].size = sizes[index];
                if(tracks[index].definition.max.type == grid_breadth_type::automatic)
                {
                    tracks[index].size += extra;
                }
            }
        }

        pixel_t track_extent(const std::vector<track_state>& tracks, int first, int last, pixel_t gap)
        {
            pixel_t extent = 0_px;
            for(int index = first; index < last; ++index)
            {
                if(index > first)
                {
                    extent += gap_before(tracks, index, gap);
                }
                extent += tracks[static_cast<size_t>(index)].size;
            }
            return extent;
        }

        pixel_t track_position(const std::vector<track_state>& tracks, int index, pixel_t gap)
        {
            return track_extent(tracks, 0, index, gap) + gap_before(tracks, index, gap);
        }

        std::pair<pixel_t, pixel_t> align_tracks(pixel_t free_space, const std::vector<track_state>& tracks,
                                                 pixel_t gap, int alignment, bool safe)
        {
            if(safe && free_space < 0_px)
            {
                return {0_px, gap};
            }
            const auto count = static_cast<size_t>(
                std::count_if(tracks.begin(), tracks.end(), [](const track_state& track) { return !track.collapsed; }));
            pixel_t offset = 0_px;
            if(alignment == 1)
            {
                offset = free_space;
            } else if(alignment == 2)
            {
                offset = free_space / 2;
            } else if(free_space > 0_px && count > 0)
            {
                if(alignment == 3 && count > 1)
                {
                    gap += free_space / static_cast<int>(count - 1);
                } else if(alignment == 4)
                {
                    auto between  = free_space / static_cast<int>(count);
                    offset        = between / 2;
                    gap          += between;
                } else if(alignment == 5)
                {
                    auto between  = free_space / static_cast<int>(count + 1);
                    offset        = between;
                    gap          += between;
                }
            }
            return {offset, gap};
        }

        void collapse_empty_tracks(std::vector<track_state>& tracks, const auto_repeat_info& repeat,
                                   const std::vector<grid_area>& areas, int bounds_start, bool column_axis)
        {
            if(!repeat.present || !repeat.auto_fit)
            {
                return;
            }
            std::vector<bool> used(repeat.count, false);
            for(const auto& area : areas)
            {
                const int first = column_axis ? area.column_start : area.row_start;
                const int last  = column_axis ? area.column_end : area.row_end;
                for(int index = first; index < last; ++index)
                {
                    const auto offset = index - static_cast<int>(repeat.start);
                    if(offset >= 0 && offset < static_cast<int>(repeat.count))
                    {
                        used[static_cast<size_t>(offset)] = true;
                    }
                }
            }
            static const grid_breadth    zero_breadth{grid_breadth_type::length, css_length(0, css_units_px), 0};
            static const grid_track_size zero_track{zero_breadth, zero_breadth};
            for(size_t index = 0; index < repeat.count; ++index)
            {
                if(used[index])
                {
                    continue;
                }
                const auto track_index = static_cast<int>(repeat.start + index) - bounds_start;
                if(track_index >= 0 && track_index < static_cast<int>(tracks.size()))
                {
                    tracks[static_cast<size_t>(track_index)].definition = zero_track;
                    tracks[static_cast<size_t>(track_index)].size       = 0_px;
                    tracks[static_cast<size_t>(track_index)].target     = 0_px;
                    tracks[static_cast<size_t>(track_index)].collapsed  = true;
                }
            }
        }
    } // namespace

    std::optional<position> render_item_grid::positioned_grid_area(const std::shared_ptr<render_item>& el,
                                                                   const position& padding_box) const
    {
        if(!m_positioned_columns || !m_positioned_rows)
        {
            return std::nullopt;
        }
        auto resolve_axis = [](const positioned_axis& axis, const grid_placement& placement, pixel_t padding,
                               pixel_t extent, bool reverse) {
            const auto lines =
                resolve_positioned_grid_axis(placement, axis.explicit_tracks, axis.first_track,
                                             axis.first_track + static_cast<int>(axis.starts.size()) - 1, axis.names);
            if(reverse)
            {
                const auto right =
                    lines.first ? extent - padding - axis.starts[static_cast<size_t>(*lines.first - axis.first_track)]
                                : extent;
                const auto left =
                    lines.second ? extent - padding - axis.ends[static_cast<size_t>(*lines.second - axis.first_track)]
                                 : 0_px;
                return std::make_pair(left, std::max(0_px, right - left));
            }
            auto first =
                lines.first ? padding + axis.starts[static_cast<size_t>(*lines.first - axis.first_track)] : 0_px;
            auto last =
                lines.second ? padding + axis.ends[static_cast<size_t>(*lines.second - axis.first_track)] : extent;
            return std::make_pair(first, std::max(0_px, last - first));
        };
        const bool rtl = css().get_direction() == css_direction_rtl;
        const auto horizontal =
            resolve_axis(*m_positioned_columns, {el->css().get_grid_column_start(), el->css().get_grid_column_end()},
                         rtl ? m_padding.right : m_padding.left, padding_box.width, rtl);
        const auto vertical =
            resolve_axis(*m_positioned_rows, {el->css().get_grid_row_start(), el->css().get_grid_row_end()},
                         m_padding.top, padding_box.height, false);
        return position{horizontal.first, vertical.first, horizontal.second, vertical.second};
    }

    void render_item_grid::calc_intrinsic_size()
    {
        std::vector<std::shared_ptr<render_item>> children;
        std::vector<grid_item_placement>          placements;
        for(const auto& child : m_children)
        {
            if(is_one_of(child->css().get_position(), element_position_absolute, element_position_fixed))
            {
                continue;
            }
            children.push_back(child);
            placements.push_back(item_placement(child));
            m_intrinsic_min_size.height += child->get_intrinsic_min_size().height;
            m_intrinsic_max_size.height += child->get_intrinsic_max_size().height;
        }
        std::vector<grid_area> areas;
        grid_area              bounds;
        auto                   column_names   = css().get_grid_template_columns();
        auto                   row_names      = css().get_grid_template_rows();
        const auto&            template_areas = css().get_grid_template_areas();
        add_area_line_names(column_names, row_names, template_areas);
        if(place_grid_items(placements, std::max(static_cast<int>(column_names.size()), template_areas.columns),
                            std::max(static_cast<int>(row_names.size()), template_areas.rows),
                            css().get_grid_auto_flow(), areas, bounds, &column_names, &row_names))
        {
            auto min_tracks = make_tracks(css().get_grid_template_columns(), css().get_grid_auto_column_pattern(),
                                          bounds.column_start, bounds.column_end, 0_px, false);
            auto max_tracks = min_tracks;
            // Percentages resolve against zero for intrinsic contributions.
            const auto gap = css().get_column_gap().calc_percent(0_px);
            for(size_t index = 0; index < children.size(); ++index)
            {
                int first = areas[index].column_start - bounds.column_start;
                int last  = areas[index].column_end - bounds.column_start;
                add_column_minimum(min_tracks, first, last, children[index], gap, 0_px, false);
                add_contribution(min_tracks, first, last, children[index]->get_intrinsic_max_size().width, gap, 0_px,
                                 false, true);
                add_column_minimum(max_tracks, first, last, children[index], gap, 0_px, false);
                add_contribution(max_tracks, first, last, children[index]->get_intrinsic_max_size().width, gap, 0_px,
                                 false, false, true);
            }
            for(size_t index = 0; index < children.size(); ++index)
            {
                int first = areas[index].column_start - bounds.column_start;
                int last  = areas[index].column_end - bounds.column_start;
                add_max_contribution(max_tracks, first, last, children[index]->get_intrinsic_min_size().width, gap,
                                     0_px, false, false);
                add_max_contribution(max_tracks, first, last, children[index]->get_intrinsic_max_size().width, gap,
                                     0_px, false, true);
            }
            // CSS Grid 12.7: flexible tracks are not sized from the raw intrinsic contributions. When the
            // free space is indefinite, the used flex fraction is the maximum of the "find the size of an fr"
            // results for every item crossing a flexible track, with the item's max-content contribution as
            // the space to fill.
            std::vector<pixel_t> flex_fraction(max_tracks.size(), 0_px);
            for(size_t index = 0; index < children.size(); ++index)
            {
                const int first      = areas[index].column_start - bounds.column_start;
                const int last       = areas[index].column_end - bounds.column_start;
                float     factor_sum = 0;
                // The space to fill is the item's max-content contribution; the base sizes of the
                // non-flexible tracks and the gaps between the spanned tracks are taken out of it.
                pixel_t inflexible = gap * std::max(0, last - first - 1);
                for(int track = first; track < last; ++track)
                {
                    const auto& definition = max_tracks[static_cast<size_t>(track)].definition;
                    if(definition.max.type == grid_breadth_type::fraction)
                    {
                        factor_sum += definition.max.fraction;
                    } else
                    {
                        inflexible += max_tracks[static_cast<size_t>(track)].size;
                    }
                }
                if(factor_sum <= 0)
                {
                    continue;
                }
                // "find the size of an fr": a flex factor sum below 1 is treated as 1.
                const auto space = std::max(0_px, children[index]->get_intrinsic_max_size().width - inflexible);
                const auto fr    = space / std::max(1.0f, factor_sum);
                for(int track = first; track < last; ++track)
                {
                    const auto& definition = max_tracks[static_cast<size_t>(track)].definition;
                    if(definition.max.type == grid_breadth_type::fraction)
                    {
                        auto& fraction = flex_fraction[static_cast<size_t>(track)];
                        fraction       = std::max(fraction, fr);
                    }
                }
            }
            for(size_t index = 0; index < max_tracks.size(); ++index)
            {
                const auto& definition = max_tracks[index].definition;
                if(definition.max.type == grid_breadth_type::fraction)
                {
                    max_tracks[index].target =
                        std::max(max_tracks[index].target, flex_fraction[index] * definition.max.fraction);
                }
            }
            finish_tracks(max_tracks, 0_px, gap, false, false);
            m_intrinsic_min_size.width = track_extent(min_tracks, 0, static_cast<int>(min_tracks.size()), gap);
            m_intrinsic_max_size.width = track_extent(max_tracks, 0, static_cast<int>(max_tracks.size()), gap);
        }
        m_intrinsic_min_size.width  += content_offset_width();
        m_intrinsic_max_size.width  += content_offset_width();
        m_intrinsic_min_size.height += content_offset_height();
        m_intrinsic_max_size.height += content_offset_height();
    }

    pixel_t render_item_grid::_render_content(pixel_t, pixel_t, bool second_pass,
                                              const containing_block_context& self_size, formatting_context* fmt_ctx)
    {
        m_positioned_columns.reset();
        m_positioned_rows.reset();
        m_first_baseline.reset();
        m_last_alignment_baseline.reset();
        std::vector<std::shared_ptr<render_item>> children;
        std::vector<grid_item_placement>          placements;
        for(const auto& child : m_children)
        {
            if(is_one_of(child->css().get_position(), element_position_absolute, element_position_fixed))
            {
                if(!second_pass)
                {
                    child->render(0_px, 0_px, self_size, fmt_ctx);
                }
                continue;
            }
            children.push_back(child);
            placements.push_back(item_placement(child));
        }
        std::vector<grid_area> areas;
        grid_area              bounds;
        auto                   column_names   = css().get_grid_template_columns();
        auto                   row_names      = css().get_grid_template_rows();
        const auto&            template_areas = css().get_grid_template_areas();

        const bool subgrid_columns = column_names.is_subgrid() && m_inherited_columns.has_value();
        const bool subgrid_rows    = row_names.is_subgrid() && m_inherited_rows.has_value();
        const bool rtl             = css().get_direction() == css_direction_rtl;
        pixel_t    width           = self_size.render_width;
        bool       definite_height = self_size.height.type != containing_block_context::cbc_value_type_auto &&
                                     self_size.height.type != containing_block_context::cbc_value_type_none;
        pixel_t    height = definite_height ? std::max(0_px, self_size.height.value - box_sizing_height()) : 0_px;
        // An auto height is still clamped by min-height before align-content/align-items are applied, so the
        // space added by min-height has to be distributed over the rows. Otherwise align-items: center/end
        // inside a min-height grid container behaves like start. The height stays indefinite: min-height is
        // not a percentage base for row gaps and percentage sized rows.
        pixel_t stretch_height = height;
        bool    stretch_rows   = definite_height;
        if(!definite_height && self_size.min_height.type == containing_block_context::cbc_value_type_absolute)
        {
            stretch_height = std::max(height, self_size.min_height.value);
            stretch_rows   = true;
        }
        const bool intrinsic_height_constraint =
            css().get_min_height().is_intrinsic_sizing() || css().get_max_height().is_intrinsic_sizing();
        if(definite_height && intrinsic_height_constraint &&
           (self_size.size_mode & containing_block_context::size_mode_measure_height) == 0)
        {
            if(self_size.max_height.type != containing_block_context::cbc_value_type_none)
            {
                height = std::min(height, self_size.max_height.value);
            }
            if(self_size.min_height.type != containing_block_context::cbc_value_type_none)
            {
                height = std::max(height, self_size.min_height.value);
            }
        }
        pixel_t column_gap = css().get_column_gap().calc_percent(width);
        pixel_t row_gap    = css().get_row_gap().calc_percent(height);
        if(subgrid_columns && css().get_column_gap().is_predefined())
        {
            column_gap = m_inherited_columns->gap;
        }
        if(subgrid_rows && css().get_row_gap().is_predefined())
        {
            row_gap = m_inherited_rows->gap;
        }

        auto_repeat_info column_repeat;
        auto_repeat_info row_repeat;
        auto columns_resolved = subgrid_columns
                                    ? column_names.resolve_subgrid_names(m_inherited_columns->sizes.size())
                                    : column_names.resolve_auto_repeat(width, column_gap, true, column_repeat);
        auto rows_resolved = subgrid_rows ? row_names.resolve_subgrid_names(m_inherited_rows->sizes.size())
                                          : row_names.resolve_auto_repeat(height, row_gap, definite_height, row_repeat);
        if(subgrid_columns)
        {
            for(size_t index = 0; index <= m_inherited_columns->sizes.size(); ++index)
            {
                columns_resolved.add_line_names(index, m_inherited_columns->names.line_names_at(index));
            }
        }
        if(subgrid_rows)
        {
            for(size_t index = 0; index <= m_inherited_rows->sizes.size(); ++index)
            {
                rows_resolved.add_line_names(index, m_inherited_rows->names.line_names_at(index));
            }
        }
        add_area_line_names(columns_resolved, rows_resolved, template_areas);

        const int column_count = subgrid_columns
                                     ? static_cast<int>(m_inherited_columns->sizes.size())
                                     : std::max(static_cast<int>(columns_resolved.size()), template_areas.columns);
        const int row_count    = subgrid_rows ? static_cast<int>(m_inherited_rows->sizes.size())
                                              : std::max(static_cast<int>(rows_resolved.size()), template_areas.rows);
        if(!place_grid_items(placements, column_count, row_count, css().get_grid_auto_flow(), areas, bounds,
                             &columns_resolved, &rows_resolved, subgrid_columns, subgrid_rows))
        {
            m_placed_areas.clear();
            pixel_t top = 0_px;
            for(const auto& child : children)
            {
                child->render(0_px, top, self_size, fmt_ctx, second_pass);
                top += child->height();
            }
            m_pos.width  = self_size.render_width;
            m_pos.height = top;
            return m_pos.width;
        }
        m_placed_areas = areas;
        auto columns   = make_tracks(columns_resolved, css().get_grid_auto_column_pattern(), bounds.column_start,
                                     bounds.column_end, width, true);
        auto rows      = make_tracks(rows_resolved, css().get_grid_auto_row_pattern(), bounds.row_start, bounds.row_end,
                                     height, definite_height);
        auto inherit_tracks = [](std::vector<track_state>& tracks, const grid_inherited_axis& axis, pixel_t gap) {
            const auto adjustment = (axis.gap - gap) / 2;
            for(size_t index = 0; index < tracks.size(); ++index)
            {
                auto size = axis.sizes[index];
                if(index > 0)
                {
                    size += adjustment;
                }
                if(index + 1 < tracks.size())
                {
                    size += adjustment;
                }
                tracks[index].size   = std::max(0_px, size);
                tracks[index].target = tracks[index].size;
            }
        };
        if(subgrid_columns)
        {
            inherit_tracks(columns, *m_inherited_columns, column_gap);
        }
        if(subgrid_rows)
        {
            inherit_tracks(rows, *m_inherited_rows, row_gap);
        }
        collapse_empty_tracks(columns, column_repeat, areas, bounds.column_start, true);
        collapse_empty_tracks(rows, row_repeat, areas, bounds.row_start, false);
        struct column_contribution
        {
            std::shared_ptr<render_item> item;
            int                          first;
            int                          last;
        };
        std::vector<column_contribution> column_items;
        std::function<void(const std::shared_ptr<render_item>&, int, int, int, const grid_track_list&, int, bool)>
            collect_column_items;
        collect_column_items = [&](const std::shared_ptr<render_item>& item, int first, int last, int row_span,
                                   const grid_track_list& parent_names, int parent_origin, bool parent_reversed) {
            if(item->is_subgrid(true))
            {
                const bool reversed = item->css().get_direction() != css().get_direction();
                std::vector<std::shared_ptr<render_item>> nested_children;
                std::vector<grid_item_placement>          nested_placements;
                for(const auto& child : item->children())
                {
                    if(is_one_of(child->css().get_position(), element_position_absolute, element_position_fixed))
                    {
                        continue;
                    }
                    nested_children.push_back(child);
                    nested_placements.push_back(item_placement(child));
                }
                auto names =
                    item->css().get_grid_template_columns().resolve_subgrid_names(static_cast<size_t>(last - first));
                for(int line = 0; line <= last - first; ++line)
                {
                    const int root_line   = reversed ? last - line : first + line;
                    const int parent_line = parent_reversed ? parent_origin - root_line : root_line - parent_origin;
                    if(parent_line >= 0)
                    {
                        names.add_line_names(static_cast<size_t>(line),
                                             parent_names.line_names_at(static_cast<size_t>(parent_line)));
                    }
                }
                const auto& nested_rows      = item->css().get_grid_template_rows();
                const bool  bounded_rows     = nested_rows.is_subgrid();
                const int   nested_row_count = bounded_rows ? row_span : static_cast<int>(nested_rows.size());
                std::vector<grid_area> nested_areas;
                grid_area              nested_bounds;
                if(place_grid_items(nested_placements, last - first, nested_row_count, item->css().get_grid_auto_flow(),
                                    nested_areas, nested_bounds, &names, &nested_rows, true, bounded_rows))
                {
                    for(size_t index = 0; index < nested_children.size(); ++index)
                    {
                        const auto& nested = nested_areas[index];
                        collect_column_items(
                            nested_children[index], reversed ? last - nested.column_end : first + nested.column_start,
                            reversed ? last - nested.column_start : first + nested.column_end,
                            nested.row_end - nested.row_start, names, reversed ? last : first, reversed);
                    }
                    return;
                }
            }
            column_items.push_back({item, first, last});
        };
        if(!subgrid_columns)
        {
            for(size_t index = 0; index < children.size(); ++index)
            {
                collect_column_items(children[index], areas[index].column_start - bounds.column_start,
                                     areas[index].column_end - bounds.column_start,
                                     areas[index].row_end - areas[index].row_start, columns_resolved,
                                     -bounds.column_start, false);
            }
        }
        for(const auto& contribution : column_items)
        {
            int first = contribution.first;
            int last  = contribution.last;
            add_column_minimum(columns, first, last, contribution.item, column_gap, width, true);
            add_contribution(columns, first, last, contribution.item->get_intrinsic_max_size().width, column_gap, width,
                             true, true);
        }
        for(const auto& contribution : column_items)
        {
            int first = contribution.first;
            int last  = contribution.last;
            add_max_contribution(columns, first, last, contribution.item->get_intrinsic_min_size().width, column_gap,
                                 width, true, false);
            add_max_contribution(columns, first, last, contribution.item->get_intrinsic_max_size().width, column_gap,
                                 width, true, true);
        }
        auto       justify      = css().get_flex_justify_content();
        const bool justify_safe = (static_cast<int>(justify) & flex_justify_content_safe) != 0;
        justify                 = static_cast<flex_justify_content>(static_cast<int>(justify) & 0xFF);
        if(!subgrid_columns)
        {
            finish_tracks(columns, width, column_gap, true,
                          is_one_of(justify, flex_justify_content_normal, flex_justify_content_stretch));
        }
        auto set_child_axes = [&](size_t index) {
            auto make_axis = [](const std::vector<track_state>& tracks, int first, int last, pixel_t gap,
                                const grid_track_list& names, int bounds_start, bool reverse) {
                grid_inherited_axis axis;
                axis.gap = gap;
                for(int index = 0; index < last - first; ++index)
                {
                    const int track = reverse ? last - index - 1 : first + index;
                    axis.sizes.push_back(tracks[static_cast<size_t>(track)].size);
                }
                for(int index = 0; index <= last - first; ++index)
                {
                    const int line = reverse ? last - index : first + index;
                    if(line + bounds_start >= 0)
                    {
                        axis.names.add_line_names(static_cast<size_t>(index),
                                                  names.line_names_at(static_cast<size_t>(line + bounds_start)));
                    }
                }
                return axis;
            };
            children[index]->set_grid_axes([&](bool columns_axis) {
                if(columns_axis)
                {
                    return make_axis(columns, areas[index].column_start - bounds.column_start,
                                     areas[index].column_end - bounds.column_start, column_gap, columns_resolved,
                                     bounds.column_start,
                                     children[index]->css().get_direction() != css().get_direction());
                }
                return make_axis(rows, areas[index].row_start - bounds.row_start,
                                 areas[index].row_end - bounds.row_start, row_gap, rows_resolved, bounds.row_start,
                                 false);
            });
        };
        const auto item_baseline = [](const std::shared_ptr<render_item>& child, bool last = false) {
            if(is_one_of(child->css().get_display(), display_flex, display_inline_flex))
            {
                return last ? child->get_last_baseline_for_alignment() : child->get_first_baseline();
            }
            if(const auto baseline = child->get_first_in_flow_baseline())
            {
                return last ? child->get_last_baseline_for_alignment() : *baseline;
            }
            return child->height() - child->margin_bottom();
        };
        const auto vertical_alignment = [&](size_t index) {
            if(children[index]->is_subgrid(false))
            {
                return flex_align_items_stretch;
            }
            auto vertical = children[index]->css().get_flex_align_self();
            return vertical == flex_align_items_auto ? css().get_flex_align_items() : vertical;
        };
        const auto participates_in_baseline = [&](size_t index) {
            const auto& margins = children[index]->css().get_margins();
            if((static_cast<int>(vertical_alignment(index)) & 0xFF) != flex_align_items_baseline ||
               margins.top.is_predefined() || margins.bottom.is_predefined())
            {
                return false;
            }
            const auto& item_css = children[index]->css();
            if(item_css.get_height().has_percentage() || item_css.get_min_height().has_percentage() ||
               item_css.get_max_height().has_percentage())
            {
                const int first = std::max(0, areas[index].row_start - bounds.row_start);
                const int end = std::min(static_cast<int>(rows.size()), areas[index].row_end - bounds.row_start);
                for(int track = first; track < end; ++track)
                {
                    const auto& max = rows[static_cast<size_t>(track)].definition.max;
                    if(is_one_of(max.type, grid_breadth_type::automatic, grid_breadth_type::min_content,
                                 grid_breadth_type::max_content, grid_breadth_type::fit_content) ||
                       (max.type == grid_breadth_type::fraction && !definite_height) ||
                       (max.type == grid_breadth_type::length && max.length.has_percentage() && !definite_height))
                    {
                        return false;
                    }
                }
            }
            return true;
        };
        std::vector<flex_row_contribution>  row_items;
        std::vector<std::optional<pixel_t>> measured_first_baselines(rows.size());
        std::vector<std::optional<pixel_t>> measured_last_baselines(rows.size());
        std::vector<pixel_t>                automatic_minimums(children.size(), 0_px);
        std::function<void(std::vector<track_state>&, pixel_t, bool, bool, const std::shared_ptr<render_item>&, int,
                           int, pixel_t)>
            add_row_item;
        add_row_item = [&](std::vector<track_state>& target_rows, pixel_t available, bool definite,
                           bool record_items, const std::shared_ptr<render_item>& item, int first, int last,
                           pixel_t automatic_minimum) {
            if(const auto* nested_areas = item->subgrid_row_areas())
            {
                size_t nested_index = 0;
                for(const auto& child : item->children())
                {
                    if(is_one_of(child->css().get_position(), element_position_absolute, element_position_fixed))
                    {
                        continue;
                    }
                    if(nested_index >= nested_areas->size())
                    {
                        break;
                    }
                    const auto& nested_area = (*nested_areas)[nested_index++];
                    add_row_item(target_rows, available, definite, record_items, child,
                                 first + nested_area.row_start, first + nested_area.row_end, 0_px);
                }
                if(nested_index == nested_areas->size())
                {
                    return;
                }
            }
            const auto  contribution = std::max(item->height(), automatic_minimum);
            const auto& item_css     = item->css();
            if(record_items)
            {
                row_items.push_back({first, last, contribution});
            }
            // An auto-height item with a definite min-height contributes that as its minimum; its content only
            // counts towards the track's max-content size.
            const auto& min_height  = item_css.get_min_height();
            const bool  own_minimum = !min_height.is_auto_or_none() && !min_height.has_percentage() &&
                                     !min_height.is_intrinsic_sizing() && item_css.get_height().is_auto_or_none() &&
                                     !is_one_of(item_css.get_display(), display_table, display_inline_table);
            if(own_minimum && contribution > item->content_offset_height())
            {
                const auto least = std::max(0_px, pixel_t(min_height.val()) - item->box_sizing_height()) +
                                   item->content_offset_height();
                add_contribution(target_rows, first, last, std::min(least, contribution), row_gap, available,
                                 definite);
                add_contribution(target_rows, first, last, contribution, row_gap, available, definite, false, false,
                                 true);
            } else if(is_scrollable_overflow(item_css.get_overflow_y()) && item_css.get_height().is_auto_or_none() &&
                      item_css.get_min_height().is_auto_or_none() &&
                      !is_one_of(item_css.get_display(), display_table, display_inline_table))
            {
                // The automatic minimum does not include scrollable content, but intrinsic tracks still see it.
                add_contribution(target_rows, first, last, item->content_offset_height(), row_gap, available,
                                 definite);
                add_contribution(target_rows, first, last, contribution, row_gap, available, definite, false, false,
                                 true);
            } else
            {
                add_contribution(target_rows, first, last, contribution, row_gap, available, definite);
            }
            add_max_contribution(target_rows, first, last, contribution, row_gap, available, definite, false);
        };
        for(size_t index = 0; index < children.size(); ++index)
        {
            int  first      = areas[index].column_start - bounds.column_start;
            int  last       = areas[index].column_end - bounds.column_start;
            auto area_width = track_extent(columns, first, last, column_gap);
            set_child_axes(index);
            pixel_t automatic_minimum = 0_px;
            if(intrinsic_height_constraint && children[index]->css().get_height().has_percentage() &&
               children[index]->css().get_min_height().is_auto_or_none() &&
               !is_scrollable_overflow(children[index]->css().get_overflow_y()))
            {
                formatting_context measure_ctx = *fmt_ctx;
                children[index]->render(
                    0_px, 0_px, self_size.new_width(area_width, containing_block_context::size_mode_ignore_css_height),
                    &measure_ctx);
                automatic_minimum = children[index]->height();
            }
            automatic_minimums[index] = automatic_minimum;
            auto measure_size         = self_size.new_width(area_width);
            if(children[index]->src_el()->is_replaced() && children[index]->css().get_height().has_percentage())
            {
                // The grid area is not sized yet; its percentage height must not use the grid's height.
                measure_size.height.type       = containing_block_context::cbc_value_type_auto;
                measure_size.height_indefinite = true;
            }
            children[index]->render(0_px, 0_px, measure_size, fmt_ctx);
            if(!subgrid_rows && participates_in_baseline(index))
            {
                const bool last  = (static_cast<int>(vertical_alignment(index)) & flex_align_items_last) != 0;
                const int  track = (last ? areas[index].row_end - 1 : areas[index].row_start) - bounds.row_start;
                if(track >= 0 && static_cast<size_t>(track) < rows.size())
                {
                    const auto baseline = item_baseline(children[index], last);
                    const auto distance = last ? children[index]->height() - baseline : baseline;
                    auto&      group    = last ? measured_last_baselines[static_cast<size_t>(track)]
                                               : measured_first_baselines[static_cast<size_t>(track)];
                    group               = group ? std::max(*group, distance) : distance;
                }
            }
        }
        const auto apply_row_contributions = [&](std::vector<track_state>& target_rows, pixel_t available,
                                                 bool definite, bool record_items) {
            for(size_t index = 0; index < children.size(); ++index)
            {
                add_row_item(target_rows, available, definite, record_items, children[index],
                             areas[index].row_start - bounds.row_start,
                             areas[index].row_end - bounds.row_start, automatic_minimums[index]);
            }
            for(size_t index = 0; index < children.size(); ++index)
            {
                if(!participates_in_baseline(index))
                {
                    continue;
                }
                const bool last  = (static_cast<int>(vertical_alignment(index)) & flex_align_items_last) != 0;
                const int  first = areas[index].row_start - bounds.row_start;
                const int  end   = areas[index].row_end - bounds.row_start;
                const int  track = last ? end - 1 : first;
                if(track < 0 || static_cast<size_t>(track) >= rows.size())
                {
                    continue;
                }
                const auto& group = last ? measured_last_baselines[static_cast<size_t>(track)]
                                         : measured_first_baselines[static_cast<size_t>(track)];
                if(group)
                {
                    const auto baseline     = item_baseline(children[index], last);
                    const auto distance     = last ? children[index]->height() - baseline : baseline;
                    if(*group > distance)
                    {
                        const auto contribution = children[index]->height() + *group - distance;
                        add_contribution(target_rows, first, end, contribution, row_gap, available, definite);
                        add_max_contribution(target_rows, first, end, contribution, row_gap, available, definite,
                                             false);
                        if(record_items)
                        {
                            row_items.push_back({first, end, contribution});
                        }
                    }
                }
            }
        };
        if(!subgrid_rows)
        {
            apply_row_contributions(rows, height, definite_height, true);
        }
        auto       align         = css().get_flex_align_content();
        const bool align_safe    = (static_cast<int>(align) & flex_align_content_safe) != 0;
        align                    = static_cast<flex_align_content>(static_cast<int>(align) & 0xFF);
        pixel_t intrinsic_height = 0_px;
        if(!subgrid_rows)
        {
            bool has_flexible_rows = false;
            for(const auto& row : rows)
            {
                if(row.definition.max.type == grid_breadth_type::fraction && row.definition.max.fraction > 0)
                {
                    has_flexible_rows = true;
                    break;
                }
            }
            const bool           resolve_flexible_rows = !definite_height && !stretch_rows && has_flexible_rows;
            std::vector<pixel_t> row_base_sizes;
            std::vector<pixel_t> row_base_targets;
            if(resolve_flexible_rows)
            {
                row_base_sizes.reserve(rows.size());
                row_base_targets.reserve(rows.size());
                for(const auto& row : rows)
                {
                    row_base_sizes.push_back(row.size);
                    row_base_targets.push_back(row.target);
                }
                apply_indefinite_flexible_rows(rows, row_items, row_gap);
            }
            if(stretch_rows && !definite_height)
            {
                // An auto height with a definite min-height is sized by its content: the min-height is a
                // minimum, not the available space for intrinsic track sizing. Scroll containers have a
                // zero automatic minimum, so their base size can stay below the growth limit and the
                // content row would collapse when the min-height is used as the available space.
                for(auto& track : rows)
                {
                    track.size = std::max(track.size, track.target);
                }
            }
            finish_tracks(rows, stretch_height, row_gap, stretch_rows,
                          is_one_of(align, flex_align_content_normal, flex_align_content_stretch));
            intrinsic_height = track_extent(rows, 0, static_cast<int>(rows.size()), row_gap);
            if(resolve_flexible_rows)
            {
                // Re-run flexible row sizing against the height determined by the first pass. A grid with
                // flex factors summing to less than one leaves part of that height unused after the second
                // pass; the container height stays the first-pass intrinsic height.
                for(size_t index = 0; index < rows.size(); ++index)
                {
                    const auto& definition = rows[index].definition;
                    if(definition.max.type == grid_breadth_type::fraction && definition.max.fraction > 0)
                    {
                        rows[index].size   = row_base_sizes[index];
                        rows[index].target = row_base_targets[index];
                    }
                }
                finish_tracks(rows, intrinsic_height, row_gap, true, false);
            }
        } else
        {
            intrinsic_height = track_extent(rows, 0, static_cast<int>(rows.size()), row_gap);
        }
        m_flow_content_height = intrinsic_height;
        pixel_t aligned_height = height;
        if(definite_height && m_height_from_aspect_ratio && css().get_overflow_y() == overflow_visible &&
           css().get_min_height().is_auto_or_none())
        {
            aligned_height = std::max(height, intrinsic_height);
            if(self_size.max_height.type != containing_block_context::cbc_value_type_none)
            {
                aligned_height = std::min(aligned_height, self_size.max_height.value);
            }
        }
        pixel_t alignment_height = aligned_height;
        if(!definite_height)
        {
            // An auto-height grid is clamped by min/max-height after _render_content returns
            // (render_item_block::_render), so align-content has to use that same used height.
            alignment_height            = intrinsic_height;
            const auto apply_min_height = [&] {
                if(self_size.min_height.type != containing_block_context::cbc_value_type_none)
                {
                    alignment_height = std::max(alignment_height, self_size.min_height.value);
                }
            };
            const auto apply_max_height = [&] {
                if(self_size.max_height.type != containing_block_context::cbc_value_type_none)
                {
                    alignment_height = std::min(alignment_height, self_size.max_height.value);
                }
            };
            apply_max_height();
            apply_min_height();
        }
        if(!definite_height && css().get_row_gap().has_percentage())
        {
            row_gap = css().get_row_gap().calc_percent(alignment_height);
        }
        if(!subgrid_rows && !definite_height && has_percentage_track(rows))
        {
            // CSS Grid 7.2.1: percentage tracks were treated as auto for the intrinsic pass;
            // now resolve them against the resulting container height and lay out the rows again.
            auto second_rows = make_tracks(rows_resolved, css().get_grid_auto_row_pattern(), bounds.row_start,
                                           bounds.row_end, alignment_height, true);
            collapse_empty_tracks(second_rows, row_repeat, areas, bounds.row_start, false);
            apply_row_contributions(second_rows, alignment_height, true, false);
            finish_tracks(second_rows, alignment_height, row_gap, true,
                          is_one_of(align, flex_align_content_normal, flex_align_content_stretch));
            rows = std::move(second_rows);
        }
        int justify_mode = 0;
        if(is_one_of(justify, flex_justify_content_end, flex_justify_content_flex_end) ||
           (justify == flex_justify_content_right && !rtl) || (justify == flex_justify_content_left && rtl))
        {
            justify_mode = 1;
        } else if(justify == flex_justify_content_center)
        {
            justify_mode = 2;
        } else if(justify == flex_justify_content_space_between)
        {
            justify_mode = 3;
        } else if(justify == flex_justify_content_space_around)
        {
            justify_mode = 4;
        } else if(justify == flex_justify_content_space_evenly)
        {
            justify_mode = 5;
        }
        int align_mode = 0;
        if(is_one_of(align, flex_align_content_end, flex_align_content_flex_end))
        {
            align_mode = 1;
        } else if(align == flex_align_content_center)
        {
            align_mode = 2;
        } else if(align == flex_align_content_space_between)
        {
            align_mode = 3;
        } else if(align == flex_align_content_space_around)
        {
            align_mode = 4;
        } else if(align == flex_align_content_space_evenly)
        {
            align_mode = 5;
        }
        const auto column_alignment = align_tracks(
            subgrid_columns ? 0_px : width - track_extent(columns, 0, static_cast<int>(columns.size()), column_gap),
            columns, column_gap, justify_mode, justify_safe);
        const auto row_extent = track_extent(rows, 0, static_cast<int>(rows.size()), row_gap);
        const auto row_alignment = align_tracks(
            subgrid_rows ? 0_px : definite_height ? aligned_height - row_extent : alignment_height - row_extent,
            rows, row_gap, align_mode, align_safe);
        column_gap               = column_alignment.second;
        row_gap                  = row_alignment.second;
        auto positioned_geometry = [](const std::vector<track_state>& tracks, grid_track_list names,
                                      int explicit_tracks, int first_track, pixel_t gap, pixel_t offset) {
            positioned_axis axis;
            axis.names           = std::move(names);
            axis.explicit_tracks = explicit_tracks;
            axis.first_track     = first_track;
            axis.starts.resize(tracks.size() + 1, offset);
            axis.ends.resize(tracks.size() + 1, offset);
            auto cursor = offset;
            for(size_t index = 0; index < tracks.size(); ++index)
            {
                axis.starts[index]   = cursor;
                axis.ends[index + 1] = cursor + tracks[index].size;
                cursor               = axis.ends[index + 1] + gap_before(tracks, static_cast<int>(index) + 1, gap);
            }
            axis.starts.back() = axis.ends.back();
            return axis;
        };
        m_positioned_columns = positioned_geometry(columns, columns_resolved, column_count, bounds.column_start,
                                                   column_gap, column_alignment.first);
        m_positioned_rows =
            positioned_geometry(rows, rows_resolved, row_count, bounds.row_start, row_gap, row_alignment.first);
        std::vector<std::optional<pixel_t>> first_baselines(rows.size());
        std::vector<std::optional<pixel_t>> last_baselines(rows.size());
        for(size_t index = 0; index < children.size(); ++index)
        {
            int  col            = areas[index].column_start - bounds.column_start;
            int  row            = areas[index].row_start - bounds.row_start;
            auto area_width     = track_extent(columns, col, areas[index].column_end - bounds.column_start, column_gap);
            auto area_height    = track_extent(rows, row, areas[index].row_end - bounds.row_start, row_gap);
            auto inline_start   = column_alignment.first + track_position(columns, col, column_gap);
            auto left           = rtl ? width - inline_start - area_width : inline_start;
            auto top            = row_alignment.first + track_position(rows, row, row_gap);
            auto context        = self_size.new_width_height(area_width, area_height);
            context.height.type = containing_block_context::cbc_value_type_absolute;
            const bool child_subgrid_columns = children[index]->is_subgrid(true);
            const bool child_subgrid_rows    = children[index]->is_subgrid(false);
            auto       horizontal            = children[index]->css().get_grid_justify_self();
            if(horizontal == flex_align_items_auto)
            {
                horizontal = css().get_grid_justify_items();
            }
            auto vertical = vertical_alignment(index);
            if(child_subgrid_columns)
            {
                horizontal = flex_align_items_stretch;
            }
            if(child_subgrid_rows)
            {
                vertical = flex_align_items_stretch;
            }
            const auto alignment_value = [](flex_align_items align) {
                return static_cast<flex_align_items>(static_cast<int>(align) & 0xFF);
            };
            const bool  replaced       = children[index]->src_el()->is_replaced();
            bool        stretch_width  = is_one_of(horizontal, flex_align_items_normal, flex_align_items_stretch);
            bool        stretch_height = is_one_of(vertical, flex_align_items_normal, flex_align_items_stretch);
            if(replaced)
            {
                // `normal` resolves to start for replaced grid items; only explicit stretch
                // fills an auto-sized replaced item.
                stretch_width  = alignment_value(horizontal) == flex_align_items_stretch;
                stretch_height = alignment_value(vertical) == flex_align_items_stretch;
            }
            const auto& margins        = children[index]->css().get_margins();
            const bool  auto_left      = margins.left.is_predefined();
            const bool  auto_right     = margins.right.is_predefined();
            const bool  auto_top       = margins.top.is_predefined();
            const bool  auto_bottom    = margins.bottom.is_predefined();
            stretch_width              = stretch_width && !auto_left && !auto_right;
            stretch_height             = stretch_height && !auto_top && !auto_bottom;
            children[index]->calc_outlines(area_width);
            if(child_subgrid_columns)
            {
                context.width.value         = std::max(0_px, area_width - children[index]->content_offset_width() +
                                                                 children[index]->box_sizing_width());
                context.render_width.value  = context.width.value;
                context.size_mode          |= containing_block_context::size_mode_exact_width;
            }
            const bool auto_width = children[index]->css().get_width().is_auto_or_none();
            const bool is_table = is_one_of(children[index]->css().get_display(), display_table, display_inline_table);
            if(!stretch_width && auto_width && !replaced)
            {
                auto natural                = std::min(area_width, children[index]->get_intrinsic_max_size().width);
                natural                     = std::max(natural, children[index]->get_intrinsic_min_size().width);
                context.width.value         = std::max(0_px, natural - children[index]->content_offset_width() +
                                                                 children[index]->box_sizing_width());
                context.render_width.value  = context.width.value;
                context.size_mode          |= containing_block_context::size_mode_exact_width;
            } else if(stretch_width && (is_table || children[index]->src_el()->tag() == _button_ || replaced) &&
                      auto_width)
            {
                // Tables, buttons and explicitly stretched replaced items shrink to fit an auto
                // width, so stretch them explicitly.
                context.width.value         = std::max(0_px, area_width - children[index]->content_offset_width() +
                                                                 children[index]->box_sizing_width());
                context.render_width.value  = context.width.value;
                context.size_mode          |= containing_block_context::size_mode_exact_width;
                if(replaced)
                {
                    context.size_mode |= containing_block_context::size_mode_alignment_stretch;
                }
            }
            if(child_subgrid_rows || (stretch_height && children[index]->css().get_height().is_auto_or_none()))
            {
                context.height.value  = std::max(0_px, area_height - children[index]->content_offset_height() +
                                                           children[index]->box_sizing_height());
                context.size_mode    |= containing_block_context::size_mode_exact_height;
                if(replaced)
                {
                    context.size_mode |= containing_block_context::size_mode_alignment_stretch;
                }
            }
            set_child_axes(index);
            children[index]->render(left, top, context, fmt_ctx);
            auto free_width  = area_width - children[index]->width();
            auto free_height = area_height - children[index]->height();
            if(auto_left || auto_right)
            {
                // Negative free space overflows from the grid's inline start.
                if(rtl && free_width < 0_px)
                {
                    children[index]->pos().x += free_width;
                }
                auto margin = std::max(0_px, free_width) / (static_cast<int>(auto_left) + static_cast<int>(auto_right));
                if(auto_left)
                {
                    children[index]->get_margins().left  = margin;
                    children[index]->pos().x            += margin;
                }
                if(auto_right)
                {
                    children[index]->get_margins().right = margin;
                }
            } else
            {
                children[index]->pos().x += alignment_offset(
                    horizontal, free_width, true, rtl, children[index]->css().get_direction() == css_direction_rtl);
            }
            if(auto_top || auto_bottom)
            {
                auto margin =
                    std::max(0_px, free_height) / (static_cast<int>(auto_top) + static_cast<int>(auto_bottom));
                if(auto_top)
                {
                    children[index]->get_margins().top  = margin;
                    children[index]->pos().y           += margin;
                }
                if(auto_bottom)
                {
                    children[index]->get_margins().bottom = margin;
                }
            } else
            {
                children[index]->pos().y += alignment_offset(
                    vertical, free_height, false, rtl, children[index]->css().get_direction() == css_direction_rtl);
            }
            if(participates_in_baseline(index))
            {
                const bool last  = (static_cast<int>(vertical) & flex_align_items_last) != 0;
                const int  track = (last ? areas[index].row_end - 1 : areas[index].row_start) - bounds.row_start;
                if(track >= 0 && static_cast<size_t>(track) < rows.size())
                {
                    const auto baseline = children[index]->top() + item_baseline(children[index], last);
                    const auto edge     = row_alignment.first + track_position(rows, track, row_gap) +
                                          (last ? rows[static_cast<size_t>(track)].size : 0_px);
                    const auto distance = last ? edge - baseline : baseline - edge;
                    auto&      group =
                        last ? last_baselines[static_cast<size_t>(track)] : first_baselines[static_cast<size_t>(track)];
                    group = group ? std::max(*group, distance) : distance;
                }
            }
        }
        for(size_t index = 0; index < children.size(); ++index)
        {
            const auto  vertical = vertical_alignment(index);
            if(participates_in_baseline(index))
            {
                const bool last  = (static_cast<int>(vertical) & flex_align_items_last) != 0;
                const int  track = (last ? areas[index].row_end - 1 : areas[index].row_start) - bounds.row_start;
                if(track >= 0 && static_cast<size_t>(track) < rows.size())
                {
                    const auto& group =
                        last ? last_baselines[static_cast<size_t>(track)] : first_baselines[static_cast<size_t>(track)];
                    if(group)
                    {
                        const auto baseline       = children[index]->top() + item_baseline(children[index], last);
                        const auto edge           = row_alignment.first + track_position(rows, track, row_gap) +
                                                    (last ? rows[static_cast<size_t>(track)].size : 0_px);
                        const auto distance       = last ? edge - baseline : baseline - edge;
                        children[index]->pos().y += last ? distance - *group : *group - distance;
                    }
                }
            }
        }
        m_pos.width = width;
        m_pos.height =
            definite_height ? track_extent(rows, 0, static_cast<int>(rows.size()), row_gap) : intrinsic_height;

        size_t first_baseline_item = children.size();
        size_t last_baseline_item = children.size();
        for(size_t index = 0; index < children.size(); ++index)
        {
            const auto align     = vertical_alignment(index);
            const bool preferred = participates_in_baseline(index) &&
                                   (static_cast<int>(align) & flex_align_items_last) == 0;
            const auto earlier   = [&] {
                if(first_baseline_item == children.size())
                {
                    return true;
                }
                const auto& current = areas[first_baseline_item];
                if(areas[index].row_start != current.row_start)
                {
                    return areas[index].row_start < current.row_start;
                }
                const auto  current_align     = vertical_alignment(first_baseline_item);
                const bool  current_preferred = participates_in_baseline(first_baseline_item) &&
                                                (static_cast<int>(current_align) & flex_align_items_last) == 0;
                if(preferred != current_preferred)
                {
                    return preferred;
                }
                if(areas[index].column_start != current.column_start)
                {
                    return areas[index].column_start < current.column_start;
                }
                return children[index]->css().get_order() < children[first_baseline_item]->css().get_order();
            };
            if(earlier())
            {
                first_baseline_item = index;
            }
            const bool last_preferred = participates_in_baseline(index) &&
                                        (static_cast<int>(align) & flex_align_items_last) != 0;
            const auto later = [&] {
                if(last_baseline_item == children.size())
                {
                    return true;
                }
                const auto& current = areas[last_baseline_item];
                if(areas[index].row_end != current.row_end)
                {
                    return areas[index].row_end > current.row_end;
                }
                const auto current_align = vertical_alignment(last_baseline_item);
                const bool current_preferred = participates_in_baseline(last_baseline_item) &&
                    (static_cast<int>(current_align) & flex_align_items_last) != 0;
                if(last_preferred != current_preferred)
                {
                    return last_preferred;
                }
                if(areas[index].column_end != current.column_end)
                {
                    return areas[index].column_end > current.column_end;
                }
                return children[index]->css().get_order() >= children[last_baseline_item]->css().get_order();
            };
            if(later())
            {
                last_baseline_item = index;
            }
        }
        if(first_baseline_item < children.size())
        {
            m_first_baseline = content_offset_top() + children[first_baseline_item]->top() +
                               item_baseline(children[first_baseline_item]);
        }
        if(last_baseline_item < children.size())
        {
            m_last_alignment_baseline = content_offset_top() + children[last_baseline_item]->top() +
                                        item_baseline(children[last_baseline_item], true);
        }
        for(size_t index = 0; index < children.size(); ++index)
        {
            const auto col = areas[index].column_start - bounds.column_start;
            const auto row = areas[index].row_start - bounds.row_start;
            const auto area_width =
                track_extent(columns, col, areas[index].column_end - bounds.column_start, column_gap);
            const auto area_height = track_extent(rows, row, areas[index].row_end - bounds.row_start, row_gap);
            children[index]->apply_relative_shift(self_size.new_width_height(area_width, area_height));
        }
        return std::max(width, track_extent(columns, 0, static_cast<int>(columns.size()), column_gap));
    }
} // namespace litehtml

std::optional<litehtml::pixel_t> litehtml::render_item_grid::get_first_in_flow_baseline()
{
    ensure_layout();
    return m_first_baseline;
}

litehtml::pixel_t litehtml::render_item_grid::get_first_baseline()
{
    const auto baseline = get_first_in_flow_baseline();
    return baseline ? *baseline : height();
}

litehtml::pixel_t litehtml::render_item_grid::get_last_baseline()
{
    return get_first_baseline();
}

litehtml::pixel_t litehtml::render_item_grid::get_last_baseline_for_alignment()
{
    ensure_layout();
    return m_last_alignment_baseline ? *m_last_alignment_baseline : height();
}
