#ifndef LITEHTML_TRANSFORM_H
#define LITEHTML_TRANSFORM_H

#include <vector>

#include "css_length.h"

namespace litehtml
{
    enum transform_func_type
    {
        transform_translate,
        transform_rotate,
        transform_scale,
        transform_skew,
        transform_matrix_op,
    };

    // One 2D CSS transform function (https://drafts.csswg.org/css-transforms-1/).
    struct transform_op
    {
        transform_func_type type = transform_translate;
        css_length          tx{0};
        css_length          ty{0};
        // Radians for rotate/skew (a=ax, b=ay), scale factors (a=sx, b=sy),
        // or 6 affine matrix entries (a, b, c, d, e, f) for matrix().
        double a = 1.0;
        double b = 0.0;
        double c = 0.0;
        double d = 1.0;
        double e = 0.0;
        double f = 0.0;
    };
    using transform_vector = std::vector<transform_op>;

    // Composed 2D affine matrix in Cairo/CSS convention:
    //   x' = xx * x + xy * y + x0
    //   y' = yx * x + yy * y + y0
    struct transform_matrix
    {
        double xx = 1.0;
        double yx = 0.0;
        double xy = 0.0;
        double yy = 1.0;
        double x0 = 0.0;
        double y0 = 0.0;
    };

    // Matrix composition: the result maps a point through m2 and then through m1.
    inline transform_matrix transform_multiply(const transform_matrix& m1, const transform_matrix& m2) noexcept
    {
        transform_matrix ret;
        ret.xx = m1.xx * m2.xx + m1.xy * m2.yx;
        ret.yx = m1.yx * m2.xx + m1.yy * m2.yx;
        ret.xy = m1.xx * m2.xy + m1.xy * m2.yy;
        ret.yy = m1.yx * m2.xy + m1.yy * m2.yy;
        ret.x0 = m1.xx * m2.x0 + m1.xy * m2.y0 + m1.x0;
        ret.y0 = m1.yx * m2.x0 + m1.yy * m2.y0 + m1.y0;
        return ret;
    }
} // namespace litehtml

#endif // LITEHTML_TRANSFORM_H
