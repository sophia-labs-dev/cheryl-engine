#include <cheryl/generation/hex-region.h>
#include <cheryl/generation/random.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <numbers>
#include <queue>
#include <stdexcept>
#include <utility>

namespace ProcGen {
namespace {
    constexpr double radius=1./std::numbers::sqrt3;
    void cancelled(std::stop_token stop) {
        if (stop.stop_requested()) throw std::runtime_error("Hex region generation cancelled");
    }
    std::int64_t half_floor(std::int64_t value) { return value>=0?value/2:(value-1)/2; }
    std::optional<std::uint32_t> cell_id(const HexRegionGrid& grid,CE::Tilemaps::HexPoint axial) {
        const auto row=static_cast<std::int64_t>(axial.r)-grid.first_row;
        const auto column=static_cast<std::int64_t>(axial.q)+half_floor(axial.r)-grid.first_column;
        if (row<0 || column<0 || row>=grid.rows || column>=grid.columns) return {};
        return static_cast<std::uint32_t>(row*grid.columns+column);
    }
    CE::Tilemaps::HexPoint axial_at(const HexRegionGrid& grid,std::uint32_t cell) {
        const auto row=static_cast<std::int64_t>(grid.first_row)+cell/grid.columns;
        const auto column=static_cast<std::int64_t>(grid.first_column)+cell%grid.columns;
        const auto q=column-half_floor(row);
        if (q<std::numeric_limits<std::int32_t>::min() || q>std::numeric_limits<std::int32_t>::max() ||
            row<std::numeric_limits<std::int32_t>::min() || row>std::numeric_limits<std::int32_t>::max())
            throw std::invalid_argument("Hex region scope exceeds supported axial coordinates");
        return {static_cast<std::int32_t>(q),static_cast<std::int32_t>(row)};
    }
    void valid_grid(const HexRegionGrid& grid) {
        if (static_cast<std::uint64_t>(grid.columns)*grid.rows>hex_region_max_cells ||
            grid.layout.orientation!=CE::Tilemaps::HexOrientation::Pointy ||
            !std::isfinite(grid.layout.radius) || grid.layout.radius<=0 ||
            !std::isfinite(grid.layout.origin.x) || !std::isfinite(grid.layout.origin.y))
            throw std::invalid_argument("Invalid hex region grid");
        if (grid.columns && grid.rows) {
            static_cast<void>(axial_at(grid,0));
            static_cast<void>(axial_at(grid,grid.columns-1));
            static_cast<void>(axial_at(grid,(grid.rows-1)*grid.columns));
            static_cast<void>(axial_at(grid,grid.columns*grid.rows-1));
        }
    }
    std::optional<std::uint32_t> bounded_step(const HexRegionGrid& grid,CE::Tilemaps::HexPoint point,unsigned direction) {
        constexpr std::array<std::array<int,2>,6> steps{{{1,0},{1,-1},{0,-1},{-1,0},{-1,1},{0,1}}};
        const auto q=static_cast<std::int64_t>(point.q)+steps[direction][0];
        const auto r=static_cast<std::int64_t>(point.r)+steps[direction][1];
        if (q<std::numeric_limits<std::int32_t>::min() || q>std::numeric_limits<std::int32_t>::max() ||
            r<std::numeric_limits<std::int32_t>::min() || r>std::numeric_limits<std::int32_t>::max()) return {};
        return cell_id(grid,{static_cast<std::int32_t>(q),static_cast<std::int32_t>(r)});
    }
    std::optional<std::uint32_t> neighbour(const HexRegionMap& map,std::uint32_t cell,unsigned direction) {
        return bounded_step(map.grid,map.cells[cell].axial,direction);
    }
    std::uint64_t axial_hash(CE::Tilemaps::HexPoint point) {
        return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(point.q))<<32) |
            static_cast<std::uint32_t>(point.r);
    }
    double signed_noise(std::uint64_t seed,std::uint64_t index) {
        return static_cast<double>(indexed_random(seed,index)>>11)*0x1.0p-53*2.-1.;
    }
    struct Dimensions {
        std::int32_t first_column,first_row;
        std::uint32_t columns,rows;
        std::uint64_t count() const { return static_cast<std::uint64_t>(columns)*rows; }
    };
    Dimensions dimensions(CE::Math::Bounds2D bounds,std::uint32_t refinement) {
        const auto pitch=1./refinement,stride=1.5*radius/refinement;
        const auto first_column=std::floor((bounds.min_x-.5)/pitch)-1;
        const auto first_row=std::floor((bounds.min_y-radius)/stride)-1;
        const auto last_column=std::ceil((bounds.max_x-.5)/pitch)+1;
        const auto last_row=std::ceil((bounds.max_y-radius)/stride)+1;
        if (first_column<std::numeric_limits<std::int32_t>::min() || first_row<std::numeric_limits<std::int32_t>::min() ||
            last_column>std::numeric_limits<std::int32_t>::max() || last_row>std::numeric_limits<std::int32_t>::max() ||
            last_column-first_column+1>std::numeric_limits<std::uint32_t>::max() ||
            last_row-first_row+1>std::numeric_limits<std::uint32_t>::max())
            throw std::invalid_argument("Hex region scope exceeds supported coordinates");
        return {static_cast<std::int32_t>(first_column),static_cast<std::int32_t>(first_row),
            static_cast<std::uint32_t>(last_column-first_column+1),static_cast<std::uint32_t>(last_row-first_row+1)};
    }
    void valid_map(const HexRegionMap& map) {
        valid_grid(map.grid);
        if (map.cells.size()!=static_cast<std::uint64_t>(map.grid.columns)*map.grid.rows)
            throw std::invalid_argument("Hex region field shape differs from its grid");
        for (std::uint32_t i=0;i<map.cells.size();++i) {
            const auto& cell=map.cells[i];
            if (cell.axial!=axial_at(map.grid,i) || !std::isfinite(cell.elevation) || !std::isfinite(cell.vegetation) || cell.vegetation<0 || cell.vegetation>1 ||
                !std::isfinite(cell.travel_penalty) || cell.travel_penalty<0)
                throw std::invalid_argument("Invalid hex region travel fields");
        }
    }
}

std::optional<std::uint32_t> pick_hex_region(const HexRegionGrid& grid,CE::Math::Point2D point) {
    if (!std::isfinite(point.x) || !std::isfinite(point.y))
        throw std::invalid_argument("Hex region picking requires finite coordinates");
    valid_grid(grid);
    if (!grid.columns || !grid.rows) return {};
    const auto pitch=std::numbers::sqrt3*grid.layout.radius,stride=1.5*grid.layout.radius;
    const CE::Math::Bounds2D bounds{grid.layout.origin.x+(grid.first_column-.5)*pitch,
        grid.layout.origin.y+grid.first_row*stride-grid.layout.radius,
        grid.layout.origin.x+(grid.first_column+static_cast<double>(grid.columns))*pitch,
        grid.layout.origin.y+(grid.first_row+static_cast<double>(grid.rows)-1)*stride+grid.layout.radius};
    if (point.x<bounds.min_x || point.x>bounds.max_x || point.y<bounds.min_y || point.y>bounds.max_y) return {};
    return cell_id(grid,CE::Tilemaps::pick_hex(grid.layout,{point.x,point.y}));
}
std::optional<std::uint32_t> hex_region_neighbour(const HexRegionGrid& grid,std::uint32_t cell,unsigned direction) {
    if (direction>=6) throw std::invalid_argument("Hex region direction must be in [0,6)");
    valid_grid(grid);
    if (cell>=static_cast<std::uint64_t>(grid.columns)*grid.rows)
        throw std::out_of_range("Hex region cell is outside this map");
    return bounded_step(grid,axial_at(grid,cell),direction);
}

HexRegionMap generate_hex_region(const HexRegionInput& input,std::uint32_t refinement,std::stop_token stop) {
    if (refinement<2 || refinement>8) throw std::invalid_argument("Hex region refinement must be in [2,8]");
    cancelled(stop);
    const CE::Tilemaps::HexChart chart(input.columns,input.rows);
    if (input.cells.size()!=static_cast<std::uint64_t>(input.columns)*input.rows ||
        input.cells.size()>hex_region_max_source_cells || input.region==no_hex_region_id ||
        !std::isfinite(input.waterline) || !std::isfinite(input.relief_amplitude) || input.relief_amplitude<0 ||
        !std::isfinite(input.vegetation_amplitude) || input.vegetation_amplitude<0 ||
        !std::isfinite(input.bounds.min_x) || !std::isfinite(input.bounds.min_y) ||
        !std::isfinite(input.bounds.max_x) || !std::isfinite(input.bounds.max_y) ||
        input.bounds.min_x>=input.bounds.max_x || input.bounds.min_y>=input.bounds.max_y)
        throw std::invalid_argument("Hex region inputs must describe a finite source and nonempty scope");
    for (std::size_t i=0;i<input.cells.size();++i) {
        if ((i&4095u)==0) cancelled(stop);
        const auto& cell=input.cells[i];
        if (!std::isfinite(cell.elevation) || !std::isfinite(cell.vegetation) || cell.vegetation<0 || cell.vegetation>1 ||
            !std::isfinite(cell.travel_penalty) || cell.travel_penalty<0)
            throw std::invalid_argument("Invalid hex region source field");
    }
    HexRegionMap result{.region=input.region,.refinement=refinement,.bounds=input.bounds};
    auto shape=dimensions(result.bounds,refinement);
    while (shape.count()>hex_region_max_cells && refinement>2) shape=dimensions(result.bounds,--refinement);
    if (shape.count()>hex_region_max_cells)
        throw std::invalid_argument("Hex region scope exceeds the fine hex budget at refinement 2");
    result.refinement=refinement;
    result.grid={{radius/refinement,{.5,radius},CE::Tilemaps::HexOrientation::Pointy},
        shape.first_column,shape.first_row,shape.columns,shape.rows};
    valid_grid(result.grid);
    result.cells.reserve(static_cast<std::size_t>(shape.count()));
    for (std::uint32_t id=0;id<shape.count();++id) {
        if ((id&4095u)==0) cancelled(stop);
        HexRegionCell cell{.axial=axial_at(result.grid,id)};
        const auto centre=CE::Tilemaps::hex_center(result.grid.layout,cell.axial);
        cell.centre={centre.x,centre.y};
        const auto corners=CE::Tilemaps::hex_corners(result.grid.layout,cell.axial);
        for (unsigned i=0;i<6;++i) cell.corners[i]={corners[i].x,corners[i].y};
        const auto parent=chart.pick(cell.centre);
        if (parent) {
            const auto& source=input.cells[*parent];
            cell.source_cell=*parent; cell.water=source.water;
            cell.region=cell.water?no_hex_region_id:source.region;
            cell.classification=source.classification;
            cell.travel_penalty=source.travel_penalty;
            const auto hash=axial_hash(cell.axial);
            const auto relief=signed_noise(input.seed^0x6b696e67656c6576ULL,hash)*input.relief_amplitude;
            cell.elevation=cell.water?std::min(source.elevation+relief,input.waterline-.01):
                std::max(source.elevation+relief,input.waterline+.01);
            if (!cell.water) cell.vegetation=std::clamp(source.vegetation+
                signed_noise(input.seed^0x6b696e6776656765ULL,hash)*input.vegetation_amplitude,0.,1.);
        } else cell.elevation=input.waterline-1.;
        if (!std::isfinite(cell.elevation)) throw std::invalid_argument("Hex region relief exceeds finite range");
        result.cells.push_back(std::move(cell));
    }
    for (std::uint32_t at=0;at<result.cells.size();++at) {
        if ((at&4095u)==0) cancelled(stop);
        const auto& here=result.cells[at];
        if (here.water || here.region==no_hex_region_id) continue;
        for (unsigned direction=0;direction<6;++direction) {
            const auto next=neighbour(result,at,direction);
            if (!next || *next<=at) continue;
            const auto& there=result.cells[*next];
            if (there.water || there.region==no_hex_region_id || here.region==there.region) continue;
            const auto corner=(6-direction)%6;
            result.borders.push_back({here.region,there.region,here.corners[corner],here.corners[(corner+1)%6]});
        }
    }
    cancelled(stop);
    return result;
}

HexRegionRouting route_hex_region(const HexRegionMap& map,std::uint32_t start,bool cross_regions,
    std::span<const HexRegionTransition> transitions,HexRegionTravel travel,std::stop_token stop) {
    cancelled(stop);
    valid_map(map);
    if (start>=map.cells.size()) throw std::out_of_range("Hex region route start is outside this map");
    if (map.cells[start].water || map.cells[start].region==no_hex_region_id ||
        (!cross_regions && map.cells[start].region!=map.region))
        throw std::invalid_argument("Hex region route start is excluded");
    if (!std::isfinite(travel.base) || travel.base<=0 || !std::isfinite(travel.elevation) || travel.elevation<0 ||
        !std::isfinite(travel.vegetation) || travel.vegetation<0 || !std::isfinite(travel.region_change) || travel.region_change<0 ||
        transitions.size()>map.borders.size())
        throw std::invalid_argument("Invalid hex region route costs");
    std::map<std::pair<std::uint32_t,std::uint32_t>,double> overrides;
    for (const auto& transition:transitions) {
        if (transition.first==transition.second || transition.first==no_hex_region_id || transition.second==no_hex_region_id ||
            !std::isfinite(transition.cost) || transition.cost<0 ||
            !overrides.emplace(std::minmax(transition.first,transition.second),transition.cost).second)
            throw std::invalid_argument("Invalid hex region transition override");
    }
    HexRegionRouting result{std::vector<std::uint32_t>(map.cells.size(),no_hex_region_id),
        std::vector<double>(map.cells.size(),std::numeric_limits<double>::infinity()),start};
    using Pending=std::pair<double,std::uint32_t>;
    std::priority_queue<Pending,std::vector<Pending>,std::greater<>> queue;
    result.parent[start]=start; result.cost[start]=0; queue.emplace(0,start);
    std::size_t processed=0;
    while (!queue.empty()) {
        const auto [cost,at]=queue.top(); queue.pop();
        if (cost!=result.cost[at]) continue;
        if ((++processed&4095u)==0) cancelled(stop);
        const auto& here=map.cells[at];
        for (unsigned direction=0;direction<6;++direction) {
            const auto next=neighbour(map,at,direction);
            if (!next) continue;
            const auto& there=map.cells[*next];
            if (there.water || there.region==no_hex_region_id || (!cross_regions && there.region!=map.region)) continue;
            const auto slope=std::abs(there.elevation-here.elevation)*travel.elevation;
            const auto forest=there.vegetation*travel.vegetation;
            double frontier=0;
            if (here.region!=there.region) {
                const auto override=overrides.find(std::minmax(here.region,there.region));
                frontier=override==overrides.end()?travel.region_change:override->second;
            }
            const auto candidate=cost+travel.base+slope+forest+there.travel_penalty+frontier;
            if (!std::isfinite(candidate)) throw std::invalid_argument("Hex region route cost overflow");
            if (candidate>=result.cost[*next]) continue;
            result.cost[*next]=candidate; result.parent[*next]=at;
            queue.emplace(candidate,*next);
        }
    }
    cancelled(stop);
    return result;
}

HexRegionPath trace_hex_region_route(const HexRegionMap& map,const HexRegionRouting& tree,
    std::uint32_t destination,std::size_t maximum_cells) {
    if (tree.parent.size()!=map.cells.size() || tree.cost.size()!=map.cells.size() || tree.start>=map.cells.size())
        throw std::invalid_argument("Hex region route witness shape mismatch");
    if (destination>=map.cells.size()) throw std::out_of_range("Hex region route destination is outside this map");
    HexRegionPath result;
    if (tree.parent[destination]==no_hex_region_id) return result;
    maximum_cells=std::min(maximum_cells,hex_region_max_route_cells);
    for (auto at=destination;;at=tree.parent[at]) {
        if (result.cells.size()>=maximum_cells || result.cells.size()>=map.cells.size())
            throw std::runtime_error("Hex region route output budget exceeded or witness cyclic");
        if (at>=map.cells.size() || map.cells[at].water || map.cells[at].region==no_hex_region_id || !std::isfinite(tree.cost[at]))
            throw std::invalid_argument("Invalid hex region route witness");
        result.cells.push_back(at);
        if (at==tree.start) {
            if (tree.parent[at]!=at || tree.cost[at]!=0) throw std::invalid_argument("Invalid hex region route root");
            break;
        }
        const auto parent=tree.parent[at];
        if (parent>=map.cells.size() ||
            CE::Tilemaps::hex_distance(map.cells[at].axial,map.cells[parent].axial)!=1 ||
            tree.cost[parent]>tree.cost[at])
            throw std::invalid_argument("Invalid hex region route predecessor");
    }
    std::ranges::reverse(result.cells);
    result.geometry.reserve(result.cells.size());
    for (auto cell:result.cells) result.geometry.push_back(map.cells[cell].centre);
    return result;
}
}
