#pragma once
#include "engine/render/ModelRenderPlugin.h"
#include <nlohmann/json.hpp>
#include <string>
#include <unordered_map>

namespace cyberpunk::field::presentation {
class FieldSummaryModel {
public:
    ~FieldSummaryModel();
    FieldSummaryModel() = default;
    FieldSummaryModel(const FieldSummaryModel&) = delete;
    FieldSummaryModel& operator=(const FieldSummaryModel&) = delete;
    void draw(IRenderBackend&, const std::string& name, float seconds,
              int width, int height, float x, float y, float alpha);
    nlohmann::json state() const { return last_; }
private:
    void load();
    void release();
    struct Binding { std::string path, animation; float scale = 1; };
    std::unordered_map<std::string, Binding> bindings_;
    void* library_ = nullptr;
    engine::render::ModelRenderPluginApi api_;
    nlohmann::json last_;
};
}
