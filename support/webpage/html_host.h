#ifndef LITEBROWSER_HTML_HOST_H
#define LITEBROWSER_HTML_HOST_H

#include <cairo.h>
#include <litehtml.h>
#include <functional>

namespace litebrowser
{
    class html_host_interface
    {
      public:
        virtual ~html_host_interface() = default;

        virtual void             open_url(const std::string& url)                      = 0;
        virtual void             update_cursor()                                       = 0;
        virtual void             scroll_to(int x, int y)                               = 0;
        virtual void             get_viewport(litehtml::position& viewport) const      = 0;
        virtual void             redraw_boxes(const litehtml::position::vector& boxes) = 0;
        virtual int              get_render_width()                                    = 0;
        virtual double           get_dpi()                                             = 0;
        virtual int              get_screen_width()                                    = 0;
        virtual int              get_screen_height()                                   = 0;
        virtual cairo_surface_t* load_image(const std::string& path)                   = 0;

        // Applies the CSS text-transform to the text. Case mapping is locale/Unicode dependent, so it is up to
        // the host (container_cairo::apply_text_transform can be used with a host-specific case mapper).
        virtual void transform_text(std::string& text, litehtml::text_transform tt) = 0;

        // Shows the option list of a select. When the user chooses an option the host must call
        // on_selected with the updated data; web_page applies it to the document.
        virtual void show_select_popup(
            const litehtml::element::ptr& el, const char* element_id, const litehtml::select_control_data& data,
            const std::function<void(const litehtml::select_control_data&)>& on_selected) = 0;

        // Navigates to the action of a submitted form. The action is already resolved by web_page.
        virtual void submit_form(const litehtml::form_data& data) = 0;

        // Called when a scrollbar thumb drag starts or ends. While the drag is active the host must
        // keep delivering the mouse moves to the page (pointer capture), even when the pointer
        // leaves the widget.
        virtual void set_thumb_drag_active(bool /*active*/) {}

        // Tooltip notifications for the title attribute of the document. show_tooltip() is called
        // once when the pointer enters an element with advisory information; pos is the element's
        // border box in client (viewport) coordinates and text is the title value. close_tooltip()
        // is called when the pointer leaves it.
        virtual void show_tooltip(const litehtml::element::ptr& el, const litehtml::position& pos,
                                  const std::string& text) = 0;
        virtual void close_tooltip(const litehtml::element::ptr& el, const litehtml::position& pos,
                                   const std::string& text) = 0;
    };

    class browser_notify_interface
    {
      public:
        virtual ~browser_notify_interface() = default;

        virtual void redraw()                                        = 0;
        virtual void render()                                        = 0;
        virtual void update_state()                                  = 0;
        virtual void on_set_caption(const std::string& caption_text) = 0;
        virtual void on_page_loaded(uint64_t web_page_id)            = 0;
    };

} // namespace litebrowser

#endif // LITEBROWSER_HTML_HOST_H
