#include "el_details.h"
#include "document.h"

namespace litehtml
{
    el_details::el_details(const std::shared_ptr<document>& doc) :
        html_tag(doc)
    {
    }

    bool el_details::is_open() const
    {
        return get_attr("open") != nullptr;
    }

    void el_details::set_open(bool open)
    {
        if(open)
        {
            set_attr("open", "");
        } else
        {
            remove_attr("open");
        }
    }

    std::string el_details::dump_get_name()
    {
        return "details";
    }
} // namespace litehtml
