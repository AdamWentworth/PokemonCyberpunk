#include "game/field/ExplorationCourse.h"
#include <stdexcept>

namespace cyberpunk::field {
const std::vector<CourseBox>& course() {
    static const std::vector<CourseBox> boxes{
        {"floor", {0,-.25f,0}, {12,.25f,12}, 0, 0},
        {"thin-wall", {0,1.4f,-1}, {2,1.4f,.08f}, 0, 1},
        {"back-wall", {0,1,-9}, {9,1,.2f}, 0, 2},
        {"ramp", {-5,.50f,-3}, {1.4f,.2f,2}, glm::radians(20.0f), 3},
        {"steep", {-8,.70f,-3}, {1,.18f,1.3f}, glm::radians(60.0f), 4},
        {"step-one", {5,.10f,-1}, {1,.10f,.3f}, 0, 5},
        {"step-two", {5,.20f,-1.6f}, {1,.20f,.3f}, 0, 5},
        {"step-three", {5,.30f,-2.2f}, {1,.30f,.3f}, 0, 5},
        {"ledge", {5,.4f,-3.0f}, {1,.4f,.5f}, 0, 5},
        {"sensor", {3,.45f,3}, {1,.45f,1}, 0, 6, true},
        {"landmark-west", {-10,1.5f,-6}, {.5f,1.5f,.5f}, 0, 4},
        {"landmark-east", {8,1.5f,-6}, {.5f,1.5f,.5f}, 0, 3}
    };
    return boxes;
}
const std::vector<CourseBox>& outskirtCourse() {
    // Gameplay trigger and train-side blockers stay authored. The center gap
    // leaves the recovered ramp and cabin threshold traversable.
    static const std::vector<CourseBox> boxes{
        {"approach", {-2,.2f,1.0f}, {1.5f,.2f,1.0f}, 0, 6, true},
        {"train-right", {4.5f,1.5f,-3.15f}, {4.8f,1.5f,4.0f}, 0, 1},
        {"train-left", {-3.2f,1.5f,-3.15f}, {.5f,1.5f,4.0f}, 0, 1}
    };
    return boxes;
}
const std::vector<std::string>& cases() {
    static const std::vector<std::string> names{"walk","run","wall-blocked","ramp","stairs","trigger-active","camera-obstructed","recovered-reset"}; return names;
}
const std::vector<std::string>& supplementalCases() {static const std::vector<std::string> names{"steep","ledge-drop"};return names;}
glm::vec3 caseSpawn(const std::string& n) {
    if (n == "outskirt-encounter") return {-2,.9f,3};
    if (n == "outskirt") return {-2,.9f,3};
    if (n == "steep") return {-8,.9f,-1};
    if (n == "ledge-drop") return {5,1.705f,-3};
    if (n == "run") return {-5,.9f,6};
    if (n == "wall-blocked") return {0,.9f,1};
    if (n == "ramp") return {-5,.9f,0};
    if (n == "stairs") return {5,.9f,0};
    if (n == "trigger-active") return {3,.9f,6};
    if (n == "camera-obstructed" || n == "recovered-reset") return {0,.9f,-3};
    if (n == "walk") return {0,.9f,4};
    throw std::runtime_error("Unknown exploration case: " + n);
}
nlohmann::json replayScript(const std::string& name) {
    (void)caseSpawn(name); using json = nlohmann::json; json events = json::array();
    auto add = [&](int frame, const char* type, nlohmann::json extra) { extra["frame"] = frame; extra["type"] = type; events.push_back(extra); };
    auto key = [&](int f, const char* k, bool d) { add(f,"key",{{"key",k},{"down",d}}); };
    add(1,"attach",json::object()); add(2,"button",{{"index",6},{"value",1}}); add(3,"button",{{"index",6},{"value",0}});
    if (name == "camera-obstructed") {
        add(11,"axis",{{"index",2},{"value",12000}}); add(31,"axis",{{"index",2},{"value",0}});
    } else if (name == "recovered-reset") {
        add(8,"mouse",{{"down",true}}); add(9,"motion",{{"x",10},{"y",-5}}); add(10,"wheel",{{"y",1}});
        add(11,"state",{{"focus",false}}); add(12,"motion",{{"x",500},{"y",500}});
        add(13,"state",{{"focus",true},{"hover",false}}); add(14,"mouse",{{"down",false}});
        add(15,"state",{{"hover",true}});add(15,"axis",{{"index",0},{"value",32767}}); add(16,"state",{{"text",true}});
        add(17,"state",{{"text",false}}); add(18,"state",{{"active",false}}); add(19,"state",{{"active",true}});
        add(20,"state",{{"paused",true}}); add(22,"state",{{"paused",false},{"viewport_focus",false}});
        add(23,"state",{{"viewport_focus",true}});add(23,"axis",{{"index",0},{"value",0}}); add(24,"detach",json::object()); add(25,"attach",json::object());
        add(26,"axis",{{"index",0},{"value",32767}}); add(27,"axis",{{"index",0},{"value",0}});
        key(30,"R",true); key(31,"R",false);
    } else if (name == "ledge-drop") {
        key(11,"D",true);key(71,"D",false);
    } else if (name == "steep") {
        key(11,"W",true);key(11,"Left Shift",true);key(101,"W",false);key(101,"Left Shift",false);
    } else if (name == "trigger-active") {
        key(11,"W",true); key(11,"Left Shift",true);
        key(71,"W",false); key(71,"S",true); key(91,"S",false); key(91,"Left Shift",false);
    } else {
        key(11,"W",true); if (name == "run") key(11,"Left Shift",true);
        const int stop = (name == "wall-blocked" || name == "trigger-active") ? 101 : 71;
        key(stop,"W",false); if (name == "run") key(stop,"Left Shift",false);
    }
    return {{"schema","phlosion-sdl-replay-v1"},{"events",events}};
}
} // namespace cyberpunk::field
