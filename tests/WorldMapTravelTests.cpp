#include "game/field/WorldMapTravel.h"
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
using cyberpunk::field::WorldMapTravel;
void check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
int main(int argc, char** argv) {
    try {
        check(argc==2,"Expected encounter config");
        std::ifstream file(argv[1]);
        const auto config=nlohmann::json::parse(file);
        std::vector<WorldMapTravel::ExitEdge> edges;
        for (const auto& e : config.at("exit_boundary").at("edges"))
            edges.push_back({{e[0][0],e[0][1]},{e[1][0],e[1][1]}});
        check(edges.size()==4,"Expected the four retail exit edges");
        WorldMapTravel map(edges);
        check(!map.tryLeave({0,8},{0,9.61f}),"South exit triggered before the source wall");
        check(map.tryLeave({0,9.61f},{0,9.62f}),"South source wall did not trigger");
        check(std::abs(map.state()["crossing"][1].get<float>()-9.61586533f)<.00001f,"Wrong south crossing");
        check(!map.tryLeave({0,8},{0,20}),"Travel reentered");
        const auto frozen=map.state();
        for(int i=0;i<60;++i) check(!map.tick(true,false,false),"Paused travel returned");
        check(map.state()==frozen,"Pause advanced travel");
        for(int i=0;i<120;++i) check(!map.tick(true,false,true),"Held entry confirm returned");
        check(map.mapVisible() && map.fade()==0,"Map must await fresh confirmation");
        check(map.state()["destinations"]==nlohmann::json{"outskirt-stand"},"Unexpected destination");
        map.tick(false,false,true); map.tick(true,false,false);
        for(int i=0;i<40;++i) check(!map.tick(true,false,true),"Resume accepted held button");
        check(map.phase()==WorldMapTravel::Phase::Map,"Held resume changed screen");
        map.tick(false,false,true); map.tick(true,false,true);
        int arrivals=0;
        for(int i=0;i<100;++i) arrivals+=map.tick(true,false,true)?1:0;
        check(arrivals==1 && !map.active(),"Travel must return once and finish");
        check(!map.tryLeave({.1f,8},{.1f,8}),"Safe arrival reopened map");
        check(map.tryLeave({18.61f,4},{18.63f,4}),"East source wall did not trigger");
        for(int i=0;i<60;++i) map.tick(false,false,true);
        map.tick(false,true,true);
        arrivals=0; for(int i=0;i<80;++i) arrivals+=map.tick(false,true,true)?1:0;
        check(arrivals==1 && !map.active() && map.state()["visits"]==2,"Cancel/second return failed");
        check(map.tryLeave({-13,0},{-13.03f,0}),"West source wall did not trigger");
        map.reset();
        check(map.tryLeave({-11.7f,7},{-12,7}),"Southwest chamfer did not trigger");
        map.reset();
        check(!map.tryLeave({-13,-4},{-14,-4}),"Invented a west wall beyond the source segment");
        check(!map.tryLeave({18.6f,-1},{19,-1}),"Invented an east wall beyond the source segment");
        check(!map.tryLeave({0,-3},{0,-30}),"Invented a north exit");
        check(!map.tryLeave({0,9},{15,9}),"Parallel movement crossed a wall");
        check(!map.tryLeave({0,0},{0,0}),"Stationary player crossed a wall");
        check(map.tryLeave({0,0},{0,100}),"Fast movement tunneled through exit");
        map.reset();
        check(map.tryLeave({-12,8},edges[1].to),"Shared corner crossing missed");
        map.reset(); check(!map.active() && map.state()["crossed_edge"]==-1,"Reset left stale travel");
        const float nan=std::numeric_limits<float>::quiet_NaN();
        check(!map.tryLeave({0,0},{nan,0}),"Non-finite movement accepted");
        for (const auto& invalid : std::vector<std::vector<WorldMapTravel::ExitEdge>>{
                 {}, {{{0,0},{0,0}}}, {{{0,0},{nan,1}}}}) {
            bool rejected=false;
            try { WorldMapTravel bad(invalid); } catch(const std::runtime_error&) { rejected=true; }
            check(rejected,"Invalid exit edges accepted");
        }
        std::cout << "PASS retail exit edges, swept crossings, modal input, pause and repeated return\n";
        return 0;
    } catch(const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
