#pragma once

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace cyberpunk::editor {

struct WesDetailsReference {
    std::string id, section, label, description, referenceValue, nativeId;
};

inline std::string_view wesDetailsNativeField(std::string_view scope, std::string_view name) {
    if(scope=="Placed Actor") {
        const auto separator=name.find('.');
        if(separator==name.npos) return {};
        const auto component=name.substr(0,separator);
        const auto property=name.substr(separator+1);
        if(component=="CapsuleComponent") return wesDetailsNativeField("CollisionCylinder",property);
        if(component=="CharacterMovement") return wesDetailsNativeField("CharMoveComp",property);
        if(component=="Mesh") return wesDetailsNativeField("CharacterMesh0",property);
        if(component=="CameraBoom" || component=="FollowCamera") return wesDetailsNativeField(component,property);
    } else if(scope=="CollisionCylinder") {
        if(name=="CapsuleRadius") return "capsule-radius";
        if(name=="CapsuleHalfHeight") return "capsule-half-height";
    } else if(scope=="CharMoveComp") {
        if(name=="MaxWalkSpeed") return "walk-speed";
        if(name=="MaxStepHeight") return "step-height";
        if(name=="WalkableFloorAngle") return "floor-angle";
    } else if(scope=="CameraBoom") {
        if(name=="TargetArmLength") return "boom-length";
        if(name=="ProbeSize") return "probe-radius";
    } else if(scope=="FollowCamera") {
        if(name=="FieldOfView") return "fov";
        if(name=="AspectRatio") return "aspect-ratio";
    } else if(scope=="CharacterMesh0" && name=="SkeletalMeshAsset") {
        return "mesh-source";
    }
    return {};
}

inline std::vector<WesDetailsReference> loadWesDetailsReference(const std::filesystem::path& project) {
    std::vector<WesDetailsReference> fields;
    std::ifstream file(project/"config/editor/wes_unreal_details.json");
    if(!file) return fields;
    const auto source=nlohmann::json::parse(file);
    for(const auto& scope:source.at("scopes")) {
        const std::string name=scope.at("scope");
        const auto section="BP_Wes / "+name;
        for(const auto& property:scope.at("properties")) {
            const std::string path=property.at("path");
            const auto category=property.value("category","General");
            const auto snapshot=property.value("value","");
            auto description="Unreal property: "+name+" / "+category+" / "+path+
                "\nType: "+property.value("type","Unknown");
            if(property.value("advanced",false)) description+="\nUnreal advanced property";
            if(const auto condition=property.value("condition","");!condition.empty())
                description+="\nUnreal edit condition: "+condition;
            const auto native=wesDetailsNativeField(name,path);
            const auto value=snapshot.empty()?"Unreal reference":"Unreal reference / "+snapshot;
            auto label=category+" / "+property.at("label").get<std::string>();
            if(native=="fov") label+=" (vertical degrees)";
            if(native=="walk-speed") label+=" (m/s)";
            if(native=="capsule-radius" || native=="capsule-half-height" || native=="step-height" ||
               native=="boom-length" || native=="probe-radius") label+=" (m)";
            if(native=="floor-angle") label+=" (degrees)";
            fields.push_back({"ue/"+name+"/"+path,section,std::move(label),
                std::move(description),value,std::string(native)});
        }
        std::size_t customIndex=0;
        for(const auto& row:scope.at("custom_rows")) {
            const auto category=row.value("category","General");
            const std::string label=row.at("label");
            fields.push_back({"ue/"+name+"/widget/"+std::to_string(customIndex++),section,
                category+" / "+label,"Custom Unreal Details control in "+name+" / "+category,
                "Unreal reference control",{}});
        }
    }
    return fields;
}

} // namespace cyberpunk::editor
