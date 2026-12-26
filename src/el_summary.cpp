#include "el_summary.h"
#include "document.h"
#include "el_details.h"

namespace litehtml
{
    el_summary::el_summary(const std::shared_ptr<document>& doc) :
        html_tag(doc)
    {
    }

    void el_summary::on_click()
    {
        if(!is_inert())
        {
            const auto details_el = parent();
            if(details_el && details_el->tag() == _details_)
            {
                const auto self = shared_from_this();
                for(const auto& child : details_el->children())
                {
                    if(child->tag() == _summary_)
                    {
                        if(child == self)
                        {
                            if(const auto details = std::dynamic_pointer_cast<el_details>(details_el))
                            {
                                details->set_open(!details->is_open());
                            } else if(details_el->get_attr("open"))
                            {
                                details_el->remove_attr("open");
                            } else
                            {
                                details_el->set_attr("open", "");
                            }
                        }
                        break;
                    }
                }
            }
        }
        html_tag::on_click();
    }

    std::string el_summary::dump_get_name()
    {
        return "summary";
    }
} // namespace litehtml
