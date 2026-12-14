#ifndef LITEHTML_CLIPPING_H
#define LITEHTML_CLIPPING_H

#include "borders.h"
#include "types.h"
#include <functional>

namespace litehtml
{

    // A non-owning, one-way linked list of clipping regions. Every node describes one clipped area in
    // document coordinates (the parameters document_container used to receive through set_clip) and
    // the number of container transforms that were active when the region was established. A
    // container that implements push_transform can apply every region in the coordinate space it had
    // at that depth, so a clip region is not distorted by a transformed descendant.
    // Nodes are created on the stack while drawing and are only valid for the duration of the draw
    // call that passes them to the container; a parent node must outlive its children.
    class clipping
    {
        position        m_pos{};
        border_radiuses m_bdr_radius{};
        int             m_transform_depth = 0;
        const clipping* m_parent          = nullptr;
        bool            m_clip_x          = true;
        bool            m_clip_y          = true;

      public:
        using apply_func_t = std::function<void(const clipping&)>;

        clipping() = default;
        explicit clipping(const position& pos, const border_radiuses& bdr_radius, const clipping* parent = nullptr,
                          bool clip_x = true, bool clip_y = true, int transform_depth = 0) noexcept :
            m_pos(pos),
            m_bdr_radius(bdr_radius),
            m_transform_depth(transform_depth),
            m_parent(parent),
            m_clip_x(clip_x),
            m_clip_y(clip_y)
        {
        }

        const position& pos() const noexcept
        {
            return m_pos;
        }
        const border_radiuses& radius() const noexcept
        {
            return m_bdr_radius;
        }
        int transform_depth() const noexcept
        {
            return m_transform_depth;
        }
        const clipping* parent() const noexcept
        {
            return m_parent;
        }
        bool clips_x() const noexcept
        {
            return m_clip_x;
        }
        bool clips_y() const noexcept
        {
            return m_clip_y;
        }

        // Calls func for every clipping region, innermost first.
        void apply(const apply_func_t& func) const
        {
            for(auto current = this; current; current = current->m_parent)
            {
                func(*current);
            }
        }

        // Null-safe variant of apply().
        static void apply(const clipping* clip, const apply_func_t& func)
        {
            if(clip)
            {
                clip->apply(func);
            }
        }
    };

} // namespace litehtml

#endif // LITEHTML_CLIPPING_H
