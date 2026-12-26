#ifndef LITEHTML_EL_DETAILS_H
#define LITEHTML_EL_DETAILS_H

#include "html_tag.h"

namespace litehtml
{
    class el_details : public html_tag
    {
      public:
        explicit el_details(const std::shared_ptr<document>& doc);

        bool is_open() const;
        void set_open(bool open);

        std::string dump_get_name() override;
    };
} // namespace litehtml

#endif // LITEHTML_EL_DETAILS_H
