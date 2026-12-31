#include "litehtml/css_grid.h"
#include "litehtml/css_parser.h"
#include "litehtml/document.h"
#include "litehtml/render_item.h"
#include "litehtml/style.h"
#include "grid_test_container.h"
#include <cmath>
#include <iostream>
#include <string>

namespace
{
    class grid_image_container : public grid_test_container
    {
      public:
        explicit grid_image_container(litehtml::size image_size = litehtml::size{100, 100}) :
            m_image_size(image_size)
        {
        }

        void get_image_size(litehtml::uint_ptr, litehtml::size& size) override
        {
            size = m_image_size;
        }

      private:
        litehtml::size m_image_size;
    };

    bool check(bool condition, const std::string& message)
    {
        if(!condition)
        {
            std::cerr << message << '\n';
        }
        return condition;
    }

    bool parse(const std::string& value, litehtml::grid_track_list& tracks)
    {
        return litehtml::parse_grid_track_list(
            litehtml::normalize(value, litehtml::f_componentize | litehtml::f_remove_whitespace), tracks);
    }
} // namespace

int main()
{
    using namespace litehtml;
    bool            ok = true;
    grid_track_list tracks;

    grid_track_list subgrid_tracks;
    ok                 &= check(parse("subgrid", subgrid_tracks), "subgrid should be a valid template track list");
    ok                 &= check(parse("SUBGRID [first] [middle] [last]", subgrid_tracks),
                                "subgrid should accept consecutive named lines");
    auto subgrid_names  = subgrid_tracks.resolve_subgrid_names(2);
    ok            &= check(subgrid_tracks.is_subgrid() && subgrid_tracks.subgrid_explicit_span() == 2 &&
                               subgrid_names.has_line_name(0, "first") && subgrid_names.has_line_name(1, "middle") &&
                               subgrid_names.has_line_name(2, "last"),
                           "subgrid names should identify successive lines");
    ok            &= check(!parse("subgrid 10px", subgrid_tracks) && subgrid_tracks.is_subgrid() &&
                               subgrid_tracks.resolve_subgrid_names(2).has_line_name(1, "middle"),
                           "invalid subgrid track sizes should not replace the previous value");
    ok            &= check(parse("subgrid [first] repeat(2, [a] [b]) repeat(auto-fill, [c]) [last]", subgrid_tracks),
                           "subgrid should accept fixed and auto-fill name repetitions");
    subgrid_names  = subgrid_tracks.resolve_subgrid_names(7);
    ok            &= check(subgrid_tracks.subgrid_explicit_span() == 5 && subgrid_names.has_line_name(0, "first") &&
                               subgrid_names.has_line_name(1, "a") && subgrid_names.has_line_name(4, "b") &&
                               subgrid_names.has_line_name(5, "c") && subgrid_names.has_line_name(6, "c") &&
                               subgrid_names.has_line_name(7, "last"),
                           "subgrid repeated names should resolve to the parent's span");
    ok            &= check(!parse("subgrid repeat(auto-fit, [x])", subgrid_tracks) &&
                               !parse("subgrid repeat(auto-fill, [x]) repeat(auto-fill, [y])", subgrid_tracks) &&
                               !parse("subgrid repeat(2, 10px)", subgrid_tracks),
                           "invalid subgrid name repetitions should be rejected");
    ok            &= check(parse("subgrid [first] repeat(auto-fill, [a] [b]) [last]", subgrid_tracks),
                           "subgrid auto-fill should accept multiple line-name sets");
    subgrid_names  = subgrid_tracks.resolve_subgrid_names(4);
    ok            &= check(subgrid_names.has_line_name(1, "a") && subgrid_names.has_line_name(2, "b") &&
                               subgrid_names.has_line_name(3, "last") && !subgrid_names.has_line_name(4, "a"),
                           "auto-fill should repeat only complete patterns");
    ok            &= check(parse("subgrid repeat(2000000000, [x])", subgrid_tracks) &&
                               subgrid_tracks.subgrid_explicit_span() == 1999999999 &&
                               subgrid_tracks.resolve_subgrid_names(2).has_line_name(2, "x"),
                           "large subgrid name repetitions should remain compact");

    ok &= check(parse("none", tracks) && tracks.empty(), "none should produce an empty track list");
    ok &= check(parse("100px 25% 2fr auto min-content max-content", tracks) && tracks.size() == 6,
                "simple track list should parse");
    if(tracks.size() == 6)
    {
        ok &= check(tracks[0].min.type == grid_breadth_type::length &&
                        std::abs(tracks[0].min.length.val() - 100) < 0.001f,
                    "fixed track minimum should match its maximum");
        ok &= check(tracks[1].max.length.units() == css_units_percentage, "percentage unit should be preserved");
        ok &= check(tracks[2].min.type == grid_breadth_type::automatic &&
                        tracks[2].max.type == grid_breadth_type::fraction &&
                        std::abs(tracks[2].max.fraction - 2) < 0.001f,
                    "fraction track should have an automatic minimum");
        ok &= check(tracks[4].max.type == grid_breadth_type::min_content &&
                        tracks[5].max.type == grid_breadth_type::max_content,
                    "intrinsic track keywords should be preserved");
    }
    ok &= check(parse("repeat(2, 20px minmax(10%, 3fr))", tracks) && tracks.size() == 4,
                "repeat should expand a multi-track pattern");
    if(tracks.size() == 4)
    {
        ok &= check(tracks[1].min.length.units() == css_units_percentage &&
                        tracks[1].max.type == grid_breadth_type::fraction &&
                        std::abs(tracks[1].max.fraction - 3) < 0.001f,
                    "minmax should preserve its bounds");
    }
    const char* invalid[] = {"",
                             "none 1fr",
                             "-1px",
                             "-1fr",
                             "1",
                             "minmax(1fr, 2fr)",
                             "minmax(auto 1fr)",
                             "repeat(0, 1fr)",
                             "repeat(2.5, 1fr)",
                             "repeat(auto-fit, 1fr)",
                             "repeat(auto-fill, 1fr)",
                             "repeat(auto-fit, minmax(auto, 1fr))",
                             "repeat(auto-fill, auto)",
                             "repeat(auto-fill)",
                             "repeat(auto-fill, 40px) repeat(auto-fit, 40px)",
                             "auto-fill 40px",
                             "repeat(2, repeat(2, 1fr))",
                             "repeat(2147483648, 1fr)",
                             "repeat(1073741824, 1fr 1fr)"};
    for(const auto* value : invalid)
    {
        ok &= check(!parse(value, tracks) && tracks.size() == 4, std::string("invalid track list: ") + value);
    }
    ok &= check(parse("repeat(1025, 1fr)", tracks) && tracks.size() == 1025,
                "explicit track lists should support more than 1024 tracks");
    ok &= check(parse("repeat(1024, 1fr 1fr)", tracks) && tracks.size() == 2048,
                "repeated multi-track patterns should support more than 1024 tracks");
    ok &= check(!parse("repeat(2000000000, 20px 1fr)", tracks) && tracks.size() == 2048,
                "unrepresentable track counts should not change the previous list");
    ok &= check(parse("repeat(2000000000, 1fr)", tracks) && tracks.size() == 2000000000 &&
                    tracks[1999999999].max.type == grid_breadth_type::fraction,
                "large repeated track lists should remain compact and indexable");
    ok &= check(
        parse("1px repeat(2, 2px 3px) 4px", tracks) && tracks.size() == 6 &&
            std::abs(tracks[0].min.length.val() - 1) < 0.001f && std::abs(tracks[1].min.length.val() - 2) < 0.001f &&
            std::abs(tracks[4].min.length.val() - 3) < 0.001f && std::abs(tracks[5].min.length.val() - 4) < 0.001f,
        "track indexing should cross segment and repeat boundaries");
    ok                        &= check(parse("REPEAT(2, MINMAX(AUTO, 1FR))", tracks) && tracks.size() == 2,
                                       "CSS keywords and units should be case-insensitive");
    ok                        &= check(parse("repeat(2, fit-content(50%))", tracks) && tracks.size() == 2 &&
                                           tracks[1].min.type == grid_breadth_type::automatic &&
                                           tracks[1].max.type == grid_breadth_type::fit_content &&
                                           tracks[1].max.length.units() == css_units_percentage,
                                       "fit-content should preserve its limit in repeated tracks");
    const char* invalid_fit[]  = {"fit-content()",     "fit-content(-1px)",     "fit-content(1fr)",
                                  "fit-content(auto)", "fit-content(1px, 2px)", "minmax(auto, fit-content(10px))"};
    for(const auto* value : invalid_fit)
    {
        ok &= check(!parse(value, tracks) && tracks.size() == 2, std::string("invalid fit-content: ") + value);
    }
    ok &= check(parse("repeat(auto-fill, minmax(40px, 1fr))", tracks) && tracks.size() == 1 &&
                    tracks.has_auto_repeat() && tracks[0].min.type == grid_breadth_type::length &&
                    std::abs(tracks[0].min.length.val() - 40) < 0.001f &&
                    tracks[0].max.type == grid_breadth_type::fraction,
                "auto-fill should keep its pattern unresolved with a single placeholder repetition");
    ok &= check(parse("repeat(auto-fit, 40px 20px)", tracks) && tracks.size() == 2 && tracks.has_auto_repeat(),
                "auto-fit should accept multi-track fixed-size patterns");
    ok &= check(parse("repeat(auto-fill, 40px) repeat(2, 100px)", tracks) && tracks.size() == 3 &&
                    tracks.has_auto_repeat() && std::abs(tracks[2].min.length.val() - 100) < 0.001f,
                "a fixed repeat may follow an auto-repeat");
    {
        grid_track_list auto_tracks;
        ok &= check(parse("repeat(auto-fill, minmax(40px, 1fr))", auto_tracks) && auto_tracks.size() == 1,
                    "auto-fill should parse a single placeholder track");
        auto_repeat_info info;
        auto             resolved = auto_tracks.resolve_auto_repeat(200_px, 0_px, true, info);
        ok   &= check(info.present && !info.auto_fit && info.start == 0 && info.count == 5 && resolved.size() == 5 &&
                          resolved[0].min.type == grid_breadth_type::length &&
                          resolved[4].max.type == grid_breadth_type::fraction,
                      "auto-fill should resolve to the largest non-overflowing repetition count");
        info  = {};
        resolved  = auto_tracks.resolve_auto_repeat(0_px, 0_px, false, info);
        ok       &= check(info.present && info.count == 1 && resolved.size() == 1,
                          "auto-fill should resolve to one repetition when the axis is indefinite");
    }
    {
        grid_track_list auto_tracks;
        ok &= check(parse("repeat(auto-fit, 25%)", auto_tracks) && auto_tracks.size() == 1,
                    "auto-fit should accept percentage fixed sizes");
        auto_repeat_info info;
        auto             resolved  = auto_tracks.resolve_auto_repeat(200_px, 0_px, true, info);
        ok                        &= check(info.present && info.auto_fit && info.count == 4 && resolved.size() == 4,
                                           "auto-fit should resolve percentage tracks against the definite container");
    }
    {
        grid_track_list auto_tracks;
        ok &= check(parse("repeat(auto-fill, [col] 40px)", auto_tracks) && auto_tracks.size() == 1,
                    "auto-repeat should accept named lines inside its pattern");
        auto_repeat_info info;
        auto             resolved  = auto_tracks.resolve_auto_repeat(200_px, 0_px, true, info);
        ok                        &= check(info.present && info.count == 5 && resolved.has_line_name(0, "col") &&
                                               resolved.has_line_name(4, "col"),
                                           "resolved auto-repeat should repeat its named lines");
    }
    grid_track_list named_tracks;
    ok &= check(parse("[start] 10px [middle] 20px [end]", named_tracks) && named_tracks.size() == 2,
                "track lists should accept named grid lines");
    ok &= check(named_tracks.has_line_name(0, "start") && named_tracks.has_line_name(1, "middle") &&
                    named_tracks.has_line_name(2, "end") && !named_tracks.has_line_name(0, "Start"),
                "grid line names should preserve positions and case");
    ok &= check(parse("[start] repeat(2, [Col] 10px [end]) [finish] 20px", named_tracks) &&
                    named_tracks.has_line_name(0, "Col") && named_tracks.has_line_name(1, "Col") &&
                    named_tracks.has_line_name(1, "end") && named_tracks.has_line_name(2, "end") &&
                    named_tracks.has_line_name(2, "finish"),
                "repeated line names should merge at pattern boundaries");
    grid_track_list huge_named_tracks;
    ok &= check(parse("repeat(2000000000, [line] 1fr)", huge_named_tracks) &&
                    huge_named_tracks.has_line_name(1999999999, "line"),
                "large named repeats should stay compact and resolve their line names");

    grid_placement placement;
    auto           parse_placement = [&](const std::string& value) {
        return parse_grid_placement(normalize(value, f_componentize | f_remove_whitespace), placement);
    };
    ok &=
        check(parse_placement("-2 / span 3") && placement.start.type == grid_line_type::line &&
                  placement.start.value == -2 && placement.end.type == grid_line_type::span && placement.end.value == 3,
              "placement should preserve negative lines and spans");
    ok &= check(parse_placement("2 span") && placement.start.type == grid_line_type::span &&
                    placement.start.value == 2 && placement.end.type == grid_line_type::automatic,
                "placement should accept reversed span syntax and default its end");
    const char* invalid_placements[] = {"",          "0",   "1.5", "span",      "span -1",   "span 0",
                                        "span span", "1 /", "/ 1", "1 / 2 / 3", "2147483648"};
    for(const auto* value : invalid_placements)
    {
        ok &= check(!parse_placement(value), std::string("invalid placement: ") + value);
    }
    resolved_grid_axis named_axis;
    ok &= check(parse_placement("Col 2 / span end") && resolve_grid_axis(placement, 3, named_axis, &named_tracks) &&
                    named_axis.start && *named_axis.start == 1 && named_axis.span == 1,
                "named spans should search from their opposite edge");
    ok &= check(parse_placement("Col -1") && resolve_grid_axis(placement, 3, named_axis, &named_tracks) &&
                    named_axis.start && *named_axis.start == 1 && named_axis.span == 1,
                "negative named indexes should count from the explicit grid end");
    ok &= check(parse_placement("missing 3") && resolve_grid_axis(placement, 3, named_axis, &named_tracks) &&
                    named_axis.start && *named_axis.start == 6,
                "missing named lines should resolve into the implicit grid");
    ok &= check(parse_placement("span end / Col 2") && resolve_grid_axis(placement, 3, named_axis, &named_tracks) &&
                    named_axis.start && *named_axis.start == -1 && named_axis.span == 2,
                "backward named spans should search implicit lines on the start side");
    ok &= check(parse_placement("-5 / 2") && resolve_grid_axis(placement, 3, named_axis, nullptr, true) &&
                    named_axis.start && *named_axis.start == 0 && named_axis.span == 1,
                "subgrid placement should clamp a span crossing the start edge");
    ok &= check(parse_placement("10000 / span 3000") && resolve_grid_axis(placement, 3, named_axis, nullptr, true) &&
                    named_axis.start && *named_axis.start == 2 && named_axis.span == 1,
                "subgrid placement entirely beyond the end should use its last track");
    ok &= check(parse_placement("span 3000") && resolve_grid_axis(placement, 3, named_axis, nullptr, true) &&
                    !named_axis.start && named_axis.span == 3,
                "an automatic subgrid span should not exceed the inherited grid");

    style declarations;
    style named_areas;
    named_areas.add("grid-template-areas: 'header header' 'main side';");
    ok &= check(named_areas.get_property(_grid_template_areas_).is<grid_template_areas>() &&
                    named_areas.get_property(_grid_template_areas_).get<grid_template_areas>().areas.size() == 3,
                "grid-template-areas should accept rectangular named areas");
    named_areas.add("grid-template-areas: 'header header' 'header side';");
    ok &= check(named_areas.get_property(_grid_template_areas_).get<grid_template_areas>().areas.size() == 3,
                "non-rectangular named areas should not replace a valid template");
    named_areas.add("grid-template-areas: 'header header' 'main';");
    ok &= check(named_areas.get_property(_grid_template_areas_).get<grid_template_areas>().columns == 2,
                "named area rows must have equal widths");
    named_areas.add("grid-template-areas: 'a .' '. a';");
    ok &= check(named_areas.get_property(_grid_template_areas_).get<grid_template_areas>().areas.size() == 3,
                "disconnected named areas should not replace a valid template");
    style area_shorthand;
    area_shorthand.add("grid-area: main; grid-row-start: 2 !important; grid-area: other;");
    ok &= check(area_shorthand.get_property(_grid_row_start_).get<grid_line>().value == 2 &&
                    area_shorthand.get_property(_grid_column_start_).get<grid_line>().name == "other" &&
                    area_shorthand.get_property(_grid_row_end_).get<grid_line>().name == "other" &&
                    area_shorthand.get_property(_grid_column_end_).get<grid_line>().name == "other",
                "grid-area should expand named areas while respecting important longhands");
    area_shorthand.add("grid-area: 1 / 2 / 3 / 4 / 5;");
    ok &= check(area_shorthand.get_property(_grid_column_start_).get<grid_line>().name == "other",
                "invalid grid-area shorthands should preserve prior longhands");
    style grid_template_shorthand;
    grid_template_shorthand.add("grid-template: 20px / 1fr 2fr;");
    ok &= check(grid_template_shorthand.get_property(_grid_template_rows_).is<grid_track_list>() &&
                    grid_template_shorthand.get_property(_grid_template_rows_).get<grid_track_list>().size() == 1 &&
                    grid_template_shorthand.get_property(_grid_template_columns_).is<grid_track_list>() &&
                    grid_template_shorthand.get_property(_grid_template_columns_).get<grid_track_list>().size() == 2,
                "grid-template should expand its row and column track lists");
    grid_template_shorthand.add("grid-auto-columns: 17px; grid-auto-flow: column; grid-template: none;");
    ok &= check(grid_template_shorthand.get_property(_grid_template_rows_).get<grid_track_list>().empty() &&
                    grid_template_shorthand.get_property(_grid_template_columns_).get<grid_track_list>().empty() &&
                    grid_template_shorthand.get_property(_grid_auto_columns_).get<grid_track_list>().size() == 1 &&
                    grid_template_shorthand.get_property(_grid_auto_flow_).get<int>() == grid_auto_flow_column,
                "grid-template should reset explicit tracks without resetting the implicit grid");
    style grid_shorthand;
    grid_shorthand.add("grid-auto-columns: 5px !important; gap: 7px; grid: dense auto-flow 20px 30px / 1fr 2fr;");
    ok &=
        check(grid_shorthand.get_property(_grid_template_rows_).get<grid_track_list>().empty() &&
                  grid_shorthand.get_property(_grid_template_columns_).get<grid_track_list>().size() == 2 &&
                  grid_shorthand.get_property(_grid_auto_rows_).get<grid_track_list>().size() == 2 &&
                  std::abs(grid_shorthand.get_property(_grid_auto_columns_).get<grid_track_list>()[0].max.length.val() -
                           5) < 0.001f &&
                  grid_shorthand.get_property(_grid_auto_flow_).get<int>() == grid_auto_flow_row_dense &&
                  std::abs(grid_shorthand.get_property(_row_gap_).get<css_length>().val() - 7) < 0.001f,
              "grid row-flow shorthand should reset implicit properties, preserve gaps and respect importance");
    grid_shorthand.add("grid: 10px 20px / auto-flow dense 15px;");
    ok &= check(grid_shorthand.get_property(_grid_template_rows_).get<grid_track_list>().size() == 2 &&
                    grid_shorthand.get_property(_grid_template_columns_).get<grid_track_list>().empty() &&
                    grid_shorthand.get_property(_grid_auto_flow_).get<int>() == grid_auto_flow_column_dense &&
                    grid_shorthand.get_property(_grid_auto_rows_).get<grid_track_list>()[0].max.type ==
                        grid_breadth_type::automatic,
                "grid column-flow shorthand should reset rows and set dense column flow");
    grid_shorthand.add("grid: auto-flow 1fr / invalid; grid: 1fr / auto-flow repeat(2, 1px);");
    ok &= check(grid_shorthand.get_property(_grid_template_rows_).get<grid_track_list>().size() == 2 &&
                    grid_shorthand.get_property(_grid_auto_flow_).get<int>() == grid_auto_flow_column_dense,
                "invalid grid shorthands must not partially replace previous longhands");
    grid_shorthand.add("grid: inherit;");
    ok &= check(grid_shorthand.get_property(_grid_template_rows_).is<inherit>() &&
                    grid_shorthand.get_property(_grid_auto_flow_).is<inherit>(),
                "grid shorthand inheritance should expand to its longhands");
    grid_shorthand.add("grid: unset;");
    ok &= check(grid_shorthand.get_property(_grid_template_rows_).get<grid_track_list>().empty() &&
                    grid_shorthand.get_property(_grid_auto_flow_).get<int>() == grid_auto_flow_row,
                "grid unset should reset its non-inherited longhands");
    grid_template_shorthand.add("grid-template: 10px / 1fr; grid-template: \"header header\" / 1fr 1fr;");
    ok &= check(
        grid_template_shorthand.get_property(_grid_template_rows_).get<grid_track_list>().size() == 1 &&
            grid_template_shorthand.get_property(_grid_template_columns_).get<grid_track_list>().size() == 2 &&
            grid_template_shorthand.get_property(_grid_template_areas_).get<grid_template_areas>().areas.size() == 1,
        "grid-template should expand named area strings and columns");
    grid_template_shorthand.add("grid-template: \"header header\" \"header side\" / 1fr 1fr;");
    ok &=
        check(grid_template_shorthand.get_property(_grid_template_areas_).get<grid_template_areas>().areas.size() == 1,
              "invalid area strings should not partially replace a shorthand");
    declarations.add("grid-template-columns: 2fr 20px; grid-template-columns: minmax(1fr, 2fr);");
    const auto& columns  = declarations.get_property(_grid_template_columns_);
    ok                  &= check(columns.is<grid_track_list>() && columns.get<grid_track_list>().size() == 2,
                                 "invalid declarations must not replace valid track lists");
    declarations.add("grid-template-columns: repeat(1025, 1fr);");
    ok &= check(declarations.get_property(_grid_template_columns_).get<grid_track_list>().size() == 2,
                "unrenderable track lists should not replace a supported fallback");
    declarations.add("grid-template-columns: subgrid [a] [b]; grid-auto-columns: subgrid;");
    ok &= check(declarations.get_property(_grid_template_columns_).get<grid_track_list>().is_subgrid() &&
                    !declarations.get_property(_grid_auto_columns_).is<grid_track_list>(),
                "subgrid should be accepted for templates but not for auto tracks");
    grid_template_shorthand.add("grid-template: subgrid / subgrid;");
    ok &= check(grid_template_shorthand.get_property(_grid_template_columns_).get<grid_track_list>().is_subgrid() &&
                    grid_template_shorthand.get_property(_grid_template_rows_).get<grid_track_list>().is_subgrid(),
                "grid-template should accept subgrid on both axes");
    declarations.add("grid-column-start: 3 !important; grid-column: 1 / span 2;");
    const auto& start  = declarations.get_property(_grid_column_start_);
    const auto& end    = declarations.get_property(_grid_column_end_);
    ok                &= check(start.is<grid_line>() && start.get<grid_line>().value == 3 && end.is<grid_line>() &&
                                   end.get<grid_line>().type == grid_line_type::span && end.get<grid_line>().value == 2,
                               "grid shorthand must respect longhand importance");
    declarations.add("grid-row: 2 / span 4; grid-row: 1 / 0;");
    ok &= check(declarations.get_property(_grid_row_start_).is<grid_line>() &&
                    declarations.get_property(_grid_row_start_).get<grid_line>().value == 2 &&
                    declarations.get_property(_grid_row_end_).get<grid_line>().value == 4,
                "invalid grid shorthand must leave both longhands unchanged");
    declarations.add("grid-row: inherit;");
    ok &= check(declarations.get_property(_grid_row_start_).is<inherit>() &&
                    declarations.get_property(_grid_row_end_).is<inherit>(),
                "grid shorthand inheritance must expand to both longhands");
    style invalid_auto;
    invalid_auto.add("grid-auto-columns: repeat(1, 1fr);");
    ok &= check(invalid_auto.empty(), "grid-auto-columns must not accept repeat");
    style patterned_auto;
    patterned_auto.add("grid-auto-columns: 10px 20px;");
    ok &= check(patterned_auto.get_property(_grid_auto_columns_).is<grid_track_list>() &&
                    patterned_auto.get_property(_grid_auto_columns_).get<grid_track_list>().size() == 2,
                "grid-auto-columns should accept a repeating track pattern");
    patterned_auto.add("grid-auto-columns: 1px repeat(1, 1fr); grid-auto-columns: none;");
    patterned_auto.add("grid-auto-columns: [name] 10px;");
    ok &= check(patterned_auto.get_property(_grid_auto_columns_).get<grid_track_list>().size() == 2,
                "invalid implicit track patterns should not replace a valid declaration");
    patterned_auto.add("grid-auto-columns: 2em 3em !important; grid-auto-columns: 1px;");
    ok &= check(std::abs(patterned_auto.get_property(_grid_auto_columns_).get<grid_track_list>()[0].max.length.val() -
                         2) < 0.001f,
                "implicit track patterns should respect declaration importance");
    declarations.add("grid-gap: 1em 10%; row-gap: 5px !important; gap: 2px 3px;");
    const auto& row_gap     = declarations.get_property(_row_gap_);
    const auto& column_gap  = declarations.get_property(_column_gap_);
    ok                     &= check(row_gap.is<css_length>() && column_gap.is<css_length>() &&
                                        std::abs(row_gap.get<css_length>().val() - 5) < 0.001f &&
                                        std::abs(column_gap.get<css_length>().val() - 3) < 0.001f,
                                    "gap aliases and shorthand should respect importance");
    declarations.add("gap: 1px -1px; grid-auto-flow: column; grid-auto-flow: row column;");
    ok &= check(std::abs(declarations.get_property(_row_gap_).get<css_length>().val() - 5) < 0.001f &&
                    std::abs(declarations.get_property(_column_gap_).get<css_length>().val() - 3) < 0.001f &&
                    declarations.get_property(_grid_auto_flow_).is<int>() &&
                    declarations.get_property(_grid_auto_flow_).get<int>() == grid_auto_flow_column,
                "invalid gap or flow should not replace valid declarations");
    declarations.add("grid-auto-flow: dense column;");
    ok &= check(declarations.get_property(_grid_auto_flow_).is<int>() &&
                    declarations.get_property(_grid_auto_flow_).get<int>() == grid_auto_flow_column_dense,
                "dense and direction should parse in either order");
    declarations.add("grid-auto-flow: dense dense;");
    ok &= check(declarations.get_property(_grid_auto_flow_).get<int>() == grid_auto_flow_column_dense,
                "invalid dense flow should not replace the previous declaration");

    grid_test_container container;
    const auto          doc = document::createFromString(
        "<div id='parent' style='font-size: 20px; --tracks: 2em 25%; grid-template-columns: var(--tracks); "
        "grid-column: -2 / span 3'><div id='child' style='font-size: 10px; grid-template-columns: inherit; "
        "grid-column: inherit; grid-auto-columns: minmax(1em, 2fr); grid-auto-flow: column; "
        "grid-gap: 2em 5%'></div></div>"
        "<div id='cascade' style='--lines: 1 / span 2; --spacing: 1em 2em; grid-column: var(--lines); "
        "grid-column-start: 4; gap: var(--spacing); column-gap: 3px'></div>"
        "<div id='cascade-reverse' style='--lines: 1 / 2; grid-column-start: 4; grid-column: var(--lines)'></div>"
        "<div id='bad-var' style='grid-column-start: 4; grid-column: var(--missing)'></div>"
        "<div id='grid-var' style='--definition:auto-flow 20px / 30px 40px;grid:var(--definition);"
        "grid-template-columns:50px'></div>"
        "<div id='grid-bad-var' style='grid-template-columns:50px;grid:var(--missing)'></div>"
        "<div id='repeated-units' style='font-size:10px; grid-template-columns:repeat(512, 2em 1fr)'></div>",
        &container);
    const auto parent  = doc->root()->select_one("#parent");
    const auto child   = doc->root()->select_one("#child");
    ok                &= check(parent && child, "test document should contain both elements");
    if(parent && child)
    {
        const auto& parent_tracks = parent->css().get_grid_template_columns();
        const auto& child_tracks  = child->css().get_grid_template_columns();
        ok &= check(parent_tracks.size() == 2 && child_tracks.size() == 2, "track list should resolve var and inherit");
        if(parent_tracks.size() == 2 && child_tracks.size() == 2)
        {
            ok &= check(parent_tracks[0].min.length.units() == css_units_px &&
                            std::abs(parent_tracks[0].min.length.val() - 40) < 0.001f &&
                            std::abs(child_tracks[0].min.length.val() - 40) < 0.001f &&
                            child_tracks[1].max.length.units() == css_units_percentage,
                        "computed tracks should resolve em once and retain percentages");
        }
        ok &= check(child->css().get_grid_column_start().value == -2 &&
                        child->css().get_grid_column_end().type == grid_line_type::span &&
                        child->css().get_grid_column_end().value == 3,
                    "grid line shorthand should inherit computed values");
        ok &= check(child->css().get_grid_auto_rows().max.type == grid_breadth_type::automatic,
                    "implicit track sizing should default to auto");
        ok &= check(child->css().get_grid_auto_columns().min.type == grid_breadth_type::length &&
                        std::abs(child->css().get_grid_auto_columns().min.length.val() - 10) < 0.001f &&
                        child->css().get_grid_auto_columns().max.type == grid_breadth_type::fraction &&
                        child->css().get_grid_auto_flow() == grid_auto_flow_column &&
                        std::abs(child->css().get_row_gap().val() - 20) < 0.001f &&
                        child->css().get_column_gap().units() == css_units_percentage,
                    "implicit track, auto-flow and gaps should compute using the element's font");
    }
    const auto cascade      = doc->root()->select_one("#cascade");
    const auto reverse      = doc->root()->select_one("#cascade-reverse");
    const auto bad_var      = doc->root()->select_one("#bad-var");
    const auto grid_var     = doc->root()->select_one("#grid-var");
    const auto grid_bad_var = doc->root()->select_one("#grid-bad-var");
    ok &= check(grid_var && grid_var->css().get_grid_template_columns().size() == 1 &&
                    std::abs(grid_var->css().get_grid_template_columns()[0].max.length.val() - 50) < 0.001f &&
                    std::abs(grid_var->css().get_grid_auto_rows().max.length.val() - 20) < 0.001f && grid_bad_var &&
                    grid_bad_var->css().get_grid_template_columns().empty(),
                "variable grid shorthands should preserve cascade order and reset invalid values");
    const auto repeated_units = doc->root()->select_one("#repeated-units");
    if(repeated_units)
    {
        const auto& repeated_tracks = repeated_units->css().get_grid_template_columns();
        ok &= check(repeated_tracks.size() == 1024 && repeated_tracks[1022].min.length.units() == css_units_px &&
                        std::abs(repeated_tracks[1022].min.length.val() - 20) < 0.001f &&
                        repeated_tracks[1023].max.type == grid_breadth_type::fraction,
                    "computed repeated patterns should preserve converted units and indexing");
    } else
    {
        ok &= check(false, "repeated unit test element should exist");
    }
    ok &= check(cascade && reverse && bad_var, "cascade test elements should exist");
    if(cascade && reverse && bad_var)
    {
        ok &= check(cascade->css().get_grid_column_start().value == 4 &&
                        cascade->css().get_grid_column_end().value == 2 &&
                        std::abs(cascade->css().get_column_gap().val() - 3) < 0.001f,
                    "later longhands must override variable shorthands");
        ok &=
            check(reverse->css().get_grid_column_start().value == 1 && reverse->css().get_grid_column_end().value == 2,
                  "later variable shorthands must override earlier longhands");
        ok &= check(bad_var->css().get_grid_column_start().type == grid_line_type::automatic,
                    "invalid variable shorthands must reset the affected longhands");
    }
    const auto supports_doc = document::createFromString(
        "<style>@supports (grid-template-columns: 1fr) { #probe { width: 111px } } "
        "@supports (grid-template-columns: minmax(1fr,2fr)) { #probe { width: 222px } } "
        "@supports (grid-template-columns: repeat(1025,1fr)) { #probe { width: 333px } } "
        "@supports (gap: 1px) { #probe { height: 111px } } "
        "@supports (grid-auto-flow: row dense) { #probe { height: 222px } } "
        "@supports (grid-auto-columns: 10px fit-content(20px)) { #pattern-probe { width: 42px } } "
        "@supports (grid-template-columns: fit-content(1fr)) { #pattern-probe { width: 84px } }"
        "@supports (grid-template: 10px / 1fr) { #shorthand-probe { width: 31px } } "
        "@supports (grid: auto-flow 10px / 1fr) { #shorthand-probe { height: 32px } } "
        "@supports (grid-template: \"a a\" / 1fr 1fr) { #shorthand-probe { width: 62px } }"
        "</style><div id='probe'></div><div id='pattern-probe'></div><div id='shorthand-probe'></div>",
        &container);
    const auto probe  = supports_doc->root()->select_one("#probe");
    ok               &= check(probe && std::abs(probe->css().get_width().val() - 111) < 0.001f &&
                                  std::abs(probe->css().get_height().val() - 222) < 0.001f,
                              "feature queries should accept supported grid syntax and reject unsupported syntax");
    const auto pattern_probe = supports_doc->root()->select_one("#pattern-probe");
    ok &= check(pattern_probe && std::abs(pattern_probe->css().get_width().val() - 42) < 0.001f,
                "feature queries should recognize valid implicit patterns and reject invalid fit-content");
    const auto shorthand_probe = supports_doc->root()->select_one("#shorthand-probe");
    ok &= check(shorthand_probe && std::abs(shorthand_probe->css().get_width().val() - 62) < 0.001f &&
                    std::abs(shorthand_probe->css().get_height().val() - 32) < 0.001f,
                "feature queries should recognize named-area shorthand syntax");
    resolved_grid_axis axis;
    placement.start  = {grid_line_type::line, -4};
    placement.end    = {grid_line_type::line, -1};
    ok              &= check(resolve_grid_axis(placement, 2, axis) && axis.start && *axis.start == -1 && axis.span == 3,
                             "negative lines should resolve relative to the explicit grid");
    placement.start  = {grid_line_type::span, 2};
    placement.end    = {grid_line_type::line, 3};
    ok              &= check(resolve_grid_axis(placement, 4, axis) && axis.start && *axis.start == 0 && axis.span == 2,
                             "a span before a definite line should resolve backwards");
    placement.start  = {grid_line_type::automatic, 0};
    placement.end    = {grid_line_type::span, 3};
    ok              &= check(resolve_grid_axis(placement, 4, axis) && !axis.start && axis.span == 3,
                             "an automatic axis should retain its span");
    placement.start  = {grid_line_type::line, 2000000000};
    placement.end    = {grid_line_type::automatic, 0};
    ok              &= check(!resolve_grid_axis(placement, 2, axis), "extreme line numbers must not overflow");
    std::vector<grid_item_placement> items(4);
    std::vector<grid_area>           areas;
    grid_area                        bounds;
    items[1].columns.start = {grid_line_type::line, 2};
    items[1].rows.start    = {grid_line_type::line, 1};
    items[2].columns.end   = {grid_line_type::span, 2};
    ok &= check(place_grid_items(items, 3, 0, grid_auto_flow_row, areas, bounds) && areas.size() == 4,
                "row auto-placement should succeed");
    if(areas.size() == 4)
    {
        ok &= check(areas[0].column_start == 0 && areas[0].row_start == 0 && areas[1].column_start == 1 &&
                        areas[1].row_start == 0 && areas[2].column_start == 0 && areas[2].column_end == 2 &&
                        areas[2].row_start == 1 && areas[3].column_start == 2 && areas[3].row_start == 1,
                    "row auto-placement should skip occupied cells and fit spans");
    }
    ok &= check(bounds.column_end == 3 && bounds.row_end == 2, "implicit rows should extend grid bounds");
    items.assign(3, {});
    items[0].order         = 1;
    items[2].rows.start    = {grid_line_type::line, -2};
    items[2].columns.start = {grid_line_type::line, 1};
    ok &= check(place_grid_items(items, 0, 2, grid_auto_flow_column, areas, bounds) && areas.size() == 3,
                "column auto-placement should succeed");
    if(areas.size() == 3)
    {
        ok &= check(areas[2].column_start == 0 && areas[2].row_start == 1 && areas[1].column_start == 0 &&
                        areas[1].row_start == 0 && areas[0].column_start == 1 && areas[0].row_start == 0,
                    "column flow should honor order and negative lines");
    }
    items.assign(2, {});
    items[0].columns.start = items[1].columns.start = {grid_line_type::line, -4};
    items[0].rows.start = items[1].rows.start = {grid_line_type::line, 1};
    ok &= check(place_grid_items(items, 2, 1, grid_auto_flow_row, areas, bounds) && areas.size() == 2 &&
                    areas[0].column_start == -1 && areas[1].column_start == -1 && bounds.column_start == -1,
                "explicit placements may overlap and create tracks before the explicit grid");
    items[0].columns.start  = {grid_line_type::line, 2000000000};
    ok                     &= check(!place_grid_items(items, 2, 1, grid_auto_flow_row, areas, bounds),
                                    "extreme line numbers must not overflow or allocate an unbounded grid");
    items.assign(4, {});
    items[0].rows.start    = {grid_line_type::line, 1};
    items[0].columns.start = {grid_line_type::line, 3};
    items[1].rows.start    = {grid_line_type::line, 1};
    items[2].rows.start    = {grid_line_type::line, 1};
    items[3].columns.start = {grid_line_type::line, 1};
    ok &= check(place_grid_items(items, 3, 0, grid_auto_flow_row, areas, bounds) && areas.size() == 4,
                "partially positioned items should be placed");
    if(areas.size() == 4)
    {
        ok &= check(areas[0].column_start == 2 && areas[1].column_start == 0 && areas[2].column_start == 1 &&
                        areas[3].column_start == 0 && areas[3].row_start == 1,
                    "row-locked items should fill earlier vacancies before advancing the sparse cursor");
    }
    items.assign(3, {});
    items[0].columns.end = {grid_line_type::span, 2};
    items[1].columns.end = {grid_line_type::span, 2};
    ok &= check(place_grid_items(items, 3, 0, grid_auto_flow_row_dense, areas, bounds) && areas.size() == 3 &&
                    areas[2].column_start == 2 && areas[2].row_start == 0,
                "dense row placement should backfill an earlier gap");
    items.assign(3, {});
    items[0].rows.end = {grid_line_type::span, 2};
    items[1].rows.end = {grid_line_type::span, 2};
    ok &= check(place_grid_items(items, 0, 3, grid_auto_flow_column_dense, areas, bounds) && areas.size() == 3 &&
                    areas[2].row_start == 2 && areas[2].column_start == 0,
                "dense column placement should backfill an earlier gap");
    items.assign(3, {});
    items[0].rows.start = items[1].rows.start = items[2].rows.start = {grid_line_type::line, 1};
    items[0].columns.start                                          = {grid_line_type::line, 2};
    items[1].columns.end                                            = {grid_line_type::span, 2};
    ok &= check(place_grid_items(items, 3, 1, grid_auto_flow_row_dense, areas, bounds) && areas.size() == 3 &&
                    areas[2].column_start == 0 && areas[2].row_start == 0,
                "dense placement should backfill gaps among row-locked items");
    items.assign(6, {});
    ok &= check(place_grid_items(items, 2, 2, grid_auto_flow_row, areas, bounds, nullptr, nullptr, true, true) &&
                    areas.size() == 6 && areas[0].column_start == 0 && areas[0].row_start == 0 &&
                    areas[3].column_start == 1 && areas[3].row_start == 1 && areas[4].column_start == 0 &&
                    areas[4].row_start == 1 && areas[5].column_start == 1 && areas[5].row_start == 1 &&
                    bounds.column_start == 0 && bounds.column_end == 2 && bounds.row_start == 0 && bounds.row_end == 2,
                "bounded auto-placement should clamp overflow without creating implicit tracks");
    ok &= check(place_grid_items(items, 2, 2, grid_auto_flow_row, areas, bounds, nullptr, nullptr, false, true) &&
                    areas.size() == 6 && areas[4].column_start == 0 && areas[4].row_start == 1 &&
                    areas[5].column_start == 1 && areas[5].row_start == 1 && bounds.row_end == 2,
                "a bounded row axis should clamp overflow independently of standalone columns");
    ok &= check(place_grid_items(items, 2, 2, grid_auto_flow_column, areas, bounds, nullptr, nullptr, true, true) &&
                    areas.size() == 6 && areas[4].column_start == 1 && areas[4].row_start == 0 &&
                    areas[5].column_start == 1 && areas[5].row_start == 1 && bounds.column_end == 2,
                "column auto-placement should clamp overflow in the bounded column axis");
    items.assign(1, {});
    items[0].columns.start = {grid_line_type::line, 10000};
    items[0].rows.start    = {grid_line_type::line, -10000};
    ok &= check(place_grid_items(items, 2, 2, grid_auto_flow_row, areas, bounds, nullptr, nullptr, true, true) &&
                    areas[0].column_start == 1 && areas[0].row_start == 0,
                "bounded explicit placement should clamp to inherited tracks");
    std::vector<pixel_t> sizes = {100, 0, 0};
    ok    &= check(distribute_grid_fractions(400, {0, 2, 1}, sizes) && sizes[0] == 100_px && sizes[1] == 200_px &&
                       sizes[2] == 100_px,
                   "fractional tracks should divide space after fixed tracks");
    sizes  = {80, 0};
    ok    &= check(distribute_grid_fractions(100, {1, 1}, sizes) && sizes[0] == 80_px && sizes[1] == 20_px,
                   "fractional tracks should freeze at their minimum sizes");
    sizes  = {0, 0};
    ok    &= check(distribute_grid_fractions(100, {0.25f, 0.25f}, sizes) && sizes[0] == 25_px && sizes[1] == 25_px,
                   "fractional factors below one should leave unused space");
    sizes  = {50, 0};
    ok    &= check(distribute_grid_fractions(20, {1, 1}, sizes) && sizes[0] == 50_px && sizes[1] == 0_px,
                   "fractional tracks should not shrink below their minimum sizes");
    ok    &= check(!distribute_grid_fractions(100, {-1, 1}, sizes) && sizes[0] == 50_px && sizes[1] == 0_px,
                   "invalid fractional factors should leave sizes unchanged");
    const auto layout_doc = document::createFromString(
        "<style>body{margin:0} .grid{display:grid;width:300px;grid-template-columns:100px 1fr 2fr;"
        "grid-auto-rows:20px;gap:10px}.grid div{height:20px}</style>"
        "<div class='grid'><div id='one'></div><div id='two'></div><div id='three'></div>"
        "<div id='four'></div></div>",
        &container);
    layout_doc->render(800);
    const auto one    = layout_doc->root()->select_one("#one");
    const auto two    = layout_doc->root()->select_one("#two");
    const auto three  = layout_doc->root()->select_one("#three");
    const auto four   = layout_doc->root()->select_one("#four");
    ok               &= check(one && two && three && four, "grid layout test elements should exist");
    if(one && two && three && four)
    {
        auto first   = one->get_placement();
        auto second  = two->get_placement();
        auto third   = three->get_placement();
        auto fourth  = four->get_placement();
        ok          &= check(first.x == 0_px && first.width == 100_px && second.x == 110_px && second.width == 60_px &&
                                 third.x == 180_px && third.width == 120_px && fourth.x == 0_px && fourth.y == 30_px,
                             "grid should size fractional columns, gaps and implicit rows");
    }
    const auto auto_fit_gap_doc = document::createFromString(
        "<style>body{margin:0}.grid{display:grid;width:400px;margin-bottom:10px;"
        "grid-template-columns:repeat(auto-fit,minmax(0,1fr));column-gap:48px}"
        ".control{column-gap:0}.positive{grid-template-columns:repeat(auto-fit,minmax(80px,1fr));column-gap:20px}"
        ".fill{grid-template-columns:repeat(auto-fill,minmax(80px,1fr));column-gap:20px}"
        ".grid div{height:10px}</style>"
        "<div class='grid' id='fit-zero'><div id='fit-zero-item'></div></div>"
        "<div class='grid control' id='fit-zero-no-gap'><div id='fit-zero-no-gap-item'></div></div>"
        "<div class='grid positive' id='fit-positive'><div id='fit-a'></div><div id='fit-b'></div>"
        "<div id='fit-c'></div></div>"
        "<div class='grid fill' id='fill-positive'><div id='fill-a'></div><div id='fill-b'></div>"
        "<div id='fill-c'></div></div>",
        &container);
    auto_fit_gap_doc->render(800);
    const auto fit_zero        = auto_fit_gap_doc->root()->select_one("#fit-zero-item");
    const auto fit_zero_no_gap = auto_fit_gap_doc->root()->select_one("#fit-zero-no-gap-item");
    const auto fit_a           = auto_fit_gap_doc->root()->select_one("#fit-a");
    const auto fit_b           = auto_fit_gap_doc->root()->select_one("#fit-b");
    const auto fit_c           = auto_fit_gap_doc->root()->select_one("#fit-c");
    const auto fill_a          = auto_fit_gap_doc->root()->select_one("#fill-a");
    const auto fill_b          = auto_fit_gap_doc->root()->select_one("#fill-b");
    const auto fill_c          = auto_fit_gap_doc->root()->select_one("#fill-c");
    ok &= check(fit_zero && fit_zero->get_placement().x == 0_px && fit_zero->get_placement().width == 400_px,
                "auto-fit should collapse gutters behind empty minimum-size tracks around the used column");
    ok &= check(fit_zero_no_gap && fit_zero_no_gap->get_placement().x == 0_px &&
                    fit_zero_no_gap->get_placement().width == 400_px,
                "auto-fit without gaps should keep the used column at the grid width");
    ok &= check(fit_a && fit_b && fit_c && fit_a->get_placement().x == 0_px && fit_a->get_placement().width == 120_px &&
                    fit_b->get_placement().x == 140_px && fit_b->get_placement().width == 120_px &&
                    fit_c->get_placement().x == 280_px && fit_c->get_placement().width == 120_px &&
                    fit_c->get_placement().right() == 400_px,
                "auto-fit should not reserve gutters for collapsed trailing tracks");
    ok &= check(fill_a && fill_b && fill_c && fill_a->get_placement().x == 0_px &&
                    fill_a->get_placement().width == 85_px && fill_b->get_placement().x == 105_px &&
                    fill_b->get_placement().width == 85_px && fill_c->get_placement().x == 210_px &&
                    fill_c->get_placement().width == 85_px,
                "auto-fill should keep gutters for its empty tracks");
    const auto collapsed_alignment_doc = document::createFromString(
        "<style>body{margin:0}"
        ".grid{display:grid;width:200px;height:200px;grid-template-columns:repeat(auto-fit,20px);"
        "grid-template-rows:repeat(auto-fit,20px);grid-row-gap:10px;grid-column-gap:10px;"
        "align-content:space-evenly;justify-content:space-evenly}"
        ".grid div{width:20px;height:20px}</style>"
        "<div class='grid'>"
        "<div id='even-a' style='grid-row:1;grid-column:3'></div>"
        "<div id='even-b' style='grid-row:1;grid-column:4'></div>"
        "<div id='even-c' style='grid-row:3;grid-column:1'></div>"
        "<div id='even-d' style='grid-row:4;grid-column:1'></div>"
        "</div>",
        &container);
    collapsed_alignment_doc->render(800);
    const auto even_a = collapsed_alignment_doc->root()->select_one("#even-a");
    const auto even_b = collapsed_alignment_doc->root()->select_one("#even-b");
    const auto even_c = collapsed_alignment_doc->root()->select_one("#even-c");
    const auto even_d = collapsed_alignment_doc->root()->select_one("#even-d");
    ok &= check(even_a && even_b && even_c && even_d &&
                    even_a->get_placement().x == 90_px && even_a->get_placement().y == 30_px &&
                    even_b->get_placement().x == 150_px && even_b->get_placement().y == 30_px &&
                    even_c->get_placement().x == 30_px && even_c->get_placement().y == 90_px &&
                    even_d->get_placement().x == 30_px && even_d->get_placement().y == 150_px,
                "collapsed tracks should keep alignment gaps between non-collapsed tracks");
    const auto collapsed_stretch_doc = document::createFromString(
        "<style>body{margin:0}"
        ".grid{display:grid;width:200px;height:200px;grid-template-columns:repeat(auto-fit,minmax(25px,auto));"
        "grid-template-rows:repeat(auto-fit,minmax(25px,auto));grid-row-gap:10px;grid-column-gap:10px;"
        "align-content:stretch;justify-content:stretch}</style>"
        "<div class='grid'>"
        "<div id='stretch-a' style='grid-row:1;grid-column:3'></div>"
        "<div id='stretch-b' style='grid-row:1;grid-column:4'></div>"
        "<div id='stretch-c' style='grid-row:3;grid-column:1'></div>"
        "<div id='stretch-d' style='grid-row:4;grid-column:1'></div>"
        "</div>",
        &container);
    collapsed_stretch_doc->render(800);
    const auto stretch_a = collapsed_stretch_doc->root()->select_one("#stretch-a");
    const auto stretch_b = collapsed_stretch_doc->root()->select_one("#stretch-b");
    const auto stretch_c = collapsed_stretch_doc->root()->select_one("#stretch-c");
    const auto stretch_d = collapsed_stretch_doc->root()->select_one("#stretch-d");
    ok &= check(stretch_a && stretch_b && stretch_c && stretch_d &&
                    stretch_a->get_placement().x == 70_px && stretch_a->get_placement().y == 0_px &&
                    stretch_a->get_placement().width == 60_px && stretch_a->get_placement().height == 60_px &&
                    stretch_b->get_placement().x == 140_px && stretch_b->get_placement().y == 0_px &&
                    stretch_c->get_placement().x == 0_px && stretch_c->get_placement().y == 70_px &&
                    stretch_d->get_placement().x == 0_px && stretch_d->get_placement().y == 140_px,
                "collapsed tracks should keep stretch gaps between non-collapsed tracks");
    const auto subgrid_doc = document::createFromString(
        "<style>body{margin:0}.parent{display:grid;width:230px;grid-template-columns:40px 70px 100px;"
        "grid-template-rows:20px 30px;gap:10px}.sub{display:grid;grid-column:2 / 4;grid-row:1 / 3;"
        "grid-template-columns:subgrid;grid-template-rows:subgrid}</style>"
        "<div class='parent'><div class='sub'><div id='sub-first'></div><div id='sub-second'></div>"
        "<div id='sub-third'></div><div id='sub-fourth'></div></div></div>",
        &container);
    subgrid_doc->render(800);
    const auto sub_first  = subgrid_doc->root()->select_one("#sub-first");
    const auto sub_second = subgrid_doc->root()->select_one("#sub-second");
    const auto sub_third  = subgrid_doc->root()->select_one("#sub-third");
    const auto sub_fourth = subgrid_doc->root()->select_one("#sub-fourth");
    ok &= check(sub_first && sub_second && sub_third && sub_fourth && sub_first->get_placement().width == 70_px &&
                    sub_first->get_placement().height == 20_px && sub_second->get_placement().x == 130_px &&
                    sub_second->get_placement().width == 100_px && sub_third->get_placement().y == 30_px &&
                    sub_third->get_placement().height == 30_px && sub_fourth->get_placement().x == 130_px &&
                    sub_fourth->get_placement().y == 30_px,
                "subgrid items should use the parent grid's spanned tracks and gaps");
    const auto subgrid_stretch_doc = document::createFromString(
        "<style>body{margin:0}.parent{display:grid;width:180px;grid-template-columns:70px 100px;"
        "grid-template-rows:20px 30px;gap:10px}.sub{display:grid;grid-column:1 / 3;grid-row:1 / 3;"
        "grid-template:subgrid / subgrid;width:10px;height:10px;justify-self:end;align-self:end}</style>"
        "<div class='parent'><div class='sub' id='stretch-sub'><div></div></div></div>",
        &container);
    subgrid_stretch_doc->render(800);
    const auto stretch_subgrid = subgrid_stretch_doc->root()->select_one("#stretch-sub");
    ok &= check(stretch_subgrid && stretch_subgrid->get_placement().x == 0_px &&
                    stretch_subgrid->get_placement().y == 0_px && stretch_subgrid->get_placement().width == 180_px &&
                    stretch_subgrid->get_placement().height == 60_px,
                "subgrids should stretch to their parent area on each subgridded axis");
    const auto subgrid_span_doc = document::createFromString(
        "<style>body{margin:0}.parent{display:grid;width:120px;grid-template-columns:30px 30px 30px 30px;"
        "grid-template-rows:20px}.sub{display:grid;grid-template-columns:subgrid [a] [b] [c]}</style>"
        "<div class='parent'><div class='sub' id='implicit-span-sub'><div></div><div id='implicit-span-second'></div>"
        "</div></div>",
        &container);
    subgrid_span_doc->render(800);
    const auto implicit_span_sub    = subgrid_span_doc->root()->select_one("#implicit-span-sub");
    const auto implicit_span_second = subgrid_span_doc->root()->select_one("#implicit-span-second");
    ok &= check(implicit_span_sub && implicit_span_second && implicit_span_sub->get_placement().width == 60_px &&
                    implicit_span_second->get_placement().x == 30_px,
                "an automatic subgrid span should follow its specified line-name list");
    const auto subgrid_intrinsic_doc = document::createFromString(
        "<style>body{margin:0}.parent{display:grid;width:300px;grid-template-columns:max-content max-content;"
        "grid-template-rows:20px;column-gap:10px;justify-content:start}.sub{display:grid;grid-column:1 / 3;"
        "grid-template-columns:subgrid}#intrinsic-first{width:40px}#intrinsic-second{width:100px}</style>"
        "<div class='parent'><div class='sub'><div id='intrinsic-first'></div><div id='intrinsic-second'></div>"
        "</div></div>",
        &container);
    subgrid_intrinsic_doc->render(800);
    const auto intrinsic_first  = subgrid_intrinsic_doc->root()->select_one("#intrinsic-first");
    const auto intrinsic_second = subgrid_intrinsic_doc->root()->select_one("#intrinsic-second");
    ok &= check(intrinsic_first && intrinsic_second && intrinsic_first->get_placement().x == 0_px &&
                    intrinsic_second->get_placement().x == 50_px && intrinsic_second->get_placement().width == 100_px,
                "subgrid descendants should size their individual parent tracks");
    const auto subgrid_intrinsic_names_doc = document::createFromString(
        "<style>body{margin:0}.parent{display:grid;width:300px;grid-template-columns:[a] max-content [b] max-content "
        "[c];"
        "grid-template-rows:20px;column-gap:10px;justify-content:start}.sub{display:grid;grid-column:1 / 3;"
        "grid-template-columns:subgrid}#intrinsic-named-first{grid-column:a / b;width:40px}"
        "#intrinsic-named-second{grid-column:b / c;width:100px}</style>"
        "<div class='parent'><div class='sub'><div id='intrinsic-named-first'></div>"
        "<div id='intrinsic-named-second'></div></div></div>",
        &container);
    subgrid_intrinsic_names_doc->render(800);
    const auto intrinsic_named_first  = subgrid_intrinsic_names_doc->root()->select_one("#intrinsic-named-first");
    const auto intrinsic_named_second = subgrid_intrinsic_names_doc->root()->select_one("#intrinsic-named-second");
    ok &= check(intrinsic_named_first && intrinsic_named_second && intrinsic_named_first->get_placement().x == 0_px &&
                    intrinsic_named_second->get_placement().x == 50_px,
                "inherited line names should determine subgrid intrinsic contributions");
    const auto subgrid_names_doc = document::createFromString(
        "<style>body{margin:0}.parent{display:grid;width:230px;grid-template-columns:[a] 40px [b] 70px [c] 100px [d];"
        "grid-template-rows:20px;column-gap:10px}.sub{display:grid;grid-column:2 / 4;"
        "grid-template-columns:subgrid [local-start] [local-middle] [local-end];column-gap:0}"
        "#named-sub-first{grid-column:b / c}#named-sub-second{grid-column:local-middle / local-end}</style>"
        "<div class='parent'><div class='sub'><div id='named-sub-first'></div><div id='named-sub-second'></div>"
        "</div></div>",
        &container);
    subgrid_names_doc->render(800);
    const auto named_sub_first  = subgrid_names_doc->root()->select_one("#named-sub-first");
    const auto named_sub_second = subgrid_names_doc->root()->select_one("#named-sub-second");
    ok &= check(named_sub_first && named_sub_second && named_sub_first->get_placement().x == 50_px &&
                    named_sub_first->get_placement().width == 75_px && named_sub_second->get_placement().x == 125_px &&
                    named_sub_second->get_placement().width == 105_px,
                "subgrids should combine parent and local line names and honor an explicit zero gap");
    const auto subgrid_rows_doc = document::createFromString(
        "<style>body{margin:0}.parent{display:grid;width:100px;grid-template-columns:100px;"
        "grid-template-rows:auto auto;row-gap:10px}.sub{display:grid;grid-row:1 / 3;grid-template-rows:subgrid}"
        "#row-sub-first{height:20px}#row-sub-second{height:30px}</style>"
        "<div class='parent'><div class='sub'><div id='row-sub-first'></div><div id='row-sub-second'></div>"
        "</div></div>",
        &container);
    subgrid_rows_doc->render(800);
    const auto row_sub_first  = subgrid_rows_doc->root()->select_one("#row-sub-first");
    const auto row_sub_second = subgrid_rows_doc->root()->select_one("#row-sub-second");
    ok &= check(row_sub_first && row_sub_second && row_sub_first->get_placement().y == 0_px &&
                    row_sub_first->get_placement().height == 20_px && row_sub_second->get_placement().y == 30_px &&
                    row_sub_second->get_placement().height == 30_px,
                "subgrid descendants should size their individual parent rows");
    const auto named_doc = document::createFromString(
        "<style>body{margin:0}.grid{display:grid;width:120px;grid-template-columns:[left] 40px [center] 80px [right];"
        "grid-template-rows:20px 30px;grid-template-areas:'head head' 'main side'}"
        "#named-head{grid-area:head}#named-main{grid-area:main}"
        "#named-side{grid-column:side-start / side-end;grid-row:side}</style>"
        "<div class='grid'><div id='named-side'></div><div id='named-head'></div><div id='named-main'></div></div>",
        &container);
    named_doc->render(800);
    const auto named_head = named_doc->root()->select_one("#named-head");
    const auto named_main = named_doc->root()->select_one("#named-main");
    const auto named_side = named_doc->root()->select_one("#named-side");
    ok &=
        check(named_head && named_head->get_placement().x == 0_px && named_head->get_placement().y == 0_px &&
                  named_head->get_placement().width == 120_px && named_head->get_placement().height == 20_px &&
                  named_main && named_main->get_placement().x == 0_px && named_main->get_placement().y == 20_px &&
                  named_main->get_placement().width == 40_px && named_side && named_side->get_placement().x == 40_px &&
                  named_side->get_placement().y == 20_px && named_side->get_placement().width == 80_px,
              "named areas and their generated lines should place grid items independently of source order");
    const auto named_shorthand_doc = document::createFromString(
        "<style>body{margin:0}.grid{display:grid;width:120px;"
        "grid-template:[top] 'head head' 20px [bottom] [content] 'main side' 30px [end] / "
        "[left] 40px [center] 80px [right]}#short-head{grid-area:head}"
        "#short-main{grid-column:left / center;grid-row:content / end}"
        "#short-side{--area:side;grid-area:var(--area)}</style>"
        "<div class='grid'><div id='short-side'></div><div id='short-head'></div><div id='short-main'></div></div>",
        &container);
    named_shorthand_doc->render(800);
    const auto short_head  = named_shorthand_doc->root()->select_one("#short-head");
    const auto short_main  = named_shorthand_doc->root()->select_one("#short-main");
    const auto short_side  = named_shorthand_doc->root()->select_one("#short-side");
    ok                    &= check(
        short_head && short_head->get_placement().width == 120_px && short_head->get_placement().height == 20_px &&
            short_main && short_main->get_placement().x == 0_px && short_main->get_placement().y == 20_px &&
            short_main->get_placement().width == 40_px && short_side && short_side->get_placement().x == 40_px &&
            short_side->get_placement().y == 20_px && short_side->get_placement().width == 80_px,
        "named shorthand areas and adjacent row line-name blocks should drive rendered placement");
    const auto area_extent_doc = document::createFromString(
        "<style>body{margin:0}.grid{display:grid;width:70px;grid-template-columns:30px;grid-template-rows:10px;"
        "grid-auto-columns:40px 50px;grid-auto-rows:20px;grid-template-areas:'head head' 'main side'}"
        "#extent-side{grid-area:side}#extent-last{grid-column:-2 / -1;grid-row:2}</style>"
        "<div class='grid'><div id='extent-side'></div><div id='extent-last'></div></div>",
        &container);
    area_extent_doc->render(800);
    const auto extent_side = area_extent_doc->root()->select_one("#extent-side");
    const auto extent_last = area_extent_doc->root()->select_one("#extent-last");
    ok &=
        check(extent_side && extent_side->get_placement().x == 30_px && extent_side->get_placement().y == 10_px &&
                  extent_side->get_placement().width == 40_px && extent_side->get_placement().height == 20_px &&
                  extent_last && extent_last->get_placement().x == 30_px && extent_last->get_placement().width == 40_px,
              "area dimensions should extend the explicit grid and use implicit track patterns");
    const auto empty_area_doc = document::createFromString(
        "<style>body{margin:0}.grid{display:grid;width:80px;grid:'. .' 10px '. .' 20px}</style>"
        "<div class='grid'><div></div><div></div><div id='empty-area-third'></div></div>",
        &container);
    empty_area_doc->render(800);
    const auto empty_area_third = empty_area_doc->root()->select_one("#empty-area-third");
    ok &= check(empty_area_third && empty_area_third->get_placement().x == 0_px &&
                    empty_area_third->get_placement().y == 10_px && empty_area_third->get_placement().width == 40_px &&
                    empty_area_third->get_placement().height == 20_px,
                "empty area cells should still define the explicit grid");
    const auto shorthand_doc = document::createFromString(
        "<style>body{margin:0}.grid{display:grid;width:90px;grid:auto-flow 20px / 30px 60px}"
        ".columns{grid:10px 20px / auto-flow 25px}</style>"
        "<div class='grid'><div></div><div></div><div id='grid-row-flow'></div></div>"
        "<div class='grid columns'><div></div><div></div><div id='grid-column-flow'></div></div>",
        &container);
    shorthand_doc->render(800);
    const auto shorthand_row    = shorthand_doc->root()->select_one("#grid-row-flow");
    const auto shorthand_column = shorthand_doc->root()->select_one("#grid-column-flow");
    ok &= check(shorthand_row && shorthand_row->get_placement().x == 0_px &&
                    shorthand_row->get_placement().y == 20_px && shorthand_row->get_placement().width == 30_px,
                "grid row-flow shorthand should drive rendered placement");
    ok &= check(shorthand_column && shorthand_column->get_placement().x == 25_px &&
                    shorthand_column->get_placement().y == 40_px && shorthand_column->get_placement().width == 25_px,
                "grid column-flow shorthand should drive rendered placement");
    const auto fit_doc = document::createFromString(
        "<style>body{margin:0}.grid{display:grid;width:300px;grid-template-columns:fit-content(50px) 1fr}"
        ".small{grid-template-columns:fit-content(20px) 1fr}.large{grid-template-columns:fit-content(90px) 1fr}"
        ".percent{grid-template-columns:fit-content(20%) 1fr}"
        ".inline{display:inline-grid;grid-template-columns:fit-content(50px)}</style>"
        "<div class='grid'><div>four four</div><div id='fit-capped'></div></div>"
        "<div class='grid small'><div>four four</div><div id='fit-minimum'></div></div>"
        "<div class='grid large'><div>four four</div><div id='fit-natural'></div></div>"
        "<div class='grid percent'><div>four four</div><div id='fit-percent'></div></div>"
        "<div class='inline' id='fit-inline'><div>four four</div></div>",
        &container);
    fit_doc->render(800);
    const auto fit_capped  = fit_doc->root()->select_one("#fit-capped");
    const auto fit_minimum = fit_doc->root()->select_one("#fit-minimum");
    const auto fit_natural = fit_doc->root()->select_one("#fit-natural");
    const auto fit_percent = fit_doc->root()->select_one("#fit-percent");
    const auto fit_inline  = fit_doc->root()->select_one("#fit-inline");
    ok &= check(fit_capped && fit_capped->get_placement().x == 50_px && fit_minimum &&
                    fit_minimum->get_placement().x == 32_px && fit_natural && fit_natural->get_placement().x == 72_px &&
                    fit_percent && fit_percent->get_placement().x == 60_px && fit_inline &&
                    fit_inline->get_placement().width == 50_px,
                "fit-content should cap intrinsic growth without shrinking below the automatic minimum");
    const auto fit_span_doc = document::createFromString(
        "<style>body{margin:0}.grid{display:grid;width:300px;justify-content:start;"
        "grid-template-columns:fit-content(20px) auto}.span{grid-column:span 2}</style>"
        "<div class='grid'><div class='span'>four four</div><div></div><div id='fit-span-rest'></div></div>",
        &container);
    fit_span_doc->render(800);
    const auto fit_span_rest      = fit_span_doc->root()->select_one("#fit-span-rest");
    ok                           &= check(fit_span_rest && fit_span_rest->get_placement().x == 20_px &&
                                              fit_span_rest->get_placement().width == 52_px,
                                          "fit-content should redistribute a spanning item's growth past the limit");
    const auto pattern_value_doc  = document::createFromString(
        "<div style='font-size:20px;grid-auto-columns:2em fit-content(3em)'>"
        "<div id='inherited-pattern' style='font-size:10px;grid-auto-columns:inherit'></div></div>"
        "<div id='variable-pattern' style='font-size:10px;--sizes:1em fit-content(2em);"
        "grid-auto-columns:var(--sizes)'></div>",
        &container);
    const auto inherited_pattern = pattern_value_doc->root()->select_one("#inherited-pattern");
    const auto variable_pattern  = pattern_value_doc->root()->select_one("#variable-pattern");
    if(inherited_pattern && variable_pattern)
    {
        const auto& inherited  = inherited_pattern->css().get_grid_auto_column_pattern();
        const auto& variable   = variable_pattern->css().get_grid_auto_column_pattern();
        ok                    &= check(inherited.size() == 2 && variable.size() == 2 &&
                                           std::abs(inherited[0].max.length.val() - 40) < 0.001f &&
                                           std::abs(inherited[1].max.length.val() - 60) < 0.001f &&
                                           std::abs(variable[0].max.length.val() - 10) < 0.001f &&
                                           std::abs(variable[1].max.length.val() - 20) < 0.001f,
                                       "implicit track patterns should resolve inherited and variable units");
    } else
    {
        ok &= check(false, "implicit track pattern test elements should exist");
    }
    const auto pattern_doc = document::createFromString(
        "<style>body{margin:0}.grid{display:grid;width:200px;grid-template-columns:30px;grid-template-rows:30px;"
        "grid-auto-columns:10px 20px 40px;grid-auto-rows:10px 20px 40px}"
        "#p0{grid-column:-4;grid-row:-4}#p1{grid-column:-3;grid-row:-3}"
        "#p2{grid-column:1;grid-row:1}#p3{grid-column:2;grid-row:2}"
        "#p4{grid-column:3;grid-row:3}#p5{grid-column:4;grid-row:4}</style>"
        "<div class='grid'><div id='p0'></div><div id='p1'></div><div id='p2'></div>"
        "<div id='p3'></div><div id='p4'></div><div id='p5'></div></div>",
        &container);
    pattern_doc->render(800);
    const char* pattern_ids[]       = {"#p0", "#p1", "#p2", "#p3", "#p4", "#p5"};
    const int   pattern_positions[] = {0, 20, 60, 90, 100, 120};
    const int   pattern_sizes[]     = {20, 40, 30, 10, 20, 40};
    for(size_t index = 0; index < 6; ++index)
    {
        const auto item  = pattern_doc->root()->select_one(pattern_ids[index]);
        ok              &= check(item && item->get_placement().x == pixel_t(pattern_positions[index]) &&
                                     item->get_placement().y == pixel_t(pattern_positions[index]) &&
                                     item->get_placement().width == pixel_t(pattern_sizes[index]) &&
                                     item->get_placement().height == pixel_t(pattern_sizes[index]),
                                 std::string("implicit track pattern geometry: ") + pattern_ids[index]);
    }
    const auto empty_grid_doc = document::createFromString(
        "<style>body{margin:0}.grid{display:grid;width:200px;grid-auto-flow:column;"
        "grid-auto-columns:10px 20px 40px;grid-auto-rows:10px}</style>"
        "<div class='grid'><div></div><div></div><div id='empty-explicit-third'></div></div>",
        &container);
    empty_grid_doc->render(800);
    const auto empty_explicit_third = empty_grid_doc->root()->select_one("#empty-explicit-third");
    ok &= check(empty_explicit_third && empty_explicit_third->get_placement().x == 30_px &&
                    empty_explicit_third->get_placement().width == 40_px,
                "implicit track patterns should begin at the first track when the explicit grid is empty");
    const auto dense_doc = document::createFromString(
        "<style>body{margin:0}.grid{display:grid;width:30px;grid-template-columns:repeat(3,10px);"
        "grid-auto-rows:10px;grid-auto-flow:dense}.wide{grid-column:span 2}</style>"
        "<div class='grid'><div class='wide'></div><div class='wide'></div><div id='dense-last'></div></div>",
        &container);
    dense_doc->render(800);
    const auto dense_last = dense_doc->root()->select_one("#dense-last");
    ok &= check(dense_last && dense_last->get_placement().x == 20_px && dense_last->get_placement().y == 0_px,
                "dense grid should render later items in earlier gaps");
    const auto more_doc = document::createFromString(
        "<style>body{margin:0}.grid{display:grid;width:220px;grid-template-columns:repeat(2, 1fr);"
        "grid-auto-rows:30px;gap:20px}.spanning{grid-column:span 2}.positioned{position:absolute}"
        ".inner{display:grid;grid-template-columns:25px 1fr}.inner div{height:10px}</style>"
        "<div class='grid'><div id='span' class='spanning'></div><div class='positioned'></div>"
        "<div id='nested' class='inner'><div id='nested-one'></div><div id='nested-two'></div></div>"
        "<div id='last'></div></div>",
        &container);
    more_doc->render(800);
    const auto span       = more_doc->root()->select_one("#span");
    const auto nested     = more_doc->root()->select_one("#nested");
    const auto nested_one = more_doc->root()->select_one("#nested-one");
    const auto nested_two = more_doc->root()->select_one("#nested-two");
    const auto last       = more_doc->root()->select_one("#last");
    ok &= check(span && nested && nested_one && nested_two && last, "nested grid test elements should exist");
    if(span && nested && nested_one && nested_two && last)
    {
        const auto spanning_box = span->get_placement();
        const auto nested_box   = nested->get_placement();
        const auto second_box   = nested_two->get_placement();
        const auto last_box     = last->get_placement();
        ok &= check(spanning_box.width == 220_px && spanning_box.height == 30_px && nested_box.x == 0_px &&
                        nested_box.y == 50_px && nested_box.width == 100_px && second_box.x == 25_px &&
                        second_box.width == 75_px && last_box.x == 120_px && last_box.y == 50_px,
                    "spans, positioned children, nested grids and item stretch should preserve geometry");
    }
    const auto minmax_doc = document::createFromString(
        "<style>body{margin:0}.grid{display:grid;width:300px;grid-template-columns:minmax(10px,100px) 1fr}"
        "</style><div class='grid'><div id='minmax-a'></div><div id='minmax-b'></div></div>",
        &container);
    minmax_doc->render(800);
    const auto minmax_a  = minmax_doc->root()->select_one("#minmax-a");
    const auto minmax_b  = minmax_doc->root()->select_one("#minmax-b");
    ok                  &= check(minmax_a && minmax_b && minmax_a->get_placement().width == 100_px &&
                                     minmax_b->get_placement().x == 100_px && minmax_b->get_placement().width == 200_px,
                                 "fixed minmax tracks should grow before fractional tracks");
    const auto inline_doc = document::createFromString(
        "<style>body{margin:0}.grid{display:inline-grid;grid-template-columns:40px 140px;gap:10px}"
        "</style><span class='grid' id='inline'><span id='inline-a'></span><span id='inline-b'></span></span>",
        &container);
    inline_doc->render(800);
    const auto inline_grid = inline_doc->root()->select_one("#inline");
    const auto inline_b    = inline_doc->root()->select_one("#inline-b");
    ok                   &= check(inline_grid && inline_b && inline_grid->get_placement().width == 190_px &&
                                      inline_b->get_placement().x == 50_px && inline_b->get_placement().width == 140_px,
                                  "inline-grid should use the intrinsic width of its explicit tracks");
    const auto align_doc  = document::createFromString(
        "<style>body{margin:0}.grid{display:grid;width:200px;height:100px;grid-template-columns:200px;"
        "grid-template-rows:100px;justify-items:center;align-items:end}.item{width:40px;height:20px}</style>"
        "<div class='grid'><div class='item' id='aligned'></div></div>",
        &container);
    align_doc->render(800);
    const auto aligned  = align_doc->root()->select_one("#aligned");
    ok                 &= check(aligned && aligned->get_placement().x == 80_px && aligned->get_placement().y == 80_px &&
                                    aligned->get_placement().width == 40_px && aligned->get_placement().height == 20_px,
                                "grid item alignment should position fixed-size items within their areas");
    const auto content_doc = document::createFromString(
        "<style>body{margin:0}.grid{display:grid;width:300px;grid-template-columns:auto 1fr;"
        "grid-template-rows:minmax(10px,100px)}</style>"
        "<div class='grid'><div id='content'>four four</div><div id='remaining'></div></div>",
        &container);
    content_doc->render(800);
    const auto content   = content_doc->root()->select_one("#content");
    const auto remaining = content_doc->root()->select_one("#remaining");
    ok &= check(content && remaining && content->get_placement().width == 72_px &&
                    remaining->get_placement().x == 72_px && remaining->get_placement().width == 228_px &&
                    remaining->get_placement().height == 100_px,
                "auto tracks should use max-content and indefinite minmax rows should reach their maximum");
    {
        const auto fr_rows_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;width:300px;grid-template-columns:repeat(3,1fr);"
            "column-gap:10px;row-gap:10px;grid-template-rows:min-content minmax(0,1fr)}"
            ".top{grid-column:1/span 2;height:50px}.side{grid-column:3;grid-row:1/span 2;height:200px}"
            ".second{grid-column:1/span 2;height:120px}#after{height:20px}</style>"
            "<div class='grid' id='grid'><div class='top' id='top'></div><div class='side' id='side'></div>"
            "<div class='second' id='second'></div></div><div id='after'></div>",
            &container);
        fr_rows_doc->render(800);
        const auto fr_grid    = fr_rows_doc->root()->select_one("#grid");
        const auto fr_side    = fr_rows_doc->root()->select_one("#side");
        const auto fr_second  = fr_rows_doc->root()->select_one("#second");
        const auto fr_after   = fr_rows_doc->root()->select_one("#after");
        ok                   &= check(fr_grid && fr_side && fr_second && fr_after &&
                                          fr_grid->get_placement().height == 200_px &&
                                          fr_second->get_placement().y == 60_px &&
                                          fr_second->get_placement().height == 120_px &&
                                          fr_after->get_placement().y == 200_px,
                                      "auto-height grids should size a minmax(0, 1fr) row from spanning and row items");
    }
    {
        const auto half_fr_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;width:100px;grid-template-columns:100px;"
            "grid-template-rows:minmax(0,0.5fr)}.item{height:100px}#after{height:10px}</style>"
            "<div class='grid' id='grid'><div class='item' id='item'></div></div><div id='after'></div>",
            &container);
        half_fr_doc->render(800);
        const auto half_grid  = half_fr_doc->root()->select_one("#grid");
        const auto half_item  = half_fr_doc->root()->select_one("#item");
        const auto half_after = half_fr_doc->root()->select_one("#after");
        ok                   &= check(half_grid && half_item && half_after &&
                                          half_grid->get_placement().height == 50_px &&
                                          half_after->get_placement().y == 50_px,
                                      "an auto-height grid should resolve a fractional row with a flex factor below one");
    }
    const auto distribution_doc = document::createFromString(
        "<style>body{margin:0}.grid{display:grid;width:300px;height:120px;grid-template-columns:50px 50px;"
        "grid-template-rows:20px;justify-content:space-between;align-content:center}</style>"
        "<div class='grid'><div id='dist-a'></div><div id='dist-b'></div></div>",
        &container);
    distribution_doc->render(800);
    const auto dist_a = distribution_doc->root()->select_one("#dist-a");
    const auto dist_b = distribution_doc->root()->select_one("#dist-b");
    ok &= check(dist_a && dist_b && dist_a->get_placement().x == 0_px && dist_a->get_placement().y == 50_px &&
                    dist_b->get_placement().x == 250_px && dist_b->get_placement().y == 50_px,
                "grid content alignment should distribute columns and center rows");
    const auto margin_doc = document::createFromString(
        "<style>body{margin:0}.grid{display:grid;width:200px;height:100px;grid-template-columns:200px;"
        "grid-template-rows:100px;justify-items:center;align-items:center}.item{width:40px;height:20px;"
        "margin-left:auto;margin-top:auto}</style><div class='grid'><div class='item' id='margin'></div></div>",
        &container);
    margin_doc->render(800);
    const auto margin_item = margin_doc->root()->select_one("#margin");
    ok &= check(margin_item && margin_item->get_placement().x == 160_px && margin_item->get_placement().y == 80_px,
                "grid item auto margins should take precedence over alignment");
    const auto percent_gap_doc = document::createFromString(
        "<style>body{margin:0}.grid{display:grid;grid-template-rows:40px 40px;row-gap:10%}</style>"
        "<div class='grid' id='gap-grid'><div></div><div id='gap-child'></div></div>",
        &container);
    percent_gap_doc->render(800);
    const auto gap_grid  = percent_gap_doc->root()->select_one("#gap-grid");
    const auto gap_child = percent_gap_doc->root()->select_one("#gap-child");
    ok &= check(gap_grid && gap_child && gap_grid->get_placement().height == 80_px &&
                    gap_child->get_placement().y == 48_px,
                "percentage row gaps should resolve after intrinsic height without enlarging the container");
    {
        const auto row_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;width:100px;grid-template-rows:50%;"
            "align-content:center}</style>"
            "<div class='grid' id='grid'><div id='item'><div style='height:100px'></div></div></div>",
            &container);
        row_doc->render(800);
        const auto grid = row_doc->root()->select_one("#grid");
        const auto item = row_doc->root()->select_one("#item");
        ok &= check(grid && item && grid->get_placement().height == 100_px && item->get_placement().y == 25_px &&
                        item->get_placement().height == 50_px,
                    "auto-height percentage rows should resolve against the intrinsic grid height and be centered");
    }
    {
        const auto between_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;width:100px;grid-template-rows:50%;"
            "align-content:space-between}</style>"
            "<div class='grid' id='grid'><div id='a'><div style='height:40px'></div></div>"
            "<div id='b'><div style='height:20px'></div></div></div>",
            &container);
        between_doc->render(800);
        const auto grid = between_doc->root()->select_one("#grid");
        const auto a    = between_doc->root()->select_one("#a");
        const auto b    = between_doc->root()->select_one("#b");
        ok &= check(grid && a && b && grid->get_placement().height == 60_px && a->get_placement().height == 30_px &&
                        b->get_placement().y == 40_px && b->get_placement().height == 20_px,
                    "content alignment should distribute the free space left after resolving percentage rows");
    }
    {
        const auto max_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;width:100px;grid-template-rows:50%;max-height:60px}"
            "</style><div class='grid' id='grid'><div id='item'><div style='height:100px'></div></div></div>",
            &container);
        max_doc->render(800);
        const auto grid = max_doc->root()->select_one("#grid");
        const auto item = max_doc->root()->select_one("#item");
        ok &= check(grid && item && grid->get_placement().height == 60_px && item->get_placement().height == 30_px,
                    "percentage rows should resolve against the max-height-clamped grid height");
    }
    {
        const auto min_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;width:100px;grid-template-rows:50%;min-height:300px}"
            "</style><div class='grid' id='grid'><div id='item'><div style='height:200px'></div></div></div>",
            &container);
        min_doc->render(800);
        const auto grid = min_doc->root()->select_one("#grid");
        const auto item = min_doc->root()->select_one("#item");
        ok &= check(grid && item && grid->get_placement().height == 300_px && item->get_placement().height == 150_px,
                    "percentage rows should resolve against the min-height-clamped grid height");
    }
    {
        const auto mixed_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;width:100px;grid-template-rows:50% 1fr}</style>"
            "<div class='grid' id='grid'><div id='a'><div style='height:100px'></div></div>"
            "<div id='b'><div style='height:10px'></div></div></div>",
            &container);
        mixed_doc->render(800);
        const auto grid = mixed_doc->root()->select_one("#grid");
        const auto a    = mixed_doc->root()->select_one("#a");
        const auto b    = mixed_doc->root()->select_one("#b");
        ok &= check(grid && a && b && a->get_placement().height == 55_px && b->get_placement().y == 55_px &&
                        b->get_placement().height == 55_px,
                    "fractional rows should be laid out with percentage rows in the second pass");
    }
    {
        const auto gap_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;width:100px;grid-template-rows:50% auto;row-gap:10%;"
            "align-content:start}</style>"
            "<div class='grid' id='grid'><div id='a'><div style='height:100px'></div></div>"
            "<div id='b'><div style='height:10px'></div></div></div>",
            &container);
        gap_doc->render(800);
        const auto grid = gap_doc->root()->select_one("#grid");
        const auto a    = gap_doc->root()->select_one("#a");
        const auto b    = gap_doc->root()->select_one("#b");
        ok &= check(grid && a && b && grid->get_placement().height == 110_px && a->get_placement().height == 55_px &&
                        b->get_placement().y == 66_px && b->get_placement().height == 10_px,
                    "percentage row gaps should resolve against the used height before the second pass");
        const auto clamped_gap_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;width:100px;grid-template-rows:50% auto;row-gap:10%;"
            "min-height:300px;align-content:start}</style>"
            "<div class='grid' id='grid'><div id='a'><div style='height:100px'></div></div>"
            "<div id='b'><div style='height:10px'></div></div></div>",
            &container);
        clamped_gap_doc->render(800);
        const auto clamped_grid = clamped_gap_doc->root()->select_one("#grid");
        const auto clamped_a    = clamped_gap_doc->root()->select_one("#a");
        const auto clamped_b    = clamped_gap_doc->root()->select_one("#b");
        ok &= check(clamped_grid && clamped_a && clamped_b && clamped_a->get_placement().height == 150_px &&
                        clamped_b->get_placement().y == 180_px && clamped_b->get_placement().height == 10_px,
                    "percentage row gaps should resolve against the clamped used height");
    }
    const auto resize_doc = document::createFromString(
        "<style>body{margin:0}.grid{display:grid;grid-template-columns:1fr 2fr;column-gap:20px}</style>"
        "<div class='grid'><div id='resize-a'></div><div id='resize-b'></div></div>",
        &container);
    const auto resize_a = resize_doc->root()->select_one("#resize-a");
    const auto resize_b = resize_doc->root()->select_one("#resize-b");
    resize_doc->render(320);
    ok &= check(resize_a && resize_b && resize_a->get_placement().width == 100_px &&
                    resize_b->get_placement().x == 120_px && resize_b->get_placement().width == 200_px,
                "grid should size fractional columns at a narrow width");
    resize_doc->render(620);
    ok &= check(resize_a && resize_b && resize_a->get_placement().width == 200_px &&
                    resize_b->get_placement().x == 220_px && resize_b->get_placement().width == 400_px,
                "grid should recalculate fractional columns after a resize");
    const auto intrinsic_doc = document::createFromString(
        "<style>body{margin:0}.grid{display:grid;width:300px;grid-template-columns:max-content 1fr}</style>"
        "<div class='grid'><div id='max-content'>four four</div><div id='max-rest'></div></div>",
        &container);
    intrinsic_doc->render(800);
    const auto max_content   = intrinsic_doc->root()->select_one("#max-content");
    const auto max_rest      = intrinsic_doc->root()->select_one("#max-rest");
    ok                      &= check(max_content && max_rest && max_content->get_placement().width == 72_px &&
                                         max_rest->get_placement().x == 72_px,
                                     "max-content tracks should use unwrapped content width");
    const auto overflow_doc  = document::createFromString(
        "<style>body{margin:0}.grid{display:grid;width:50px;grid-template-columns:max-content 1fr}</style>"
        "<div class='grid'><div id='overflow-content'>four four</div><div id='overflow-rest'></div></div>",
        &container);
    overflow_doc->render(800);
    const auto overflow_content = overflow_doc->root()->select_one("#overflow-content");
    const auto overflow_rest    = overflow_doc->root()->select_one("#overflow-rest");
    ok &= check(overflow_content && overflow_rest && overflow_content->get_placement().width == 72_px &&
                    overflow_rest->get_placement().x == 72_px,
                "max-content tracks should not shrink below their unwrapped content when overflowing");
    const auto intrinsic_inline_doc = document::createFromString(
        "<style>body{margin:0}.grid{display:inline-grid;grid-template-columns:1fr 2fr}.grid div{width:50px}</style>"
        "<div class='grid' id='intrinsic-inline'><div></div><div></div></div>",
        &container);
    intrinsic_inline_doc->render(800);
    const auto intrinsic_inline  = intrinsic_inline_doc->root()->select_one("#intrinsic-inline");
    ok                          &= check(intrinsic_inline && intrinsic_inline->get_placement().width == 150_px,
                                         "inline-grid fractional tracks should use their intrinsic flex fraction");
    const auto min_inline_doc    = document::createFromString(
        "<style>body{margin:0}.grid{display:inline-grid;grid-template-columns:min-content}</style>"
        "<div class='grid' id='min-inline'><div>four four</div></div>",
        &container);
    min_inline_doc->render(800);
    const auto min_inline    = min_inline_doc->root()->select_one("#min-inline");
    ok                      &= check(min_inline && min_inline->get_placement().width == 32_px,
                                     "inline-grid min-content tracks should use the longest unbreakable segment");
    const auto zero_minimum_doc  = document::createFromString(
        "<style>body{margin:0}.ul{display:inline-block}.btn-content{justify-content:center;flex:1 0 auto;"
        "grid-template-columns:min-content minmax(0,auto);align-content:center;align-items:center;display:grid}"
        "</style><div class='ul' id='zero-wrapper'><div id='zero-background' style='background-color:chocolate'>"
        "<div class='btn-content' id='zero-grid'>1.<span id='zero-text'>One</span></div></div></div>",
        &container);
    zero_minimum_doc->render(800);
    const auto zero_wrapper    = zero_minimum_doc->root()->select_one("#zero-wrapper");
    const auto zero_background = zero_minimum_doc->root()->select_one("#zero-background");
    const auto zero_grid       = zero_minimum_doc->root()->select_one("#zero-grid");
    const auto zero_text       = zero_minimum_doc->root()->select_one("#zero-text");
    ok &= check(zero_wrapper && zero_background && zero_grid && zero_text &&
                    zero_wrapper->get_placement().width == 40_px && zero_background->get_placement().width == 40_px &&
                    zero_grid->get_placement().width == 40_px && zero_text->get_placement().x == 16_px &&
                    zero_text->get_placement().width == 24_px &&
                    zero_text->get_placement().right() <= zero_background->get_placement().right(),
                "a shrink-to-fit ancestor should enclose text in a minmax(0,auto) grid track");
    for(const auto* maximum : {"auto", "min-content", "max-content"})
    {
        struct intrinsic_case
        {
            const char* width;
            pixel_t     expected;
        };
        const intrinsic_case cases[] = {
            {"max-content", std::string(maximum) == "min-content" ? 48_px : 88_px},
            {"min-content", 16_px                                                },
            {"30px",        30_px                                                }
        };
        for(const auto& test : cases)
        {
            const auto doc = document::createFromString(
                "<style>body{margin:0}.wrapper{display:inline-block;width:" + std::string(test.width) +
                    "}.grid{display:grid;justify-content:center;grid-template-columns:min-content minmax(0," + maximum +
                    ")}</style><div class='wrapper' id='wrapper'><div class='grid' id='grid'>"
                    "1.<span id='text'>four four</span></div></div>",
                &container);
            doc->render(800);
            const auto wrapper = doc->root()->select_one("#wrapper");
            const auto grid    = doc->root()->select_one("#grid");
            const auto text    = doc->root()->select_one("#text");
            ok &= check(wrapper && grid && text && wrapper->get_placement().width == test.expected &&
                            grid->get_placement().width == test.expected && text->get_placement().x == 16_px &&
                            text->get_placement().width == test.expected - 16_px,
                        "fixed-zero minimum with " + std::string(maximum) + " maximum at " + test.width +
                            " width should respect intrinsic growth and constrained shrinking");
        }
    }
    const auto spanning_doc  = document::createFromString(
        "<style>body{margin:0}.grid{display:grid;width:120px;"
        "grid-template-columns:minmax(auto,50px) minmax(auto,200px)}.span{grid-column:span 2;width:200px}</style>"
        "<div class='grid'><div class='span'></div><div id='bounded-a'></div><div id='bounded-b'></div></div>",
        &container);
    spanning_doc->render(800);
    const auto bounded_a = spanning_doc->root()->select_one("#bounded-a");
    const auto bounded_b = spanning_doc->root()->select_one("#bounded-b");
    ok &= check(bounded_a && bounded_b && bounded_a->get_placement().width == 50_px &&
                    bounded_b->get_placement().x == 50_px && bounded_b->get_placement().width == 150_px,
                "spanning contributions should redistribute after an auto track reaches its limit");
    const auto flex_doc =
        document::createFromString("<style>body{margin:0}.flex{display:flex;flex-wrap:wrap;width:100px;height:100px;"
                                   "align-content:space-evenly}.flex div{width:100px;height:10px}</style>"
                                   "<div class='flex'><div id='flex-a'></div><div id='flex-b'></div></div>",
                                   &container);
    flex_doc->render(800);
    const auto flex_a  = flex_doc->root()->select_one("#flex-a");
    const auto flex_b  = flex_doc->root()->select_one("#flex-b");
    ok                &= check(flex_a && flex_b && std::abs(flex_a->get_placement().y.value() - 26.6667f) < 0.01f &&
                                   std::abs(flex_b->get_placement().y.value() - 63.3333f) < 0.01f,
                               "shared space-evenly parsing should preserve flex content alignment");

    const auto contents_doc = document::createFromString(
        "<style>body{margin:0}#grid{display:grid;width:100px;grid-template-columns:50px 50px;"
        "grid-auto-rows:20px}.item{height:20px}</style>"
        "<div id='grid'><div id='wrapper' style='display:contents'><div class='item' id='first'></div></div>"
        "<div class='item' id='after'></div><div id='hidden' style='display:none'></div></div>"
        "<div id='scroller' style='height:20px;overflow:auto'><div style='height:100px'></div></div>",
        &container);
    contents_doc->render(800);
    const auto wrapper   = contents_doc->root()->select_one("#wrapper");
    const auto after     = contents_doc->root()->select_one("#after");
    const auto hidden    = contents_doc->root()->select_one("#hidden");
    const auto scroller  = contents_doc->root()->select_one("#scroller");
    ok                  &= check(wrapper && after && hidden && scroller && !wrapper->get_render_item() &&
                                     after->get_placement().x == 50_px,
                                 "a contents wrapper should have no box and its child should participate in the grid");
    if(wrapper && after && hidden && scroller)
    {
        ok &= check(scroller->v_scroll(15_px) == 15_px, "the overflow box should be scrollable");
        contents_doc->append_children_from_string(*wrapper, "<div class='item' id='inserted'></div>", false);
        contents_doc->render(800);
        const auto inserted = contents_doc->root()->select_one("#inserted");
        ok &= check(inserted && inserted->get_placement().x == 50_px && after->get_placement().x == 0_px &&
                        after->get_placement().y == 20_px,
                    "appending to a contents wrapper should preserve grid item order");
        ok &= check(scroller->v_scroll(-100_px) == -15_px,
                    "rebuilding the render tree should preserve unrelated scroll positions");

        contents_doc->append_children_from_string(*wrapper, "<div class='item' id='replacement'></div>", true);
        contents_doc->render(800);
        const auto replacement = contents_doc->root()->select_one("#replacement");
        ok &= check(replacement && replacement->get_render_item() && !contents_doc->root()->select_one("#first") &&
                        after->get_placement().x == 50_px && after->get_placement().y == 0_px,
                    "replacing the children of a contents wrapper should rebuild its grid items");

        contents_doc->append_children_from_string(*hidden, "<div class='item' id='hidden-child'></div>", true);
        contents_doc->render(800);
        const auto hidden_child = contents_doc->root()->select_one("#hidden-child");
        ok &= check(hidden_child && !hidden_child->get_render_item() && after->get_placement().x == 50_px,
                    "updating a boxless hidden subtree should not introduce render items");

        ok &= check(scroller->v_scroll(75_px) == 75_px, "the overflow box should scroll before replacing its content");
        contents_doc->append_children_from_string(*scroller, "<div style='height:30px'></div>", true);
        contents_doc->render(800);
        ok &= check(scroller->v_scroll(-100_px) == -10_px,
                    "preserved scroll positions should be clamped to the rebuilt content size");
    }

    const auto hover_doc = document::createFromString(
        "<style>body{margin:0}#grid{display:grid;width:100px;grid-template-columns:50px 50px;"
        "grid-auto-rows:20px}#wrapper{height:20px}#wrapper:hover{display:contents}.item{height:20px}</style>"
        "<div id='grid'><div id='wrapper'><div class='item' id='first'></div><div class='item' id='second'></div>"
        "</div><div class='item' id='after'></div></div>",
        &container);
    hover_doc->render(800);
    const auto hover_wrapper = hover_doc->root()->select_one("#wrapper");
    const auto hover_second  = hover_doc->root()->select_one("#second");
    const auto hover_after   = hover_doc->root()->select_one("#after");
    int        redraws       = 0;
    const auto redraw        = [&](const position&) { ++redraws; };
    if(hover_wrapper && hover_second && hover_after)
    {
        const bool changed = hover_doc->on_mouse_over(10, 10, 10, 10, redraw);
        ok &= check(changed && redraws > 0 && !hover_wrapper->get_render_item() &&
                        hover_second->get_placement().x == 50_px && hover_after->get_placement().y == 20_px,
                    "hovering should rebuild and lay out a wrapper changed to display:contents");
        hover_doc->on_mouse_leave(redraw);
        ok &= check(hover_wrapper->get_render_item() && hover_after->get_placement().x == 50_px &&
                        hover_after->get_placement().y == 0_px,
                    "leaving hover should restore the wrapper box and grid layout");
    } else
    {
        ok &= check(false, "hover display-contents test elements should exist");
    }

    const auto ancestor_hover_doc = document::createFromString(
        "<style>body{margin:0}#outer{width:50px}#outer:hover{color:red}"
        "#nested{padding:5px}#outer:hover #nested{display:contents}#child{width:20px;height:20px}</style>"
        "<div id='outer'><div id='nested'><div id='child'></div></div></div>",
        &container);
    ancestor_hover_doc->render(800);
    const auto ancestor_nested  = ancestor_hover_doc->root()->select_one("#nested");
    const auto ancestor_child   = ancestor_hover_doc->root()->select_one("#child");
    ok                         &= check(ancestor_nested && ancestor_child && ancestor_nested->get_render_item() &&
                                            ancestor_child->get_placement().x == 5_px,
                                        "the nested wrapper should initially generate a box");
    if(ancestor_nested && ancestor_child)
    {
        ancestor_hover_doc->on_mouse_over(10, 10, 10, 10, redraw);
        ok &= check(!ancestor_nested->get_render_item() && ancestor_child->get_placement().x == 0_px,
                    "an ancestor hover should rebuild a descendant changed to display:contents");
        ancestor_hover_doc->on_mouse_leave(redraw);
        ok &= check(ancestor_nested->get_render_item() && ancestor_child->get_placement().x == 5_px,
                    "leaving an ancestor hover should restore the descendant's box");
    }

    class resizable_container : public grid_test_container
    {
      public:
        int  width = 800;
        void get_media_features(media_features& media) const override
        {
            grid_test_container::get_media_features(media);
            media.width = width;
        }
    } resizable;
    const auto media_doc = document::createFromString(
        "<style>body{margin:0}.table{display:table}.cell{display:table-cell}"
        ".size{width:40px;height:20px}#wrapper{display:none}"
        "@media(max-width:500px){#wrapper{display:contents}}</style>"
        "<div class='table'><div id='wrapper'><div class='cell' id='cell'><div class='size'></div></div></div></div>",
        &resizable);
    media_doc->render(800);
    const auto media_wrapper = media_doc->root()->select_one("#wrapper");
    const auto cell          = media_doc->root()->select_one("#cell");
    ok &= check(media_wrapper && cell && !cell->get_render_item(), "initial media query should hide the table cell");
    if(media_wrapper && cell)
    {
        resizable.width    = 400;
        const bool changed = media_doc->media_changed();
        media_doc->render(400);
        ok &= check(changed && !media_wrapper->get_render_item() && cell->get_render_item() &&
                        cell->get_placement().height == 20_px,
                    "media changes should flatten contents and recreate anonymous table boxes");

        resizable.width = 800;
        media_doc->media_changed();
        media_doc->render(800);
        ok &= check(!cell->get_render_item(), "media changes should remove previously rendered hidden descendants");
    }

    class language_container : public grid_test_container
    {
      public:
        std::string language = "fr";
        void        get_language(std::string& lang, std::string&) const override
        {
            lang = language;
        }
    } localized;
    const auto language_doc = document::createFromString(
        "<style>body{margin:0}#wrapper{padding:5px}#wrapper:lang(fr){display:contents}"
        "#child{width:20px;height:20px}</style><div id='wrapper'><div id='child'></div></div>",
        &localized);
    language_doc->render(800);
    const auto language_wrapper = language_doc->root()->select_one("#wrapper");
    const auto language_child   = language_doc->root()->select_one("#child");
    const bool language_changed = language_doc->lang_changed();
    language_doc->render(800);
    ok &= check(language_changed && language_wrapper && language_child && !language_wrapper->get_render_item() &&
                    language_child->get_placement().x == 0_px,
                "language changes should rebuild elements changed to display:contents without media queries");

    class anchor_container : public grid_test_container
    {
      public:
        std::string clicked_url;
        void        on_anchor_click(const char* url, const element::ptr&) override
        {
            clicked_url = url;
        }
    } anchors;
    const auto anchor_doc =
        document::createFromString("<style>body{margin:0;font-size:16px;line-height:20px}"
                                   "a:hover{color:red}</style><a id='anchor' href='/target' style='display:contents'>"
                                   "<span id='inner' style='display:contents'>link</span></a>outside",
                                   &anchors);
    anchor_doc->render(800);
    const auto anchor   = anchor_doc->root()->select_one("#anchor");
    const auto inner    = anchor_doc->root()->select_one("#inner");
    redraws             = 0;
    const bool hovered  = anchor_doc->on_mouse_over(5, 5, 5, 5, redraw);
    ok                 &= check(anchor && inner && hovered && redraws > 0 && anchor_doc->get_over_element() == inner,
                                "hovering text in nested contents elements should target its DOM parent and redraw it");
    anchor_doc->on_lbutton_down(5, 5, 5, 5, redraw);
    anchor_doc->on_lbutton_up(5, 5, 5, 5, redraw);
    ok &= check(anchors.clicked_url == "/target", "clicking text in a contents link should activate the link");
    anchors.clicked_url.clear();
    anchor_doc->on_lbutton_down(40, 5, 40, 5, redraw);
    anchor_doc->on_lbutton_up(40, 5, 40, 5, redraw);
    ok &= check(anchors.clicked_url.empty(), "text outside a contents link should not activate it");

    for(const auto* layout : {"flex", "grid"})
    {
        anchors.clicked_url.clear();
        const auto layout_doc = document::createFromString(
            std::string("<style>body{margin:0;font-size:16px;line-height:20px}#container{display:") + layout +
                "}</style><div id='container'><a href='/target' style='display:contents'>link</a></div>",
            &anchors);
        layout_doc->render(800);
        layout_doc->on_lbutton_down(5, 5, 5, 5, redraw);
        layout_doc->on_lbutton_up(5, 5, 5, 5, redraw);
        ok &=
            check(anchors.clicked_url == "/target", std::string("contents links should remain clickable in ") + layout);
    }

    const auto positioned_grid = document::createFromString(
        "<!doctype html><style>body{margin:0}#grid{display:grid;position:relative;width:200px;height:100px;"
        "grid-template-columns:80px 120px;grid-template-rows:100px}"
        ".absolute{position:absolute;grid-column:2;left:0;top:0;width:20px;height:20px}</style>"
        "<div id=grid><div id=direct class=absolute></div>"
        "<div><div><div id=nested class=absolute></div></div></div></div>",
        &container);
    const auto direct            = positioned_grid->root()->select_one("#direct");
    const auto nested_positioned = positioned_grid->root()->select_one("#nested");
    for(const int width : {800, 400, 800})
    {
        positioned_grid->render(width);
        ok &= check(direct && nested_positioned && direct->get_placement().x == 80_px &&
                        nested_positioned->get_placement().x == 80_px,
                    "positioned grid descendants retain their grid area through static wrappers and resizing");
    }
    {
        const auto rtl_grid = document::createFromString(
            "<style>body{margin:0}#grid{display:grid;position:relative;direction:rtl;width:100px;height:20px;"
            "grid-template-columns:30px 50px;grid-template-rows:20px;justify-content:start}"
            ".item{position:absolute;top:0;width:10px;height:10px}"
            "#first{grid-column:1 / 2;right:0}#second{grid-column:2 / 3;left:0}</style>"
            "<div id=grid><div id=first class=item></div><div id=second class=item></div></div>",
            &container);
        rtl_grid->render(800);
        const auto first  = rtl_grid->root()->select_one("#first");
        const auto second = rtl_grid->root()->select_one("#second");
        ok &= check(first && second && first->get_placement().x == 90_px && second->get_placement().x == 20_px,
                    "positioned RTL grid areas resolve their logical lines to physical coordinates");
    }
    {
        const auto subgrid = document::createFromString(
            "<style>body{margin:0}#parent{display:grid;direction:rtl;width:100px;"
            "grid-template-columns:auto auto;justify-content:start}"
            "#sub{display:grid;direction:ltr;grid-column:1 / 3;grid-template-columns:subgrid}"
            "#left{grid-column:1;width:50px;height:10px}#right{grid-column:2;width:20px;height:10px}</style>"
            "<div id=parent><div id=sub><div id=left></div><div id=right></div></div></div>",
            &container);
        subgrid->render(800);
        const auto left  = subgrid->root()->select_one("#left");
        const auto right = subgrid->root()->select_one("#right");
        ok &= check(left && right && left->get_placement().x == 30_px && right->get_placement().x == 80_px,
                    "opposite-direction subgrids reverse inherited track sizes and intrinsic contributions");
    }
    {
        const auto overflowing = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;width:100px;height:20px;grid-template-columns:100px}"
            ".item{width:120px;height:10px}#both{margin:auto;direction:ltr;justify-self:end}#left{margin-left:auto}"
            "#right{margin-right:auto}#ltr{margin:auto;direction:rtl}#fits{width:20px;margin:auto}</style>"
            "<div class=grid dir=rtl><div class=item id=both></div></div>"
            "<div class=grid dir=rtl><div class=item id=left></div></div>"
            "<div class=grid dir=rtl><div class=item id=right></div></div>"
            "<div class=grid dir=ltr><div class=item id=ltr></div></div>"
            "<div class=grid dir=rtl><div class=item id=fits></div></div>",
            &container);
        overflowing->render(800);
        const auto both  = overflowing->root()->select_one("#both");
        const auto left  = overflowing->root()->select_one("#left");
        const auto right = overflowing->root()->select_one("#right");
        const auto ltr   = overflowing->root()->select_one("#ltr");
        const auto fits  = overflowing->root()->select_one("#fits");
        ok &= check(both && left && right && ltr && fits && both->get_placement().x == -20_px &&
                        left->get_placement().x == -20_px && right->get_placement().x == -20_px &&
                        ltr->get_placement().x == 0_px && fits->get_placement().x == 40_px,
                    "overflowing grid items with auto margins align to the container's inline start");
    }
    {
        const auto min_height_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;width:200px;min-height:32px;"
            "grid-template-rows:repeat(2,auto);gap:4px}.a{height:24px}.b{height:16px;overflow:hidden}"
            "</style><div class='grid' id='grid'><div class='a' id='row-a'></div>"
            "<div class='b' id='row-b'></div></div>",
            &container);
        min_height_doc->render(800);
        const auto grid  = min_height_doc->root()->select_one("#grid");
        const auto row_a = min_height_doc->root()->select_one("#row-a");
        const auto row_b = min_height_doc->root()->select_one("#row-b");
        ok &= check(grid && row_a && row_b && grid->get_placement().height == 44_px &&
                        row_b->get_placement().y == 28_px && row_b->get_placement().height == 16_px,
                    "a min-height grid should not collapse the row of a scrollable item below its content height");
        const auto stretched_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;width:200px;min-height:60px;"
            "grid-template-rows:repeat(2,auto);gap:4px}.a{height:24px}.b{height:16px;overflow:hidden}"
            "</style><div class='grid' id='grid'><div class='a' id='row-a'></div>"
            "<div class='b' id='row-b'></div></div>",
            &container);
        stretched_doc->render(800);
        const auto stretched_a = stretched_doc->root()->select_one("#row-a");
        const auto stretched_b = stretched_doc->root()->select_one("#row-b");
        ok &= check(stretched_a && stretched_b && stretched_b->get_placement().y == 36_px,
                    "a min-height grid should still stretch its auto rows when there is free space");
        const auto flexible_doc =
            document::createFromString("<style>body{margin:0}.grid{display:grid;width:200px;min-height:300px;"
                                       "grid-template-rows:1fr 1fr}.a,.b{height:10px}"
                                       "</style><div class='grid' id='grid'><div class='a' id='row-a'></div>"
                                       "<div class='b' id='row-b'></div></div>",
                                       &container);
        flexible_doc->render(800);
        const auto flexible_a = flexible_doc->root()->select_one("#row-a");
        const auto flexible_b = flexible_doc->root()->select_one("#row-b");
        ok &= check(flexible_a && flexible_b && flexible_b->get_placement().y == 150_px,
                    "a min-height grid should size its flexible rows against the definite min-height");
    }
    {
        struct spanning_minimum_case
        {
            const char* name;
            const char* grid_style;
            const char* item_style;
            pixel_t     grid_width;
            pixel_t     item_width;
        };
        const spanning_minimum_case cases[] = {
            {"min-content", "width:min-content;grid-template-columns:1fr 30px", "grid-column:span 2", 30_px, 30_px},
            {"definite width", "width:30px;grid-template-columns:1fr 30px", "grid-column:span 2", 30_px, 30_px},
            {"single track", "width:min-content;grid-template-columns:1fr 30px", "grid-column:span 1", 330_px, 300_px},
            {"non-flexible tracks", "width:min-content;grid-template-columns:auto 30px", "grid-column:span 2", 300_px,
             300_px},
            {"max-content", "width:max-content;grid-template-columns:1fr 30px", "grid-column:span 2", 300_px, 300_px},
            {"gap", "width:min-content;grid-template-columns:1fr 30px;gap:10px", "grid-column:span 2", 40_px, 40_px},
            {"explicit minimum", "width:min-content;grid-template-columns:1fr 30px",
             "grid-column:span 2;min-width:80px", 80_px, 80_px},
            {"explicit width", "width:min-content;grid-template-columns:1fr 30px", "grid-column:span 2;width:80px",
             80_px, 80_px},
            {"box offsets", "width:min-content;grid-template-columns:1fr 30px",
             "grid-column:span 2;padding:10px;margin:5px", 30_px, 0_px},
            {"minimum and offsets", "width:min-content;grid-template-columns:1fr 30px",
             "grid-column:span 2;min-width:80px;padding:10px;margin:5px", 110_px, 80_px},
            {"border-box minimum", "width:min-content;grid-template-columns:1fr 30px",
             "grid-column:span 2;min-width:80px;box-sizing:border-box;padding:10px;margin:5px", 90_px, 60_px},
            {"intrinsic track minimum", "width:min-content;grid-template-columns:minmax(min-content,1fr) 30px",
             "grid-column:span 2", 300_px, 300_px},
            {"intrinsic item minimum", "width:min-content;grid-template-columns:1fr 30px",
             "grid-column:span 2;min-width:min-content", 300_px, 300_px},
            {"percentage width", "width:min-content;grid-template-columns:1fr 30px",
             "grid-column:span 2;width:50%", 30_px, 15_px},
            {"percentage minimum", "width:min-content;grid-template-columns:1fr 30px",
             "grid-column:span 2;min-width:200%", 30_px, 60_px},
            {"calculated minimum", "width:min-content;grid-template-columns:1fr 30px",
             "grid-column:span 2;min-width:calc(80px + 50%)", 80_px, 120_px},
        };
        for(const auto& test : cases)
        {
            const auto doc = document::createFromString(
                std::string("<style>body{margin:0}#grid{display:grid;") + test.grid_style + "}#item{" +
                    test.item_style + "}#filler{width:300px;height:50px}</style>"
                                      "<div id='grid'><div id='item'><div id='filler'></div></div></div>",
                &container);
            doc->render(800);
            const auto grid   = doc->root()->select_one("#grid");
            const auto item   = doc->root()->select_one("#item");
            const auto filler = doc->root()->select_one("#filler");
            ok &= check(grid && item && filler && grid->get_placement().width == test.grid_width &&
                            item->get_placement().width == test.item_width && filler->get_placement().width == 300_px,
                        std::string("spanning flexible grid minimum: ") + test.name);
        }
    }
    {
        const std::string summary = "XXXX XXXX XXXX XXXX XXXX XXXX XXXX XXXX";
        const auto        fixed_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;width:300px;grid-template-columns:1fr max-content;"
            "grid-template-rows:20px 20px 20px}.source{grid-area:1/1}.date{grid-area:1/2}"
            ".summary{grid-area:2/1/4/3}</style>"
            "<div class='grid' id='grid'><div class='source' id='source'>AAAAAA</div>"
            "<div class='date' id='date'>DDDD</div><div class='summary' id='summary'>" +
                summary + "</div></div>",
            &container);
        fixed_doc->render(800);
        const auto fixed_grid    = fixed_doc->root()->select_one("#grid");
        const auto fixed_source  = fixed_doc->root()->select_one("#source");
        const auto fixed_date    = fixed_doc->root()->select_one("#date");
        const auto fixed_summary = fixed_doc->root()->select_one("#summary");
        ok &= check(fixed_grid && fixed_source && fixed_date && fixed_summary &&
                        fixed_grid->get_placement().width == 300_px &&
                        fixed_source->get_placement().width == 268_px && fixed_date->get_placement().x == 268_px &&
                        fixed_date->get_placement().width == 32_px && fixed_summary->get_placement().width == 300_px,
                    "a spanning item should not inflate a max-content column beside a flexible column");

        const auto min_content_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;width:min-content;grid-template-columns:1fr max-content;"
            "grid-template-rows:20px 20px}.source{grid-area:1/1}.date{grid-area:1/2}"
            ".summary{grid-area:2/1/3/3}</style>"
            "<div class='grid' id='grid'><div class='source' id='source'>AAAAAA</div>"
            "<div class='date' id='date'>DDDD</div><div class='summary' id='summary'>" +
                summary + "</div></div>",
            &container);
        min_content_doc->render(800);
        const auto min_grid    = min_content_doc->root()->select_one("#grid");
        const auto min_source  = min_content_doc->root()->select_one("#source");
        const auto min_date    = min_content_doc->root()->select_one("#date");
        const auto min_summary = min_content_doc->root()->select_one("#summary");
        ok &= check(min_grid && min_source && min_date && min_summary &&
                        min_grid->get_placement().width == 80_px && min_source->get_placement().width == 48_px &&
                        min_date->get_placement().x == 48_px && min_date->get_placement().width == 32_px &&
                        min_summary->get_placement().width == 80_px,
                    "min-content width should ignore a spanning item's max-content contribution");

        const auto max_content_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;width:max-content;grid-template-columns:1fr max-content;"
            "grid-template-rows:20px 20px}.source{grid-area:1/1}.date{grid-area:1/2}"
            ".summary{grid-area:2/1/3/3}</style>"
            "<div class='grid' id='grid'><div class='source' id='source'>AAAAAA</div>"
            "<div class='date' id='date'>DDDD</div><div class='summary' id='summary'>" +
                summary + "</div></div>",
            &container);
        max_content_doc->render(800);
        const auto max_grid    = max_content_doc->root()->select_one("#grid");
        const auto max_source  = max_content_doc->root()->select_one("#source");
        const auto max_date    = max_content_doc->root()->select_one("#date");
        const auto max_summary = max_content_doc->root()->select_one("#summary");
        ok &= check(max_grid && max_source && max_date && max_summary &&
                        max_grid->get_placement().width == 312_px && max_source->get_placement().width == 280_px &&
                        max_date->get_placement().x == 280_px && max_date->get_placement().width == 32_px &&
                        max_summary->get_placement().width == 312_px,
                    "max-content sizing should distribute a spanning item's width to the flexible column");

        const auto outer_doc = document::createFromString(
            "<style>body{margin:0}.outer{display:grid;width:400px;grid-template-columns:repeat(2,1fr);gap:16px;"
            "grid-auto-rows:60px}.card{display:grid;grid-template-columns:1fr max-content;"
            "grid-template-rows:20px 20px 20px;padding:4px}"
            ".source{grid-area:1/1}.date{grid-area:1/2}.summary{grid-area:2/1/4/3}</style>"
            "<div class='outer' id='outer'>"
            "<article class='card' id='a'><div class='source'>AAAAAA</div><div class='date'>DDDD</div>"
            "<div class='summary'>" + summary + "</div></article>"
            "<article class='card' id='b'><div class='source'>AAAAAA</div><div class='date'>DDDD</div>"
            "<div class='summary'>" + summary + "</div></article></div>",
            &container);
        outer_doc->render(800);
        const auto outer = outer_doc->root()->select_one("#outer");
        const auto card_a = outer_doc->root()->select_one("#a");
        const auto card_b = outer_doc->root()->select_one("#b");
        ok &= check(outer && card_a && card_b && card_a->get_placement().x == 4_px &&
                        card_a->get_placement().width == 184_px && card_b->get_placement().x == 212_px &&
                        card_b->get_placement().width == 184_px,
                    "an outer fractional grid should keep cards with spanning nested items in two columns");

        const auto inline_grid_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:inline-grid;grid-template-columns:1fr 2fr;"
            "grid-auto-rows:20px}.span{grid-column:span 2;width:90px;height:10px}</style>"
            "<div class='grid' id='grid'><div class='span' id='span'></div></div>",
            &container);
        inline_grid_doc->render(800);
        const auto inline_grid = inline_grid_doc->root()->select_one("#grid");
        const auto inline_span = inline_grid_doc->root()->select_one("#span");
        ok &= check(inline_grid && inline_span && inline_grid->get_placement().width == 90_px &&
                        inline_span->get_placement().width == 90_px,
                    "flexible tracks spanned by one item should distribute intrinsic space by flex factor");
    }
    {
        const auto static_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;border:2px solid black;padding:10px;width:100px;"
            "height:100px}.item{position:absolute;width:50px;height:50px;align-self:self-end}</style>"
            "<div class='grid'><div class='item' id='item'></div></div>",
            &container);
        static_doc->render(800);
        const auto item = static_doc->root()->select_one("#item");
        ok &= check(item && item->get_placement().x == 12_px && item->get_placement().y == 62_px &&
                        item->get_placement().width == 50_px && item->get_placement().height == 50_px,
                    "abspos grid child self-end alignment should use the grid content box for static position");
    }
    {
        const auto positioned_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;position:relative;border:2px solid black;padding:10px;"
            "width:100px;height:100px}.item{position:absolute;width:50px;height:50px;align-self:self-end}</style>"
            "<div class='grid'><div class='item' id='item'></div></div>",
            &container);
        positioned_doc->render(800);
        const auto item = positioned_doc->root()->select_one("#item");
        ok &= check(item && item->get_placement().x == 2_px && item->get_placement().y == 72_px,
                    "positioned grid abspos static position should align in the resolved grid area");
    }
    {
        const auto area_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;position:relative;width:200px;height:100px;"
            "grid-template-columns:80px 120px;grid-template-rows:40px 60px}"
            ".item{position:absolute;grid-column:2;grid-row:2;width:20px;height:20px}"
            "#end{align-self:self-end;justify-self:end}"
            "#center{align-self:center;justify-self:center}</style>"
            "<div class='grid'><div class='item' id='end'></div><div class='item' id='center'></div></div>",
            &container);
        area_doc->render(800);
        const auto end_item    = area_doc->root()->select_one("#end");
        const auto center_item = area_doc->root()->select_one("#center");
        ok &= check(end_item && center_item && end_item->get_placement().x == 180_px &&
                        end_item->get_placement().y == 80_px && center_item->get_placement().x == 130_px &&
                        center_item->get_placement().y == 60_px,
                    "abspos grid children should align within an explicit grid area");
    }
    {
        const auto fallback_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;border:1px solid black;width:100px;height:100px;"
            "align-items:self-end;justify-items:center}.item{position:absolute;width:50px;height:50px}</style>"
            "<div class='grid'><div class='item' id='item'></div></div>",
            &container);
        fallback_doc->render(800);
        const auto item = fallback_doc->root()->select_one("#item");
        ok &= check(item && item->get_placement().x == 26_px && item->get_placement().y == 51_px,
                    "abspos grid child auto alignment should fall back to justify-items and align-items");
    }
    {
        const auto justify_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;position:relative;width:100px;height:20px;"
            "grid-template-columns:100px;grid-template-rows:20px;justify-items:center}"
            ".item{position:absolute;width:20px;height:10px}</style>"
            "<div class='grid'>"
            "<div class='item' id='left' style='justify-self:left'></div>"
            "<div class='item' id='right' style='justify-self:right'></div>"
            "<div class='item' id='auto' style='justify-self:auto'></div>"
            "</div>",
            &container);
        justify_doc->render(800);
        const auto left      = justify_doc->root()->select_one("#left");
        const auto right     = justify_doc->root()->select_one("#right");
        const auto auto_item = justify_doc->root()->select_one("#auto");
        ok &= check(left && right && auto_item && left->get_placement().x == 0_px &&
                        right->get_placement().x == 80_px && auto_item->get_placement().x == 40_px,
                    "abspos grid child physical left/right should override justify-items fallback");
    }
    {
        const auto justify_items_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;position:relative;width:100px;height:20px;"
            "grid-template-columns:100px;grid-template-rows:20px}"
            ".item{position:absolute;width:20px;height:10px}</style>"
            "<div class='grid' style='justify-items:left'>"
            "<div class='item' id='fallback-left' style='justify-self:auto'></div></div>"
            "<div class='grid' style='justify-items:right'>"
            "<div class='item' id='fallback-right' style='justify-self:auto'></div></div>",
            &container);
        justify_items_doc->render(800);
        const auto fallback_left  = justify_items_doc->root()->select_one("#fallback-left");
        const auto fallback_right = justify_items_doc->root()->select_one("#fallback-right");
        ok &= check(fallback_left && fallback_right && fallback_left->get_placement().x == 0_px &&
                        fallback_right->get_placement().x == 80_px,
                    "abspos grid child auto alignment should fall back to physical justify-items sides");
    }
    {
        const auto rtl_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;width:100px;height:20px;direction:rtl}"
            ".item{position:absolute;width:20px;height:10px}</style>"
            "<div class='grid'>"
            "<div class='item' id='start' style='justify-self:start'></div>"
            "<div class='item' id='end' style='justify-self:end'></div>"
            "<div class='item' id='self-start' style='justify-self:self-start'></div>"
            "<div class='item' id='self-end' style='justify-self:self-end'></div>"
            "<div class='item' id='ltr-self-start' style='direction:ltr;justify-self:self-start'></div>"
            "<div class='item' id='ltr-self-end' style='direction:ltr;justify-self:self-end'></div>"
            "<div class='item' id='left' style='justify-self:left'></div>"
            "<div class='item' id='right' style='justify-self:right'></div>"
            "<div class='item' id='baseline' style='justify-self:baseline'></div>"
            "<div class='item' id='last-baseline' style='justify-self:last baseline'></div>"
            "</div>",
            &container);
        rtl_doc->render(800);
        const auto start          = rtl_doc->root()->select_one("#start");
        const auto end            = rtl_doc->root()->select_one("#end");
        const auto self_start     = rtl_doc->root()->select_one("#self-start");
        const auto self_end       = rtl_doc->root()->select_one("#self-end");
        const auto ltr_self_start = rtl_doc->root()->select_one("#ltr-self-start");
        const auto ltr_self_end   = rtl_doc->root()->select_one("#ltr-self-end");
        const auto left           = rtl_doc->root()->select_one("#left");
        const auto right          = rtl_doc->root()->select_one("#right");
        const auto baseline       = rtl_doc->root()->select_one("#baseline");
        const auto last_baseline  = rtl_doc->root()->select_one("#last-baseline");
        ok &= check(start && end && self_start && self_end && ltr_self_start && ltr_self_end && left && right &&
                        baseline && last_baseline && start->get_placement().x == 80_px &&
                        end->get_placement().x == 0_px && self_start->get_placement().x == 80_px &&
                        self_end->get_placement().x == 0_px && ltr_self_start->get_placement().x == 0_px &&
                        ltr_self_end->get_placement().x == 80_px && left->get_placement().x == 0_px &&
                        right->get_placement().x == 80_px && baseline->get_placement().x == 80_px &&
                        last_baseline->get_placement().x == 0_px,
                    "abspos grid child justify-self should honor direction, self-position sides and baseline");
    }
    {
        const auto inset_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;width:100px;height:100px}"
            ".item{position:absolute;width:50px;height:50px;align-self:end;justify-self:end}</style>"
            "<div class='grid'>"
            "<div class='item' id='auto'></div>"
            "<div class='item' id='pinned' style='top:0;left:0'></div>"
            "<div class='item' id='top-only' style='top:0'></div>"
            "<div class='item' id='left-only' style='left:0'></div>"
            "</div>",
            &container);
        inset_doc->render(800);
        const auto auto_item = inset_doc->root()->select_one("#auto");
        const auto pinned    = inset_doc->root()->select_one("#pinned");
        const auto top_only  = inset_doc->root()->select_one("#top-only");
        const auto left_only = inset_doc->root()->select_one("#left-only");
        ok &= check(auto_item && pinned && top_only && left_only && auto_item->get_placement().x == 50_px &&
                        auto_item->get_placement().y == 50_px && pinned->get_placement().x == 0_px &&
                        pinned->get_placement().y == 0_px && top_only->get_placement().x == 50_px &&
                        top_only->get_placement().y == 0_px && left_only->get_placement().x == 0_px &&
                        left_only->get_placement().y == 50_px,
                    "non-auto insets should disable grid static-position alignment on that axis");
    }
    {
        const auto static_area_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;width:100px;height:100px;"
            "grid-template-columns:20px 80px;grid-template-rows:20px 80px}"
            ".item{position:absolute;grid-column:1 / 2;grid-row:1 / 2;width:20px;height:20px;"
            "align-self:end;justify-self:end}</style>"
            "<div class='grid'><div class='item' id='item'></div></div>",
            &container);
        static_area_doc->render(800);
        const auto static_item = static_area_doc->root()->select_one("#item");
        ok &= check(static_item && static_item->get_placement().x == 80_px && static_item->get_placement().y == 80_px,
                    "a static grid abspos child should align in the content box, not its grid area");

        const auto positioned_area_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;position:relative;width:100px;height:100px;"
            "grid-template-columns:20px 80px;grid-template-rows:20px 80px}"
            ".item{position:absolute;grid-column:1 / 2;grid-row:1 / 2;width:20px;height:20px;"
            "align-self:end;justify-self:end}</style>"
            "<div class='grid'><div class='item' id='item'></div></div>",
            &container);
        positioned_area_doc->render(800);
        const auto positioned_item = positioned_area_doc->root()->select_one("#item");
        ok &= check(positioned_item && positioned_item->get_placement().x == 0_px &&
                        positioned_item->get_placement().y == 0_px,
                    "a positioned grid abspos child should align in its explicit grid area");
    }
    {
        const auto baseline_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;position:relative;width:200px;height:100px;"
            "grid-template-columns:80px 120px;grid-template-rows:40px 60px}"
            ".item{position:absolute;grid-column:2;grid-row:2;width:20px;height:20px}</style>"
            "<div class='grid'>"
            "<div class='item' id='last' style='align-self:last baseline'></div>"
            "<div class='item' id='first' style='align-self:baseline'></div>"
            "</div>",
            &container);
        baseline_doc->render(800);
        const auto last  = baseline_doc->root()->select_one("#last");
        const auto first = baseline_doc->root()->select_one("#first");
        ok &= check(last && first && last->get_placement().x == 80_px && last->get_placement().y == 80_px &&
                        first->get_placement().x == 80_px && first->get_placement().y == 40_px,
                    "abspos grid child block-axis last baseline should align to the grid area's end");
    }
    {
        const auto fallback_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;position:relative;width:200px;height:100px;"
            "grid-template-columns:80px 120px;grid-template-rows:40px 60px;align-items:last baseline}"
            ".item{position:absolute;grid-column:2;grid-row:2;width:20px;height:20px}</style>"
            "<div class='grid'><div class='item' id='item'></div></div>",
            &container);
        fallback_doc->render(800);
        const auto item = fallback_doc->root()->select_one("#item");
        ok &= check(item && item->get_placement().x == 80_px && item->get_placement().y == 80_px,
                    "abspos grid child auto alignment should fall back to align-items last baseline");
    }
    {
        const auto static_baseline_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;width:100px;height:100px}"
            ".item{position:absolute;width:20px;height:20px;align-self:last baseline}</style>"
            "<div class='grid'><div class='item' id='item'></div></div>",
            &container);
        static_baseline_doc->render(800);
        const auto item = static_baseline_doc->root()->select_one("#item");
        ok &= check(item && item->get_placement().x == 0_px && item->get_placement().y == 80_px,
                    "static grid abspos child block-axis last baseline should align in the content box");
    }
    {
        const auto inset_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;position:relative;width:80px;height:96px}"
            ".item{position:absolute;top:24px;bottom:0;left:0;width:10px;border:10px solid}"
            ".content{height:10px}</style>"
            "<div class='grid'>"
            "<div class='item' id='baseline' style='align-self:baseline'><div class='content'></div></div>"
            "<div class='item' id='last' style='align-self:last baseline'><div class='content'></div></div>"
            "<div class='item' id='center' style='align-self:center'><div class='content'></div></div>"
            "<div class='item' id='end' style='align-self:end'><div class='content'></div></div>"
            "<div class='item' id='stretch' style='align-self:stretch'><div class='content'></div></div>"
            "<div class='item' id='margin-baseline' style='align-self:baseline;margin-top:auto;margin-bottom:auto'>"
            "<div class='content'></div></div>"
            "</div>",
            &container);
        inset_doc->render(800);
        const auto baseline        = inset_doc->root()->select_one("#baseline");
        const auto last            = inset_doc->root()->select_one("#last");
        const auto center          = inset_doc->root()->select_one("#center");
        const auto end             = inset_doc->root()->select_one("#end");
        const auto stretch         = inset_doc->root()->select_one("#stretch");
        const auto margin_baseline = inset_doc->root()->select_one("#margin-baseline");
        ok &= check(baseline && last && center && end && stretch && margin_baseline &&
                        // get_placement() reports the content box; the 10px borders offset it from the border box.
                        baseline->get_placement().y == 34_px && baseline->get_placement().height == 10_px &&
                        last->get_placement().y == 76_px && last->get_placement().height == 10_px &&
                        center->get_placement().y == 55_px && center->get_placement().height == 10_px &&
                        end->get_placement().y == 76_px && end->get_placement().height == 10_px &&
                        stretch->get_placement().y == 34_px && stretch->get_placement().height == 52_px &&
                        margin_baseline->get_placement().y == 55_px &&
                        margin_baseline->get_placement().height == 10_px,
                    "abspos grid child must shrink-wrap an auto block size and align in opposing insets");
    }
    {
        const auto explicit_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;position:relative;width:80px;height:96px}"
            ".item{position:absolute;top:24px;bottom:0;left:0;width:10px;height:20px;border:10px solid}</style>"
            "<div class='grid'>"
            "<div class='item' id='center' style='align-self:center'></div>"
            "<div class='item' id='normal'></div>"
            "</div>",
            &container);
        explicit_doc->render(800);
        const auto center = explicit_doc->root()->select_one("#center");
        const auto normal = explicit_doc->root()->select_one("#normal");
        ok &= check(center && normal && center->get_placement().y == 50_px &&
                        center->get_placement().height == 20_px && normal->get_placement().y == 34_px &&
                        normal->get_placement().height == 20_px,
                    "abspos grid child with a definite size should align within opposing insets");
    }
    {
        const auto inline_inset_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;position:relative;width:80px;height:30px}"
            ".item{position:absolute;left:10px;right:10px;top:0;height:10px}"
            ".content{width:20px;height:10px}</style>"
            "<div class='grid'>"
            "<div class='item' id='center' style='justify-self:center'><div class='content'></div></div>"
            "<div class='item' id='start' style='justify-self:start'><div class='content'></div></div>"
            "<div class='item' id='end' style='justify-self:end'><div class='content'></div></div>"
            "<div class='item' id='stretch' style='justify-self:stretch'><div class='content'></div></div>"
            "</div>",
            &container);
        inline_inset_doc->render(800);
        const auto center  = inline_inset_doc->root()->select_one("#center");
        const auto start   = inline_inset_doc->root()->select_one("#start");
        const auto end     = inline_inset_doc->root()->select_one("#end");
        const auto stretch = inline_inset_doc->root()->select_one("#stretch");
        ok &= check(center && start && end && stretch && center->get_placement().x == 30_px &&
                        center->get_placement().width == 20_px && start->get_placement().x == 10_px &&
                        start->get_placement().width == 20_px && end->get_placement().x == 50_px &&
                        end->get_placement().width == 20_px && stretch->get_placement().x == 10_px &&
                        stretch->get_placement().width == 60_px,
                    "abspos grid child must shrink-wrap an auto inline size and align in opposing insets");
    }
    {
        const auto overflow_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;position:relative;width:2px;height:8px;"
            "grid-template-columns:0px 2px 0px;grid-template-rows:8px;justify-items:center}"
            ".item{position:absolute;grid-column:2;width:6px;height:8px}</style>"
            "<div class='grid'>"
            "<div class='item' id='left' style='justify-self:left'></div>"
            "<div class='item' id='right' style='justify-self:right'></div>"
            "</div>",
            &container);
        overflow_doc->render(800);
        const auto left  = overflow_doc->root()->select_one("#left");
        const auto right = overflow_doc->root()->select_one("#right");
        ok &= check(left && right && left->get_placement().x == 0_px && right->get_placement().x == -4_px,
                    "abspos grid child physical right should account for overflowing negative free space");
    }
    {
        const auto in_flow_justify_doc = document::createFromString(
            "<style>body{margin:0}.grid,.rtl{display:grid;width:100px;height:20px;"
            "grid-template-columns:100px;grid-template-rows:20px}.rtl{direction:rtl}"
            ".item{width:20px;height:10px}</style>"
            "<div class='grid'><div class='item' id='ltr-left' style='justify-self:left'></div></div>"
            "<div class='grid'><div class='item' id='ltr-right' style='justify-self:right'></div></div>"
            "<div class='rtl'><div class='item' id='rtl-left' style='justify-self:left'></div></div>"
            "<div class='rtl'><div class='item' id='rtl-right' style='justify-self:right'></div></div>"
            "<div class='rtl' style='justify-items:left'>"
            "<div class='item' id='rtl-items-left' style='justify-self:auto'></div></div>"
            "<div class='rtl' style='justify-items:right'>"
            "<div class='item' id='rtl-items-right' style='justify-self:auto'></div></div>",
            &container);
        in_flow_justify_doc->render(800);
        const auto ltr_left        = in_flow_justify_doc->root()->select_one("#ltr-left");
        const auto ltr_right       = in_flow_justify_doc->root()->select_one("#ltr-right");
        const auto rtl_left        = in_flow_justify_doc->root()->select_one("#rtl-left");
        const auto rtl_right       = in_flow_justify_doc->root()->select_one("#rtl-right");
        const auto rtl_items_left  = in_flow_justify_doc->root()->select_one("#rtl-items-left");
        const auto rtl_items_right = in_flow_justify_doc->root()->select_one("#rtl-items-right");
        ok &= check(ltr_left && ltr_right && rtl_left && rtl_right && rtl_items_left && rtl_items_right &&
                        ltr_left->get_placement().x == 0_px && ltr_right->get_placement().x == 80_px &&
                        rtl_left->get_placement().x == 0_px && rtl_right->get_placement().x == 80_px &&
                        rtl_items_left->get_placement().x == 0_px && rtl_items_right->get_placement().x == 80_px,
                    "in-flow grid items should honor physical left/right alignment in LTR and RTL");
    }
    {
        const auto in_flow_doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;width:100px;height:100px;"
            "grid-template-columns:100px;grid-template-rows:100px}"
            ".item{grid-area:1/1/2/2;width:20px;height:20px}</style>"
            "<div class='grid'>"
            "<div class='item' id='self-start' style='align-self:self-start'></div>"
            "<div class='item' id='self-end' style='align-self:self-end'></div>"
            "</div>",
            &container);
        in_flow_doc->render(800);
        const auto self_start = in_flow_doc->root()->select_one("#self-start");
        const auto self_end   = in_flow_doc->root()->select_one("#self-end");
        ok &= check(self_start && self_end && self_start->get_placement().y == 0_px &&
                        self_end->get_placement().y == 80_px,
                    "in-flow grid items should honor block-axis self-start and self-end alignment");
    }
    {
        const auto rtl_static_doc = document::createFromString(
            "<style>body{margin:0}"
            ".grid{position:relative;display:grid;grid-template-columns:10px 33px;width:20px;height:40px;"
            "direction:rtl;padding-right:8px}"
            ".item{padding-left:3px}"
            ".abs{position:absolute;grid-column:2 / 3}"
            ".content{float:right;width:20px;height:40px}</style>"
            "<div class='grid'><div class='item'>\n"
            "  <div class='abs' id='inline'><div class='content'></div><div class='content'></div></div>\n"
            "</div></div>"
            "<div class='grid'><div class='item'><div class='abs' id='block'>"
            "<div class='content'></div><div class='content'></div></div></div></div>",
            &container);
        rtl_static_doc->render(800);
        const auto inline_abs = rtl_static_doc->root()->select_one("#inline");
        const auto block_abs  = rtl_static_doc->root()->select_one("#block");
        ok &= check(inline_abs && block_abs && inline_abs->get_placement().x == -20_px &&
                        inline_abs->get_placement().y == 0_px && inline_abs->get_placement().width == 40_px &&
                        inline_abs->get_placement().height == 40_px && block_abs->get_placement().x == -20_px &&
                        block_abs->get_placement().y == 40_px && block_abs->get_placement().width == 40_px &&
                        block_abs->get_placement().height == 40_px,
                    "RTL grid descendants should shrink-to-fit against their grid area from the content right edge");
    }
    {
        struct image_grid_case
        {
            const char* name;
            const char* flex_height;
            const char* grid_height;
            const char* rows;
            const char* image_style;
            pixel_t     expected_grid_height;
            pixel_t     expected_image_size;
            pixel_t     expected_second_row;
        };
        const image_grid_case cases[] = {
            {"equal fractions", "height:200px", "height:100%", "1fr 1fr", "height:100%", 200_px, 100_px, 100_px},
            {"unequal fractions", "height:400px", "height:100%", "1fr 3fr", "height:100%", 400_px, 100_px, 100_px},
            {"fixed row", "height:200px", "height:100%", "60px 1fr", "height:100%", 200_px, 60_px, 60_px},
            {"half height", "height:200px", "height:100%", "1fr 1fr", "height:50%", 200_px, 50_px, 100_px},
            {"explicit height", "height:200px", "height:100%", "1fr 1fr", "height:40px", 200_px, 40_px, 100_px},
            {"minimum height", "height:200px", "height:100%", "1fr 1fr", "height:100%;min-height:120px", 200_px,
             120_px, 120_px},
            {"maximum height", "height:200px", "height:100%", "1fr 1fr", "height:100%;max-height:60px", 200_px,
             60_px, 100_px},
            {"percentage maximum", "height:200px", "height:100%", "1fr 3fr", "height:100%;max-height:30%", 200_px,
             30_px, 100_px},
            {"percentage minimum", "height:200px", "height:100%", "1fr 1fr", "height:100%;min-height:75%", 200_px,
             100_px, 100_px},
            {"explicit width", "height:200px", "height:100%", "1fr 3fr", "height:100%;width:50px", 200_px, 50_px,
             50_px},
            {"padding", "height:200px", "height:100%", "1fr 3fr", "height:100%;padding:10px", 200_px, 120_px,
             120_px},
            {"indefinite grid", "", "", "1fr 1fr", "height:100%", 200_px, 100_px, 100_px},
        };
        grid_image_container image_container;
        for(const auto& test : cases)
        {
            const std::string html =
                "<!DOCTYPE html><style>body{margin:0}.flex{display:flex;flex-direction:column;width:100px;" +
                std::string(test.flex_height) + "}.grid{display:grid;" + test.grid_height +
                ";grid-template-rows:" + test.rows + "}img{" + test.image_style +
                "}.marker{grid-row:2;height:1px}</style>"
                "<div class='flex'><div class='grid' id='grid'><img id='image' src='test.png'>"
                "<div class='marker' id='marker'></div></div></div>";
            const auto doc = document::createFromString(html, &image_container);
            doc->render(800);
            const auto grid   = doc->root()->select_one("#grid");
            const auto image  = doc->root()->select_one("#image");
            const auto marker = doc->root()->select_one("#marker");
            ok &= check(grid && image && marker && grid->get_placement().height == test.expected_grid_height &&
                            image->get_placement().width == test.expected_image_size &&
                            image->get_placement().height == test.expected_image_size &&
                            marker->get_placement().y == test.expected_second_row,
                        std::string("percentage-height image grid sizing: ") + test.name);
        }
    }
    {
        struct replaced_stretch_case
        {
            const char* name;
            const char* grid_style;
            const char* item_style;
            pixel_t     expected_x;
            pixel_t     expected_y;
            pixel_t     expected_width;
            pixel_t     expected_height;
        };
        const replaced_stretch_case cases[] = {
            {"vertical stretch grows from ratio",
             "grid-template-columns:100px;grid-template-rows:200px;align-items:stretch;justify-items:normal",
             "", 0_px, 0_px, 200_px, 200_px},
            {"vertical stretch shrinks from ratio",
             "grid-template-columns:100px;grid-template-rows:80px;align-items:stretch;justify-items:normal",
             "", 0_px, 0_px, 80_px, 80_px},
            {"horizontal stretch grows from ratio",
             "grid-template-columns:200px;grid-template-rows:100px;align-items:normal;justify-items:stretch",
             "", 0_px, 0_px, 200_px, 200_px},
            {"horizontal stretch shrinks from ratio",
             "grid-template-columns:80px;grid-template-rows:100px;align-items:normal;justify-items:stretch",
             "", 0_px, 0_px, 80_px, 80_px},
            {"normal alignment keeps intrinsic size",
             "grid-template-columns:100px;grid-template-rows:200px;align-items:normal;justify-items:normal",
             "", 0_px, 0_px, 100_px, 100_px},
            {"both-axis stretch ignores aspect ratio",
             "grid-template-columns:100px;grid-template-rows:200px;align-items:stretch;justify-items:stretch",
             "", 0_px, 0_px, 100_px, 200_px},
            {"item-level stretch overrides normal container",
             "grid-template-columns:100px;grid-template-rows:200px;align-items:normal;justify-items:normal",
             "align-self:stretch", 0_px, 0_px, 200_px, 200_px},
            {"explicit width prevents horizontal stretch",
             "grid-template-columns:100px;grid-template-rows:200px;align-items:stretch;justify-items:stretch",
             "width:50px", 0_px, 0_px, 50_px, 200_px},
            {"max-width clamps stretched width before ratio",
             "grid-template-columns:200px;grid-template-rows:100px;align-items:normal;justify-items:stretch",
             "max-width:50px", 0_px, 0_px, 50_px, 50_px},
            {"max-width clamps ratio-derived width",
             "grid-template-columns:100px;grid-template-rows:200px;align-items:stretch;justify-items:normal",
             "max-width:50px", 0_px, 0_px, 50_px, 200_px},
            {"auto margins prevent stretch",
             "grid-template-columns:100px;grid-template-rows:200px;align-items:stretch;justify-items:stretch",
             "margin:auto", 0_px, 50_px, 100_px, 100_px},
        };
        grid_image_container image_container;
        for(const auto& test : cases)
        {
            const std::string html = "<!DOCTYPE html><style>body{margin:0}.grid{display:grid;" +
                                     std::string(test.grid_style) + "}img{" + test.item_style +
                                     "}</style><div class='grid' id='grid'><img id='item' src='test.png'></div>";
            const auto doc = document::createFromString(html, &image_container);
            doc->render(800);
            const auto image = doc->root()->select_one("#item");
            ok &= check(image && image->get_placement().x == test.expected_x &&
                            image->get_placement().y == test.expected_y &&
                            image->get_placement().width == test.expected_width &&
                            image->get_placement().height == test.expected_height,
                        std::string("grid replaced stretch: ") + test.name);
        }
    }
    {
        struct replaced_ratio_case
        {
            const char* name;
            const char* grid_style;
            pixel_t     expected_x;
            pixel_t     expected_y;
            pixel_t     expected_width;
            pixel_t     expected_height;
        };
        const replaced_ratio_case cases[] = {
            {"height stretch follows tall ratio",
             "grid-template-columns:100px;grid-template-rows:200px;align-items:stretch;justify-items:normal",
             0_px, 0_px, 100_px, 200_px},
            {"width stretch follows tall ratio",
             "grid-template-columns:200px;grid-template-rows:100px;align-items:normal;justify-items:stretch",
             0_px, 0_px, 200_px, 400_px},
            {"both-axis stretch ignores tall ratio",
             "grid-template-columns:100px;grid-template-rows:200px;align-items:stretch;justify-items:stretch",
             0_px, 0_px, 100_px, 200_px},
        };
        grid_image_container image_container({25, 50});
        for(const auto& test : cases)
        {
            const std::string html = "<!DOCTYPE html><style>body{margin:0}.grid{display:grid;" +
                                     std::string(test.grid_style) +
                                     "}</style><div class='grid' id='grid'><img id='item' src='test.png'></div>";
            const auto doc = document::createFromString(html, &image_container);
            doc->render(800);
            const auto image = doc->root()->select_one("#item");
            ok &= check(image && image->get_placement().x == test.expected_x &&
                            image->get_placement().y == test.expected_y &&
                            image->get_placement().width == test.expected_width &&
                            image->get_placement().height == test.expected_height,
                        std::string("grid replaced ratio stretch: ") + test.name);
        }
    }
    {
        const auto bom_doc = document::createFromString(
            "\xEF\xBB\xBF<!DOCTYPE html><style>body{margin:0}"
            ".flex{display:flex;flex-direction:column;min-height:100px;width:100px}"
            ".grid{display:grid;flex:1;background:red}.item{background:green}</style>"
            "<div class='flex' id='flex'><div class='grid' id='grid'><div class='item' id='item'></div>"
            "</div></div>",
            &container);
        bom_doc->render(800);
        const auto flex = bom_doc->root()->select_one("#flex");
        const auto grid = bom_doc->root()->select_one("#grid");
        const auto item = bom_doc->root()->select_one("#item");
        ok &= check(flex && grid && item && flex->get_placement().y == 0_px &&
                        flex->get_placement().height == 100_px && grid->get_placement().height == 100_px &&
                        item->get_placement().width == 100_px && item->get_placement().height == 100_px,
                    "a UTF-8 BOM must not offset a grid flex item and the grid must fill its 100px flex area");
    }
    {
        const auto check_content_alignment = [&](const char* name, const char* style, pixel_t a_x, pixel_t a_y,
                                                 pixel_t b_x, pixel_t b_y) {
            const auto doc = document::createFromString(
                "<!DOCTYPE html><style>body{margin:0}.grid{display:grid;" + std::string(style) +
                    "}.a{grid-column:1;grid-row:1}.b{grid-column:2;grid-row:2}</style>"
                    "<div class='grid'><div class='a' id='a'></div><div class='b' id='b'></div></div>",
                &container);
            doc->render(800);
            const auto a  = doc->root()->select_one("#a");
            const auto b  = doc->root()->select_one("#b");
            ok           &= check(a && b && a->get_placement().x == a_x && a->get_placement().y == a_y &&
                                      b->get_placement().x == b_x && b->get_placement().y == b_y,
                                  std::string("grid content alignment: ") + name);
        };
        check_content_alignment("default center overflow",
                                "width:60px;height:150px;grid-template-columns:50px 50px;"
                                "grid-template-rows:100px 100px;justify-content:center;align-content:center",
                                -20_px, -25_px, 30_px, 75_px);
        check_content_alignment(
            "unsafe center overflow",
            "width:60px;height:150px;grid-template-columns:50px 50px;"
            "grid-template-rows:100px 100px;justify-content:unsafe center;align-content:unsafe center",
            -20_px, -25_px, 30_px, 75_px);
        check_content_alignment("safe center overflow",
                                "width:60px;height:150px;grid-template-columns:50px 50px;"
                                "grid-template-rows:100px 100px;justify-content:safe center;align-content:safe center",
                                0_px, 0_px, 50_px, 100_px);
        check_content_alignment("default end overflow",
                                "width:60px;height:150px;grid-template-columns:50px 50px;"
                                "grid-template-rows:100px 100px;justify-content:end;align-content:end",
                                -40_px, -50_px, 10_px, 50_px);
        check_content_alignment("unsafe end overflow",
                                "width:60px;height:150px;grid-template-columns:50px 50px;"
                                "grid-template-rows:100px 100px;justify-content:unsafe end;align-content:unsafe end",
                                -40_px, -50_px, 10_px, 50_px);
        check_content_alignment("safe end overflow",
                                "width:60px;height:150px;grid-template-columns:50px 50px;"
                                "grid-template-rows:100px 100px;justify-content:safe end;align-content:safe end",
                                0_px, 0_px, 50_px, 100_px);
        check_content_alignment("safe center mixed axes",
                                "width:200px;height:150px;grid-template-columns:50px 50px;"
                                "grid-template-rows:100px 100px;justify-content:safe center;align-content:safe center",
                                50_px, 0_px, 100_px, 100_px);
        check_content_alignment("safe center positive free space",
                                "width:200px;height:300px;grid-template-columns:50px 50px;"
                                "grid-template-rows:100px 100px;justify-content:safe center;align-content:safe center",
                                50_px, 50_px, 100_px, 150_px);
        check_content_alignment("safe end positive free space",
                                "width:200px;height:300px;grid-template-columns:50px 50px;"
                                "grid-template-rows:100px 100px;justify-content:safe end;align-content:safe end",
                                100_px, 100_px, 150_px, 200_px);
        check_content_alignment("safe center rtl overflow",
                                "direction:rtl;width:60px;height:100px;grid-template-columns:50px 50px;"
                                "grid-template-rows:50px 50px;justify-content:safe center;align-content:center",
                                10_px, 0_px, -40_px, 50_px);
    }
    {
        const auto check_height_alignment = [&](const char* name, const char* style, pixel_t a_x, pixel_t a_y,
                                                pixel_t b_x, pixel_t b_y) {
            const auto doc = document::createFromString(
                "<!DOCTYPE html><style>body{margin:0}.grid{display:grid;"
                "grid-template-columns:max-content 50px;grid-template-rows:max-content 100px;" +
                    std::string(style) +
                    "}.a{grid-column:2;grid-row:1;width:50px;height:150px}"
                    ".b{grid-column:1;grid-row:2;width:150px;height:100px}</style>"
                    "<div class='grid'><div class='a' id='a'></div><div class='b' id='b'></div></div>",
                &container);
            doc->render(800);
            const auto a  = doc->root()->select_one("#a");
            const auto b  = doc->root()->select_one("#b");
            ok           &= check(a && b && a->get_placement().x == a_x && a->get_placement().y == a_y &&
                                      b->get_placement().x == b_x && b->get_placement().y == b_y,
                                  std::string("grid constrained-height content alignment: ") + name);
        };
        check_height_alignment("max-height unsafe end",
                               "width:100px;max-height:100px;justify-content:unsafe end;align-content:unsafe end",
                               50_px, -150_px, -100_px, 0_px);
        check_height_alignment("max-height safe center",
                               "width:100px;max-height:100px;justify-content:safe center;align-content:safe center",
                               150_px, 0_px, 0_px, 150_px);
        check_height_alignment("min-height unsafe center",
                               "width:300px;min-height:400px;justify-content:unsafe center;align-content:unsafe center",
                               200_px, 75_px, 50_px, 225_px);
        check_height_alignment("max-height safe center with horizontal free space",
                               "width:300px;max-height:100px;justify-content:safe center;align-content:safe center",
                               200_px, 0_px, 50_px, 150_px);
    }
    {
        const auto overflow_doc = document::createFromString(
            "<!DOCTYPE html><style>body{margin:0}"
            ".grid{display:grid;box-sizing:border-box;width:100px;height:100px;padding:30px;overflow:hidden;"
            "grid-template-columns:max-content 50px;grid-template-rows:max-content 100px;"
            "justify-content:unsafe center;align-content:unsafe center}"
            ".a{grid-column:2;grid-row:1;width:50px;height:150px}"
            ".b{grid-column:1;grid-row:2;width:150px;height:100px}</style>"
            "<div class='grid' id='grid'><div class='a' id='a'></div><div class='b' id='b'></div></div>",
            &container);
        overflow_doc->render(800);
        const auto grid  = overflow_doc->root()->select_one("#grid");
        const auto a     = overflow_doc->root()->select_one("#a");
        const auto b     = overflow_doc->root()->select_one("#b");
        ok              &= check(a && b && a->get_placement().x == 100_px && a->get_placement().y == -75_px &&
                                     b->get_placement().x == -50_px && b->get_placement().y == 75_px,
                                 "grid content alignment with padding should place overflowed items");
        ok &= check(grid && grid->get_render_item() && grid->get_render_item()->get_max_h_scroll() == 80_px &&
                        grid->get_render_item()->get_max_v_scroll() == 105_px,
                    "grid content alignment overflow should produce the expected scrollable range");
    }
    {
        const auto safe_padding_doc = document::createFromString(
            "<!DOCTYPE html><style>body{margin:0}"
            ".grid{display:grid;box-sizing:border-box;width:60px;height:300px;padding:30px;overflow:hidden;"
            "grid-template-columns:50px 50px;grid-template-rows:100px 100px;"
            "justify-content:safe center;align-content:safe center}"
            ".a{grid-column:1;grid-row:1}.b{grid-column:2;grid-row:2}</style>"
            "<div class='grid' id='grid'><div class='a' id='a'></div><div class='b' id='b'></div></div>",
            &container);
        safe_padding_doc->render(800);
        const auto grid  = safe_padding_doc->root()->select_one("#grid");
        const auto a     = safe_padding_doc->root()->select_one("#a");
        const auto b     = safe_padding_doc->root()->select_one("#b");
        ok              &= check(a && b && a->get_placement().x == 30_px && a->get_placement().y == 50_px &&
                                     b->get_placement().x == 80_px && b->get_placement().y == 150_px,
                                 "grid safe content alignment with padding should fall back on the overflowing axis");
        ok &= check(grid && grid->get_render_item() && grid->get_render_item()->get_max_h_scroll() == 100_px &&
                        grid->get_render_item()->get_max_v_scroll() == 0_px,
                    "grid safe content alignment should report the padded overflow scroll range");
    }
    {
        const auto flex_safe_doc = document::createFromString(
            "<!DOCTYPE html><style>body{margin:0}"
            ".flex{display:flex;width:60px;height:20px;justify-content:safe center}"
            ".i{flex:0 0 50px;height:10px}</style>"
            "<div class='flex'><div class='i' id='a'></div><div class='i' id='b'></div></div>",
            &container);
        flex_safe_doc->render(800);
        const auto a  = flex_safe_doc->root()->select_one("#a");
        const auto b  = flex_safe_doc->root()->select_one("#b");
        ok           &= check(a && b && a->get_placement().x == 0_px && b->get_placement().x == 50_px,
                              "flex safe center should fall back to start when items overflow");
    }
    {
        const auto flex_safe_center_doc = document::createFromString(
            "<!DOCTYPE html><style>body{margin:0}"
            ".flex{display:flex;width:200px;height:20px;justify-content:safe center}"
            ".i{flex:0 0 50px;height:10px}</style>"
            "<div class='flex'><div class='i' id='a'></div><div class='i' id='b'></div></div>",
            &container);
        flex_safe_center_doc->render(800);
        const auto a  = flex_safe_center_doc->root()->select_one("#a");
        const auto b  = flex_safe_center_doc->root()->select_one("#b");
        ok           &= check(a && b && a->get_placement().x == 50_px && b->get_placement().x == 100_px,
                              "flex safe center should center when free space is positive");
    }
    {
        const auto flex_align_doc = document::createFromString(
            "<!DOCTYPE html><style>body{margin:0}"
            ".flex{display:flex;flex-wrap:wrap;width:50px;height:30px;align-content:safe center}"
            ".i{width:50px;height:20px}</style>"
            "<div class='flex'><div class='i' id='a'></div><div class='i' id='b'></div></div>",
            &container);
        flex_align_doc->render(800);
        const auto a  = flex_align_doc->root()->select_one("#a");
        const auto b  = flex_align_doc->root()->select_one("#b");
        ok           &= check(a && b && a->get_placement().y == 0_px && b->get_placement().y == 20_px,
                              "flex safe align-content should fall back to start when lines overflow");
    }
    {
        const auto flex_align_center_doc = document::createFromString(
            "<!DOCTYPE html><style>body{margin:0}"
            ".flex{display:flex;flex-wrap:wrap;width:50px;height:100px;align-content:safe center}"
            ".i{width:50px;height:20px}</style>"
            "<div class='flex'><div class='i' id='a'></div><div class='i' id='b'></div></div>",
            &container);
        flex_align_center_doc->render(800);
        const auto a  = flex_align_center_doc->root()->select_one("#a");
        const auto b  = flex_align_center_doc->root()->select_one("#b");
        ok           &= check(a && b && a->get_placement().y == 30_px && b->get_placement().y == 50_px,
                              "flex safe align-content should center when free cross space is positive");
    }
    {
        const auto check_grid_item = [&](const char* name, const std::string& grid_style,
                                         const std::string& item_style, pixel_t expected_x, pixel_t expected_y) {
            const auto doc = document::createFromString(
                "<!DOCTYPE html><style>body{margin:0}.grid{display:grid;" + grid_style + "}"
                ".item{" + item_style + "}</style>"
                "<div class='grid'><div class='item' id='item'></div></div>",
                &container);
            doc->render(800);
            const auto item = doc->root()->select_one("#item");
            ok &= check(item && item->get_placement().x == expected_x && item->get_placement().y == expected_y,
                        std::string("grid item overflow alignment: ") + name);
        };
        const std::string single = "width:100px;height:100px;grid-template-columns:100px;grid-template-rows:100px;";
        const std::string second =
            "width:200px;height:200px;grid-template-columns:100px 100px;grid-template-rows:100px 100px;";
        check_grid_item("safe center uses center with positive free space",
                        single + "align-items:safe center;justify-items:safe center", "width:40px;height:40px;", 30_px,
                        30_px);
        check_grid_item("safe end uses end with positive free space",
                        single + "align-items:safe end;justify-items:safe end", "width:40px;height:40px;", 60_px,
                        60_px);
        check_grid_item("unsafe center uses center with positive free space",
                        single + "align-items:unsafe center;justify-items:unsafe center", "width:40px;height:40px;",
                        30_px, 30_px);
        check_grid_item("unsafe end uses end with positive free space",
                        single + "align-items:unsafe end;justify-items:unsafe end", "width:40px;height:40px;", 60_px,
                        60_px);
        check_grid_item("default center overflows both start edges",
                        single + "align-items:center;justify-items:center", "width:120px;height:120px;", -10_px,
                        -10_px);
        check_grid_item("unsafe center overflows both start edges",
                        single + "align-items:unsafe center;justify-items:unsafe center", "width:120px;height:120px;",
                        -10_px, -10_px);
        check_grid_item("safe center clamps both axes to the area start",
                        single + "align-items:safe center;justify-items:safe center", "width:120px;height:120px;", 0_px,
                        0_px);
        check_grid_item("unsafe end overflows both start edges",
                        single + "align-items:unsafe end;justify-items:unsafe end", "width:120px;height:120px;",
                        -20_px, -20_px);
        check_grid_item("safe end clamps both axes to the area start",
                        single + "align-items:safe end;justify-items:safe end", "width:120px;height:120px;", 0_px,
                        0_px);
        check_grid_item("safe center clamps to the second track start",
                        second + "align-items:safe center;justify-items:safe center",
                        "grid-column:2;grid-row:2;width:120px;height:120px;", 100_px, 100_px);
        check_grid_item("unsafe center overflows from the second track start",
                        second + "align-items:unsafe center;justify-items:unsafe center",
                        "grid-column:2;grid-row:2;width:120px;height:120px;", 90_px, 90_px);
        check_grid_item("item unsafe center overrides safe end container",
                        second + "align-items:safe end;justify-items:safe end",
                        "align-self:unsafe center;justify-self:unsafe center;"
                        "grid-column:2;grid-row:2;width:120px;height:120px;",
                        90_px, 90_px);
        check_grid_item("item unsafe center overrides safe end with positive free space",
                        single + "align-items:safe end;justify-items:safe end",
                        "align-self:unsafe center;justify-self:unsafe center;width:40px;height:40px;", 30_px, 30_px);
        check_grid_item("item safe center clamps overflowing override",
                        single + "align-items:start;justify-items:start",
                        "align-self:safe center;justify-self:safe center;width:120px;height:120px;", 0_px, 0_px);
        check_grid_item("safe center falls back to the RTL inline start",
                        single + "direction:rtl;align-items:safe center;justify-items:safe center",
                        "width:120px;height:120px;", -20_px, 0_px);
        check_grid_item("safe center with auto margins keeps margin alignment",
                        single + "align-items:safe center;justify-items:safe center",
                        "width:40px;height:40px;margin-left:auto;margin-top:auto;", 60_px, 60_px);
    }
    {
        const auto check_flex_item = [&](const char* name, const std::string& flex_style,
                                         const std::string& item_style, pixel_t expected_x, pixel_t expected_y) {
            const auto doc = document::createFromString(
                "<!DOCTYPE html><style>body{margin:0}.flex{display:flex;" + flex_style + "}"
                ".item{" + item_style + "}</style>"
                "<div class='flex'><div class='item' id='item'></div></div>",
                &container);
            doc->render(800);
            const auto item = doc->root()->select_one("#item");
            ok &= check(item && item->get_placement().x == expected_x && item->get_placement().y == expected_y,
                        std::string("flex item overflow alignment: ") + name);
        };
        check_flex_item("safe center uses center with positive cross space",
                        "width:200px;height:100px;align-items:safe center", "width:40px;height:40px;", 0_px, 30_px);
        check_flex_item("safe center clamps overflowing row cross axis",
                        "width:200px;height:100px;align-items:safe center", "width:40px;height:150px;", 0_px, 0_px);
        check_flex_item("unsafe center overflows row cross axis",
                        "width:200px;height:100px;align-items:unsafe center", "width:40px;height:150px;", 0_px,
                        -25_px);
        check_flex_item("safe center clamps overflowing column cross axis",
                        "flex-direction:column;width:100px;height:200px;align-items:safe center",
                        "width:150px;height:40px;", 0_px, 0_px);
        check_flex_item("unsafe center overflows column cross axis",
                        "flex-direction:column;width:100px;height:200px;align-items:unsafe center",
                        "width:150px;height:40px;", -25_px, 0_px);
        check_flex_item("item safe center clamps overflowing override",
                        "width:200px;height:100px;align-items:flex-start", "align-self:safe center;width:40px;height:150px;",
                        0_px, 0_px);
    }
    {
        const auto doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;width:100px;grid-template-columns:20px;"
            "grid-template-rows:10px;min-height:30px;max-height:5px;align-content:center}"
            ".item{height:10px}</style>"
            "<div class='grid' id='grid'><div class='item' id='item'></div></div>",
            &container);
        doc->render(800);
        const auto grid = doc->root()->select_one("#grid");
        const auto item = doc->root()->select_one("#item");
        ok &= check(grid && grid->get_placement().height == 30_px,
                    "grid min-height wins over max-height");
        ok &= check(item && item->get_placement().y - grid->get_placement().y == 10_px,
                    "auto-height grid align-content uses the min-height-clamped box height");
    }
    {
        const auto doc = document::createFromString(
            "<!DOCTYPE html><style>body{margin:0}"
            ".grid{display:grid;width:20px;grid-template-columns:20px;grid-auto-rows:10px}"
            ".keep,.row,.cell{width:10px;height:10px}"
            ".row{display:table-row;order:-1}"
            ".cell{display:table-cell}</style>"
            "<div class='grid' id='grid'><div class='keep' id='keep'></div>"
            "<div class='row' id='row'></div><div class='cell' id='cell'></div></div>",
            &container);
        doc->render(800);
        const auto grid = doc->root()->select_one("#grid");
        const auto keep = doc->root()->select_one("#keep");
        const auto row  = doc->root()->select_one("#row");
        const auto cell = doc->root()->select_one("#cell");
        ok &= check(grid && keep && row && cell && row->css().get_display() == display_block &&
                        cell->css().get_display() == display_block && row->get_placement().y == 0_px &&
                        keep->get_placement().y == 10_px && cell->get_placement().y == 20_px,
                    "grid items with layout-internal table displays should blockify and honor order");
    }
    return ok ? 0 : 1;
}
