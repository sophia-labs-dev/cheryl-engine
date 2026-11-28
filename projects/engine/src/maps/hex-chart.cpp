#include <cheryl/maps/hex-chart.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace CE::Tilemaps {
namespace {
    constexpr double radius = 1. / std::numbers::sqrt3;
    constexpr double row_stride = 1.5 * radius;

    std::int64_t wrap_column(const std::int64_t column, const std::uint32_t width) noexcept {
        const auto remainder=column%static_cast<std::int64_t>(width);
        return remainder<0 ? remainder+width : remainder;
    }

    CE::Math::Bounds2D enclosing(const std::uint32_t first_column, const std::uint32_t first_row,
        const std::uint32_t last_column, const std::uint32_t last_row) noexcept {
        const auto multiple_rows=first_row!=last_row;
        const auto min_shift=multiple_rows || first_row%2==0 ? 0. : .5;
        const auto max_shift=multiple_rows || first_row%2!=0 ? .5 : 0.;
        return {first_column+min_shift,first_row*row_stride,
            last_column+1.+max_shift,last_row*row_stride+2.*radius};
    }
}

HexChart::HexChart(const std::uint32_t columns, const std::uint32_t rows)
    : columns_(columns), rows_(rows),
      layout_{radius,{.5,radius},CE::Tilemaps::HexOrientation::Pointy} {
    constexpr auto axial_limit=static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max());
    if (columns==0 || rows==0 || columns>axial_limit || rows>axial_limit ||
        static_cast<std::uint64_t>(columns)*rows>std::numeric_limits<std::uint32_t>::max())
        throw std::invalid_argument("Hex world chart needs nonzero int32 axes and uint32 source cell IDs");
}

CE::Tilemaps::HexPoint HexChart::axial(const std::uint32_t source) const {
    if (static_cast<std::uint64_t>(source)>=static_cast<std::uint64_t>(columns_)*rows_)
        throw std::out_of_range("Hex world chart source cell is outside the world");
    const auto row=source/columns_, column=source%columns_;
    return {static_cast<std::int32_t>(column)-static_cast<std::int32_t>(row/2),
        static_cast<std::int32_t>(row)};
}

CE::Math::Point2D HexChart::centre(const std::uint32_t source) const {
    const auto point=CE::Tilemaps::hex_center(layout_,axial(source));
    return {point.x,point.y};
}

std::array<CE::Math::Point2D,6> HexChart::corners(const std::uint32_t source) const {
    const auto points=CE::Tilemaps::hex_corners(layout_,axial(source));
    std::array<CE::Math::Point2D,6> result{};
    for (std::size_t i=0;i<points.size();++i) result[i]={points[i].x,points[i].y};
    return result;
}

std::optional<std::uint32_t> HexChart::cell(const CE::Tilemaps::HexPoint point,
    const bool wrap_longitude) const noexcept {
    const auto row=static_cast<std::int64_t>(point.r);
    if (row<0 || row>=rows_) return {};
    auto column=static_cast<std::int64_t>(point.q)+row/2;
    if (wrap_longitude) column=wrap_column(column,columns_);
    else if (column<0 || column>=columns_) return {};
    return static_cast<std::uint32_t>(row*columns_+column);
}

std::optional<std::uint32_t> HexChart::pick(CE::Math::Point2D point,
    const bool wrap_longitude) const {
    if (!std::isfinite(point.x) || !std::isfinite(point.y))
        throw std::invalid_argument("Hex world chart pick requires finite coordinates");
    const auto chart=bounds();
    if (point.y<chart.min_y || point.y>chart.max_y) return {};
    if (wrap_longitude) {
        point.x=std::fmod(point.x,static_cast<double>(columns_));
        if (point.x<0) point.x+=columns_;
    } else if (point.x<chart.min_x || point.x>chart.max_x) return {};
    return cell(CE::Tilemaps::pick_hex(layout_,{point.x,point.y}),wrap_longitude);
}

std::optional<std::uint32_t> HexChart::neighbour(const std::uint32_t source,
    const std::uint32_t direction, const bool wrap_longitude) const {
    if (direction>=6) throw std::invalid_argument("Hex world chart neighbour direction must be in [0,6)");
    return cell(CE::Tilemaps::hex_neighbor(axial(source),direction),wrap_longitude);
}

CE::Math::Bounds2D HexChart::bounds() const noexcept {
    return enclosing(0,0,columns_-1,rows_-1);
}

CE::Math::Bounds2D HexChart::chart_bounds(const std::uint32_t min_x, const std::uint32_t min_y,
    const std::uint32_t max_x, const std::uint32_t max_y) const {
    if (min_x>max_x || min_y>max_y ||
        max_x>=columns_ || max_y>=rows_)
        throw std::out_of_range("Hex world chart scope is outside the source world");
    return enclosing(min_x,min_y,max_x,max_y);
}

CE::Math::Bounds2D HexChart::chart_bounds(const CE::Math::Bounds2D source) const {
    if (!std::isfinite(source.min_x) || !std::isfinite(source.min_y) ||
        !std::isfinite(source.max_x) || !std::isfinite(source.max_y) ||
        source.min_x>source.max_x || source.min_y>source.max_y)
        throw std::invalid_argument("Hex world chart scope requires finite ordered source bounds");
    const auto left=std::clamp(source.min_x,0.,static_cast<double>(columns_));
    const auto top=std::clamp(source.min_y,0.,static_cast<double>(rows_));
    const auto right=std::clamp(source.max_x,0.,static_cast<double>(columns_));
    const auto bottom=std::clamp(source.max_y,0.,static_cast<double>(rows_));
    if (left>=right || top>=bottom) return {};
    return enclosing(static_cast<std::uint32_t>(std::floor(left)),
        static_cast<std::uint32_t>(std::floor(top)),
        static_cast<std::uint32_t>(std::ceil(right)-1.),
        static_cast<std::uint32_t>(std::ceil(bottom)-1.));
}

}
