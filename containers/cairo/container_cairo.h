#ifndef LH_CONTAINER_LINUX_H
#define LH_CONTAINER_LINUX_H

#include "litehtml/types.h"
#include <litehtml.h>
#include <cairo.h>
#include <map>
#include <mutex>
#include <vector>

struct container_cairo_svg_image;

class container_cairo : public litehtml::document_container
{
  public:
    // Case mapping used by apply_text_transform(). The default implementation maps ASCII letters only; derived
    // containers override it to provide Unicode-aware mapping.
    class text_case_mapper
    {
      public:
        virtual ~text_case_mapper() = default;

        virtual std::string to_upper(const std::string& text) const;
        virtual std::string to_lower(const std::string& text) const;
        // Title-case form of the first letter of a word (may expand to several characters)
        virtual std::string to_title(char32_t ch) const;
        virtual bool        is_word_char(char32_t ch) const;

      protected:
        virtual char32_t upper(char32_t ch) const;
        virtual char32_t lower(char32_t ch) const;
    };

    static void apply_text_transform(std::string& text, litehtml::text_transform tt, const text_case_mapper& mapper);

    container_cairo() = default;
    virtual ~container_cairo();

    litehtml::pixel_t pt_to_px(float pt) const override;
    litehtml::pixel_t get_default_font_size() const override;
    const char*       get_default_font_name() const override;
    void              get_image_size(litehtml::uint_ptr image_id, litehtml::size& sz) override;
    void draw_image(litehtml::uint_ptr hdc, const litehtml::background_layer& layer, litehtml::uint_ptr image_id,
                    const litehtml::clipping* clip) override;
    litehtml::uint_ptr svg_load(const char* svg_code) override;
    litehtml::size     svg_size(litehtml::uint_ptr svg_id) override;
    void               svg_draw(litehtml::uint_ptr hdc, litehtml::uint_ptr svg_id, const litehtml::position& pos,
                                const litehtml::web_color& current_color, const litehtml::svg_paint& fill,
                                const litehtml::clipping* clip) override;
    void               draw_solid_fill(litehtml::uint_ptr hdc, const litehtml::background_layer& layer,
                                       const litehtml::web_color& color, const litehtml::clipping* clip) override;
    void               draw_linear_gradient(litehtml::uint_ptr hdc, const litehtml::background_layer& layer,
                                            const litehtml::background_layer::linear_gradient& gradient,
                                            const litehtml::clipping*                          clip) override;
    void               draw_radial_gradient(litehtml::uint_ptr hdc, const litehtml::background_layer& layer,
                                            const litehtml::background_layer::radial_gradient& gradient,
                                            const litehtml::clipping*                          clip) override;
    void               draw_conic_gradient(litehtml::uint_ptr hdc, const litehtml::background_layer& layer,
                                           const litehtml::background_layer::conic_gradient& gradient,
                                           const litehtml::clipping*                         clip) override;
    void draw_borders(litehtml::uint_ptr hdc, const litehtml::borders& borders, const litehtml::position& draw_pos,
                      bool root, const litehtml::clipping* clip) override;
    void draw_scrollbar(litehtml::uint_ptr hdc, litehtml::scrollbar_type type, const litehtml::position& pos,
                        const litehtml::position& thumb_pos, const litehtml::web_color& color_track,
                        const litehtml::web_color& color_thumb, const litehtml::clipping* clip) override;
    void draw_box_shadow(litehtml::uint_ptr hdc, const litehtml::position& box, const litehtml::border_radiuses& radius,
                         const litehtml::shadow_paint& shadow, const litehtml::clipping* clip) override;
    void push_opacity(litehtml::uint_ptr hdc, float opacity) override;
    void pop_opacity(litehtml::uint_ptr hdc) override;
    void push_mask(litehtml::uint_ptr hdc, const std::vector<litehtml::mask_layer>& layers) override;
    void pop_mask(litehtml::uint_ptr hdc) override;
    void push_blend(litehtml::uint_ptr hdc, litehtml::mix_blend_mode mode) override;
    void pop_blend(litehtml::uint_ptr hdc) override;
    void push_transform(litehtml::uint_ptr hdc, const litehtml::transform_matrix& matrix) override;
    void pop_transform(litehtml::uint_ptr hdc) override;
    void draw_list_marker(litehtml::uint_ptr hdc, const litehtml::list_marker& marker,
                          const litehtml::clipping* clip) override;
    void draw_combobox_marker(litehtml::uint_ptr hdc, const litehtml::position& pos, const litehtml::web_color& color,
                              const litehtml::clipping* clip) override;
    void draw_checkbox(litehtml::uint_ptr hdc, const litehtml::position& pos, bool checked, bool disabled,
                       const litehtml::clipping* clip) override;
    void draw_radio(litehtml::uint_ptr hdc, const litehtml::position& pos, bool checked, bool disabled,
                    const litehtml::clipping* clip) override;
    std::shared_ptr<litehtml::element> create_element(const char* tag_name, const litehtml::string_map& attributes,
                                                      const std::shared_ptr<litehtml::document>& doc) override;
    void                               get_media_features(litehtml::media_features& media) const override;
    void                               get_language(std::string& language, std::string& culture) const override;
    void link(const std::shared_ptr<litehtml::document>& ptr, const litehtml::element::ptr& el) override;

    void transform_text(std::string& text, litehtml::text_transform tt) override;

    virtual void             make_url(const char* url, const char* basepath, std::string& out);
    virtual cairo_surface_t* get_image(litehtml::uint_ptr image_id) = 0;
    virtual double           get_screen_dpi() const                 = 0;
    virtual int              get_screen_width() const               = 0;
    virtual int              get_screen_height() const              = 0;

    void clear_images();

  protected:
    virtual void draw_ellipse(cairo_t* cr, litehtml::pixel_t x, litehtml::pixel_t y, litehtml::pixel_t width,
                              litehtml::pixel_t height, const litehtml::web_color& color, litehtml::pixel_t line_width,
                              const litehtml::clipping* clip);
    virtual void fill_ellipse(cairo_t* cr, litehtml::pixel_t x, litehtml::pixel_t y, litehtml::pixel_t width,
                              litehtml::pixel_t height, const litehtml::web_color& color,
                              const litehtml::clipping* clip);
    virtual void rounded_rectangle(cairo_t* cr, const litehtml::position& pos, const litehtml::border_radiuses& radius);

    void        clip_background_layer(cairo_t* cr, const litehtml::background_layer& layer);
    void        apply_clip(cairo_t* cr, const litehtml::clipping* clip);
    static void blur_a8_surface(cairo_surface_t* surface, int radius);
    static void set_color(cairo_t* cr, const litehtml::web_color& color)
    {
        cairo_set_source_rgba(cr, color.red / 255.0, color.green / 255.0, color.blue / 255.0, color.alpha / 255.0);
    }

  private:
    std::mutex                                               m_svg_mutex;
    std::map<litehtml::uint_ptr, container_cairo_svg_image*> m_svg_images;
    litehtml::uint_ptr                                       m_next_svg_id = 1;

    // Opacity of the currently open groups, innermost last. Cairo keeps the surface itself.
    std::vector<float> m_opacity_stack;
    // Blend mode of the currently open blend groups, innermost last.
    std::vector<litehtml::mix_blend_mode> m_blend_stack;
    // Cairo CTM captured before each pushed transform; m_ctm_stack[depth] is the coordinate space
    // in which clipping regions of that transform depth were established.
    std::vector<cairo_matrix_t> m_ctm_stack;

    struct mask_group_state
    {
        std::vector<litehtml::mask_layer> layers;
        bool                              active   = false;
        double                            origin_x = 0;
        double                            origin_y = 0;
        int                               width    = 0;
        int                               height   = 0;
    };
    std::vector<mask_group_state> m_mask_stack;

    cairo_surface_t* build_mask_surface(const mask_group_state& state);

    static void add_path_arc(cairo_t* cr, double x, double y, double rx, double ry, double a1, double a2, bool neg);
    static void draw_pixbuf(cairo_t* cr, cairo_surface_t* bmp, litehtml::pixel_t x, litehtml::pixel_t y, int cx,
                            int cy);
    static cairo_surface_t* scale_surface(cairo_surface_t* surface, int width, int height);
};

#endif
