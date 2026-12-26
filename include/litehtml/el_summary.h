#ifndef LITEHTML_EL_SUMMARY_H
#define LITEHTML_EL_SUMMARY_H

#include "html_tag.h"

namespace litehtml
{
    class el_summary : public html_tag
    {
      public:
        explicit el_summary(const std::shared_ptr<document>& doc);

        void on_click() override;

        std::string dump_get_name() override;
    };
} // namespace litehtml

#endif // LITEHTML_EL_SUMMARY_H
