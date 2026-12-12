function(cyberpunk_compose_world_materials _material_output)
    # The shelved OpenGL profile retains rain; enrolled APIs own a separate family.
    set(_rain_apis opengl)
    include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/ComposeCp2077Rain.cmake")
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/shaders/field/cp2077_rain.glsl" _rain_glsl)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/shaders/field/cp2077_splash.glsl" _splash_glsl)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/shaders/field/cp2077_splash.hlsl" _splash_hlsl)
    string(APPEND _rain_glsl "\n${_splash_glsl}")
    foreach(_declarations IN ITEMS opengl_declarations.glsl project_world_declarations.glsl project_world_indirect_declarations.glsl d3d12_declarations.hlsl)
        set(_declarations_path "${_material_output}/${_declarations}")
        file(READ "${_declarations_path}" _declarations_text)
        if(_declarations STREQUAL "d3d12_declarations.hlsl")
            set(_rain_math "${_splash_hlsl}")
            # This project supplies its own PBR function bodies. Use the same
            # native material packet as the built-in surface evaluation.
            set(_dielectric_anchor "      : 0.04f;\n  environmentWetMaterial(i.worldPos, n, albedo, roughness, dielectricSpecular, metallic, i.worldNormal);")
            set(_tangent_anchor "      float tangentSign = (i.worldTangent.w < 0.0f) ? -1.0f : 1.0f;")
            foreach(_contract IN ITEMS _dielectric_anchor _tangent_anchor)
                string(FIND "${_declarations_text}" "${${_contract}}" _contract_position)
                if(_contract_position LESS 0)
                    message(FATAL_ERROR "Game D3D12 character lighting requires ${_contract} from Pokemon Model Support")
                endif()
            endforeach()
            string(REPLACE "${_dielectric_anchor}"
                "      : (uLayeredMaterial.y == 0u ? 0.04f : asfloat(uLayeredMaterial.y - 1u));\n  environmentWetMaterial(i.worldPos, n, albedo, roughness, dielectricSpecular, metallic, i.worldNormal);"
                _declarations_text "${_declarations_text}")
            string(REPLACE "${_tangent_anchor}"
                "${_tangent_anchor}\n      if ((uint(max(uMaterialFlags, 0.0f) + 0.5f) & 16384u) != 0u) tangentSign = -tangentSign;"
                _declarations_text "${_declarations_text}")
        elseif(_declarations STREQUAL "opengl_declarations.glsl")
            set(_rain_math "${_rain_glsl}")
        else()
            set(_rain_math "${_splash_glsl}")
        endif()
        file(CONFIGURE OUTPUT "${_declarations_path}" CONTENT "${_rain_math}\n${_declarations_text}" @ONLY)
    endforeach()
    # FXC needs the room color override at the composed shader's final output.
    # Surface-specific splash output remains here; falling rain owns its program.
    # Fail on a changed upstream output contract instead of silently losing it.
    set(_field_d3d12_path "${_material_output}/d3d12_evaluation.hlsl")
    file(READ "${_field_d3d12_path}" _field_d3d12)
    set(_field_d3d12_return "  return float4(outSrgb, outA);")
    string(FIND "${_field_d3d12}" "${_field_d3d12_return}" _field_d3d12_first)
    string(FIND "${_field_d3d12}" "${_field_d3d12_return}" _field_d3d12_last REVERSE)
    if(_field_d3d12_first LESS 0 OR NOT _field_d3d12_first EQUAL _field_d3d12_last)
        message(FATAL_ERROR "Game field material requires the qualified D3D12 final-output contract")
    endif()
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/shaders/field/field_d3d12_output.hlsl" _field_d3d12_output)
    string(REPLACE "${_field_d3d12_return}" "${_field_d3d12_output}\n${_field_d3d12_return}" _field_d3d12 "${_field_d3d12}")
    file(CONFIGURE OUTPUT "${_field_d3d12_path}" CONTENT "${_field_d3d12}" @ONLY)
    # The hosted Vulkan character lighting shares Phlosion's per-draw normals
    # and dielectric reflectance. Keep the model support source portable.
    set(_character_lighting "${_material_output}/character_lighting.glsl")
    file(READ "${_character_lighting}" _character_source)
    set(_character_front "float faceDirection = gl_FrontFacing ? 1.0 : -1.0;")
    set(_character_tangent "(sourceTangent.w < 0.0 ? -1.0 : 1.0);")
    set(_character_reflectance ": 0.04;\n    environmentWetMaterial(position, normal, albedo, roughness, dielectricSpecular, metallic, sourceNormal);")
    foreach(_contract IN ITEMS _character_front _character_tangent _character_reflectance)
        string(FIND "${_character_source}" "${${_contract}}" _contract_position)
        if(_contract_position LESS 0)
            message(FATAL_ERROR "Game character lighting requires ${_contract} from Pokemon Model Support")
        endif()
    endforeach()
    string(REPLACE "${_character_front}"
        "bool facing = CYBERPUNK_DRAW_FRONT_FACE;\n    float faceDirection = facing ? 1.0 : -1.0;"
        _character_source "${_character_source}")
    string(REPLACE "${_character_tangent}" "(sourceTangent.w < 0.0 ? -1.0 : 1.0) * CYBERPUNK_DRAW_TANGENT_SIGN;"
        _character_source "${_character_source}")
    string(REPLACE "if (!gl_FrontFacing) {" "if (!facing) {" _character_source "${_character_source}")
    string(REPLACE "${_character_reflectance}"
        ": CYBERPUNK_DRAW_DIELECTRIC_REFLECTANCE;\n    environmentWetMaterial(position, normal, albedo, roughness, dielectricSpecular, metallic, sourceNormal);"
        _character_source "${_character_source}")
    set(_character_draw_inputs [=[
#if defined(PHLOSION_VULKAN_MATERIAL_FACES)
#define CYBERPUNK_DRAW_FRONT_FACE worldMaterialFrontFace(gl_FrontFacing)
#define CYBERPUNK_DRAW_TANGENT_SIGN (worldMaterialMirrored() ? -1.0 : 1.0)
#define CYBERPUNK_DRAW_DIELECTRIC_REFLECTANCE worldMaterialDielectricReflectance
#else
#define CYBERPUNK_DRAW_FRONT_FACE gl_FrontFacing
#define CYBERPUNK_DRAW_TANGENT_SIGN 1.0
#define CYBERPUNK_DRAW_DIELECTRIC_REFLECTANCE 0.04
#endif
]=])
    file(CONFIGURE OUTPUT "${_character_lighting}" CONTENT "${_character_draw_inputs}\n${_character_source}" @ONLY)
    include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/ComposeFoliage.cmake")
endfunction()
