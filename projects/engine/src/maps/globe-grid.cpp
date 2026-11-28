#include <cheryl/maps/globe-grid.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace CE::Tilemaps {
namespace {
    using Triangle=std::array<GlobeCellId,3>;
    constexpr double pi=std::numbers::pi;

    GlobePoint add(const GlobePoint a,const GlobePoint b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
    GlobePoint subtract(const GlobePoint a,const GlobePoint b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
    double dot(const GlobePoint a,const GlobePoint b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
    GlobePoint cross(const GlobePoint a,const GlobePoint b) {
        return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
    }
    GlobePoint unit(GlobePoint point) {
        if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
            throw std::invalid_argument("Globe directions must be finite");
        const auto scale=std::max({std::abs(point.x),std::abs(point.y),std::abs(point.z)});
        if (scale==0) throw std::invalid_argument("A globe direction cannot be zero");
        point={point.x/scale,point.y/scale,point.z/scale};
        const auto length=std::sqrt(dot(point,point));
        return {point.x/length,point.y/length,point.z/length};
    }
    std::uint64_t edge_key(const GlobeCellId a,const GlobeCellId b) {
        return (static_cast<std::uint64_t>(std::min(a,b))<<32)|std::max(a,b);
    }
}

GlobeGrid::GlobeGrid(const std::uint32_t subdivision):subdivision_(subdivision) {
    if (subdivision>max_subdivision) throw std::invalid_argument("Globe subdivision must be in [0, 5]");
    const auto phi=(1.+std::sqrt(5.))*.5;
    std::vector<GlobePoint> vertices{{-1,phi,0},{1,phi,0},{-1,-phi,0},{1,-phi,0},
        {0,-1,phi},{0,1,phi},{0,-1,-phi},{0,1,-phi},{phi,0,-1},{phi,0,1},{-phi,0,-1},{-phi,0,1}};
    for (auto& vertex:vertices) vertex=unit(vertex);
    std::vector<Triangle> faces{{0,11,5},{0,5,1},{0,1,7},{0,7,10},{0,10,11},
        {1,5,9},{5,11,4},{11,10,2},{10,7,6},{7,1,8},
        {3,9,4},{3,4,2},{3,2,6},{3,6,8},{3,8,9},
        {4,9,5},{2,4,11},{6,2,10},{8,6,7},{9,8,1}};
    for (std::uint32_t level=0;level<subdivision;++level) {
        std::unordered_map<std::uint64_t,GlobeCellId> midpoints;
        midpoints.reserve(faces.size()*3/2);
        const auto midpoint=[&](const GlobeCellId a,const GlobeCellId b) {
            const auto key=edge_key(a,b);
            if (const auto found=midpoints.find(key);found!=midpoints.end()) return found->second;
            const auto id=static_cast<GlobeCellId>(vertices.size());
            vertices.push_back(unit(add(vertices[a],vertices[b])));
            midpoints.emplace(key,id);
            return id;
        };
        std::vector<Triangle> next;
        next.reserve(faces.size()*4);
        for (const auto face:faces) {
            const auto ab=midpoint(face[0],face[1]),bc=midpoint(face[1],face[2]),ca=midpoint(face[2],face[0]);
            next.push_back({face[0],ab,ca});
            next.push_back({face[1],bc,ab});
            next.push_back({face[2],ca,bc});
            next.push_back({ab,bc,ca});
        }
        faces=std::move(next);
    }
    std::vector<GlobePoint> dual_vertices;
    dual_vertices.reserve(faces.size());
    std::vector<std::vector<std::uint32_t>> incident(vertices.size());
    for (std::uint32_t i=0;i<faces.size();++i) {
        const auto face=faces[i];
        auto normal=unit(cross(subtract(vertices[face[1]],vertices[face[0]]),subtract(vertices[face[2]],vertices[face[0]])));
        if (dot(normal,vertices[face[0]])<0) normal={-normal.x,-normal.y,-normal.z};
        dual_vertices.push_back(normal);
        for (const auto vertex:face) incident[vertex].push_back(i);
    }
    cells_.reserve(vertices.size());
    for (GlobeCellId id=0;id<vertices.size();++id) {
        const auto centre=vertices[id];
        const auto reference=std::abs(centre.y)<.9 ? GlobePoint{0,1,0} : GlobePoint{1,0,0};
        const auto east=unit(cross(reference,centre)),north=cross(centre,east);
        const auto angle=[&](const auto face) {
            return std::atan2(dot(dual_vertices[face],north),dot(dual_vertices[face],east));
        };
        auto& around=incident[id];
        std::ranges::sort(around,[&](const auto a,const auto b) {
            const auto first=angle(a),second=angle(b);
            return first==second ? a<b : first<second;
        });
        GlobeCell cell{.id=id,.centre=centre,.corners={},.neighbours={}};
        cell.corners.reserve(around.size());
        cell.neighbours.reserve(around.size());
        for (std::size_t edge=0;edge<around.size();++edge) {
            const auto a=around[edge],b=around[(edge+1)%around.size()];
            cell.corners.push_back(dual_vertices[a]);
            auto neighbour=std::numeric_limits<GlobeCellId>::max();
            for (const auto candidate:faces[a]) if (candidate!=id && std::ranges::find(faces[b],candidate)!=faces[b].end()) {
                if (neighbour!=std::numeric_limits<GlobeCellId>::max()) throw std::logic_error("Invalid globe dual edge");
                neighbour=candidate;
            }
            if (neighbour==std::numeric_limits<GlobeCellId>::max()) throw std::logic_error("Disconnected globe dual edge");
            cell.neighbours.push_back(neighbour);
        }
        if (cell.neighbours.size()!=5 && cell.neighbours.size()!=6) throw std::logic_error("Invalid globe cell degree");
        cells_.push_back(std::move(cell));
    }
}

const GlobeCell& GlobeGrid::cell(const GlobeCellId id) const { return cells_.at(id); }

GlobeCellId GlobeGrid::nearest(const GlobePoint direction) const {
    const auto point=unit(direction);
    auto best=-std::numeric_limits<double>::infinity();
    GlobeCellId found=0;
    for (const auto& cell:cells_) {
        const auto alignment=dot(point,cell.centre);
        if (alignment>best) { best=alignment; found=cell.id; }
    }
    return found;
}

GlobePoint globe_direction(const double latitude_degrees,const double longitude_degrees) {
    if (!std::isfinite(latitude_degrees) || !std::isfinite(longitude_degrees) || latitude_degrees < -90 || latitude_degrees > 90)
        throw std::invalid_argument("Globe latitude must be in [-90, 90] and longitude finite");
    auto longitude=std::remainder(longitude_degrees,360.);
    if (longitude>=180) longitude-=360;
    const auto latitude=latitude_degrees*pi/180.,angle=longitude*pi/180.;
    const auto radius=std::cos(latitude);
    return unit({radius*std::cos(angle),std::sin(latitude),radius*std::sin(angle)});
}

GlobeLatLon globe_lat_lon(const GlobePoint direction) {
    const auto point=unit(direction);
    auto longitude=std::atan2(point.z,point.x)*180./pi;
    if (longitude>=180) longitude-=360;
    return {std::asin(std::clamp(point.y,-1.,1.))*180./pi,longitude};
}

GlobeRasterCell globe_raster_cell(const GlobePoint direction,const std::uint32_t width,const std::uint32_t height) {
    if (!width || !height) throw std::invalid_argument("Globe source raster dimensions must be positive");
    const auto point=globe_lat_lon(direction);
    const auto u=(point.longitude_degrees+180.)/360.;
    const auto v=(90.-point.latitude_degrees)/180.;
    const auto column=static_cast<std::uint32_t>(std::min(std::floor(u*width),width-1.));
    const auto row=static_cast<std::uint32_t>(std::min(std::floor(v*height),height-1.));
    return {column,row,static_cast<std::uint64_t>(row)*width+column};
}

}
