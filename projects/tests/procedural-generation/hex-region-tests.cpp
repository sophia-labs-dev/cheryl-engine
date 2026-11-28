#include <cheryl/generation/hex-region.h>
#include <cheryl/maps/globe-grid.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
    void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
    template<class Exception,class Operation> void rejects(Operation&& operation,const char* message) {
        try { operation(); } catch (const Exception&) { return; }
        throw std::runtime_error(message);
    }
    void charts() {
        const CE::Tilemaps::HexChart chart(9,5);
        for (std::uint32_t cell=0;cell<45;++cell) {
            auto point=chart.centre(cell);
            check(chart.pick(point)==cell,"chart centre identity");
            point.x-=36;
            check(chart.pick(point,true)==cell,"chart wrapped identity");
            check(!chart.pick(point),"finite chart exterior");
        }
        check(chart.chart_bounds(0,0,8,4)==chart.bounds(),"inclusive chart scope");
        check(chart.chart_bounds(CE::Math::Bounds2D{0,0,9,5})==chart.bounds(),"edge chart scope");
        const CE::Tilemaps::GlobeGrid globe(2);
        check(globe.cells().size()==162,"globe subdivision count");
        for (const auto& cell:globe.cells()) {
            check(globe.nearest(cell.centre)==cell.id,"globe centre identity");
            for (const auto other:cell.neighbours)
                check(std::ranges::find(globe.cell(other).neighbours,cell.id)!=globe.cell(other).neighbours.end(),"globe reciprocal topology");
        }
    }
    void extreme_neighbours() {
        using namespace ProcGen;
        HexRegionGrid grid;
        grid.columns=1; grid.rows=1;
        grid.first_column=INT32_MAX;
        for (unsigned direction=0;direction<6;++direction)
            check(!hex_region_neighbour(grid,0,direction),"outward maximum-q neighbor threw or escaped");
        HexRegionMap map; map.region=7; map.grid=grid;
        HexRegionCell cell; cell.axial={INT32_MAX,0}; cell.region=7; cell.water=false;
        map.cells.push_back(cell);
        check(trace_hex_region_route(map,route_hex_region(map,0,false),0).cells==std::vector<std::uint32_t>{0},
            "routing outward maximum-q neighbors escaped bounded grid");
        grid.first_column=0; grid.first_row=INT32_MAX;
        for (unsigned direction=0;direction<6;++direction)
            check(!hex_region_neighbour(grid,0,direction),"outward maximum-r neighbor threw or escaped");
        grid.first_row=0; grid.first_column=INT32_MIN;
        for (unsigned direction=0;direction<6;++direction)
            check(!hex_region_neighbour(grid,0,direction),"outward minimum-q neighbor threw or escaped");
        grid.first_column=INT32_MAX; grid.first_row=INT32_MIN;
        rejects<std::invalid_argument>([&] { static_cast<void>(hex_region_neighbour(grid,0,0)); },
            "malformed unrepresentable axial descriptor admitted");
    }
    void rounded_costs() {
        using namespace ProcGen;
        HexRegionMap map;
        map.region=7;
        map.grid.columns=3; map.grid.rows=1;
        for (std::int32_t i=0;i<3;++i) {
            HexRegionCell cell;
            cell.axial={i,0}; cell.centre={static_cast<double>(i),0};
            cell.region=7; cell.water=false;
            cell.travel_penalty=i==1?1e20:0;
            map.cells.push_back(cell);
        }
        const auto tree=route_hex_region(map,0,false);
        check(tree.cost[1]==tree.cost[2],"large penalty fixture did not produce rounded equal costs");
        check(trace_hex_region_route(map,tree,2).cells==std::vector<std::uint32_t>{0,1,2},
            "rounded equal cost path was rejected");
        auto cycle=tree; cycle.parent[1]=2;
        rejects<std::runtime_error>([&] { static_cast<void>(trace_hex_region_route(map,cycle,2)); },
            "malformed equal cost cycle escaped bounded tracing");
    }
    void regions() {
        using namespace ProcGen;
        const CE::Tilemaps::HexChart chart(9,5);
        std::vector<HexRegionSourceCell> source(45);
        for (std::uint32_t cell=0;cell<45;++cell) {
            auto& field=source[cell];
            field.region=cell%9<4?17u:93u;
            field.classification=301;
            field.elevation=10+static_cast<double>(cell/9);
            field.vegetation=.4;
            field.travel_penalty=.2;
            field.water=cell==22;
        }
        HexRegionInput input{.columns=9,.rows=5,.region=17,.seed=27,.waterline=0,
            .bounds=chart.bounds(),.cells=source};
        const auto map=generate_hex_region(input,4);
        const auto replay=generate_hex_region(input,4);
        check(map.cells==replay.cells && map.borders==replay.borders,"hex region deterministic replay");
        check(!map.borders.empty() && map.cells.size()<=hex_region_max_cells,"hex region bounds/borders");
        for (std::uint32_t cell=0;cell<map.cells.size();++cell) {
            const auto& detail=map.cells[cell];
            check(map.pick(detail.centre)==cell,"fine centre identity");
            const auto parent=chart.pick(detail.centre);
            check(parent.has_value()==(detail.source_cell!=no_hex_region_id),"source mapping presence");
            if (parent) {
                check(*parent==detail.source_cell && detail.water==source[*parent].water,"source water provenance");
                check(detail.region==(detail.water?no_hex_region_id:source[*parent].region),"opaque region provenance");
                check(detail.classification==301,"opaque classification provenance");
            }
            for (unsigned direction=0;direction<6;++direction) {
                const auto next=map.neighbour(cell,direction);
                if (next) check(map.neighbour(*next,(direction+3)%6)==cell,"fine reciprocal adjacency");
            }
        }
        const auto start=map.pick(chart.centre(20)).value(),destination=map.pick(chart.centre(24)).value();
        const std::array<HexRegionTransition,1> crossing{{{17,93,.35}}};
        const auto own=route_hex_region(map,start,false,crossing);
        check(trace_hex_region_route(map,own,destination).cells.empty(),"local routing crossed a region");
        const auto all=route_hex_region(map,start,true,crossing);
        const auto path=trace_hex_region_route(map,all,destination);
        check(!path.cells.empty() && path.cells.front()==start && path.cells.back()==destination,"cross region endpoints");
        check(path.cells.size()==path.geometry.size(),"route geometry count");
        for (std::size_t i=0;i<path.cells.size();++i) {
            check(!map.cells[path.cells[i]].water && path.geometry[i]==map.cells[path.cells[i]].centre,"route crossed excluded water");
            if (i) check(CE::Tilemaps::hex_distance(map.cells[path.cells[i-1]].axial,map.cells[path.cells[i]].axial)==1,"route skipped an edge");
        }
        rejects<std::runtime_error>([&] { static_cast<void>(trace_hex_region_route(map,all,destination,0)); },"route output cap ignored");
        auto broken=all;
        broken.parent[destination]=UINT32_MAX;
        check(trace_hex_region_route(map,broken,destination).cells.empty(),"unreachable witness");
        broken=all; broken.parent[destination]=destination;
        rejects<std::invalid_argument>([&] { static_cast<void>(trace_hex_region_route(map,broken,destination)); },"cyclic predecessor admitted");
        const std::array<HexRegionTransition,2> duplicate{{{17,93,1},{93,17,2}}};
        rejects<std::invalid_argument>([&] { static_cast<void>(route_hex_region(map,start,true,duplicate)); },"duplicate transition pair admitted");
        std::stop_source stopped; stopped.request_stop();
        rejects<std::runtime_error>([&] { static_cast<void>(generate_hex_region(input,4,stopped.get_token())); },"cancelled refinement published");
        rejects<std::runtime_error>([&] { static_cast<void>(route_hex_region(map,start,true,crossing,{},stopped.get_token())); },"cancelled routing published");
        source.front().elevation=std::numeric_limits<double>::quiet_NaN();
        rejects<std::invalid_argument>([&] { static_cast<void>(generate_hex_region(input)); },"nonfinite source admitted");
        check(std::isfinite(map.cells.front().elevation),"result borrowed source fields");
        source.front().elevation=10;
        auto invalid=input; invalid.bounds.max_x=std::numeric_limits<double>::max();
        rejects<std::invalid_argument>([&] { static_cast<void>(generate_hex_region(invalid)); },"unrepresentable scope admitted");
    }
}
int main() {
    try { charts(); regions(); rounded_costs(); extreme_neighbours(); std::cout<<"Engine hex chart, globe and region tests passed\n"; }
    catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
