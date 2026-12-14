#pragma once
#include <map>
#include "save_data.h"
#include "sprite_render.h"

namespace dcp {
inline std::string_view PortraitAnimation(CharacterClass klass) {
    switch (klass) {
    case CharacterClass::kFighter: return "ICON_FIGHTER";
    case CharacterClass::kAmazon: return "ICON_AMAZON";
    case CharacterClass::kElf: return "ICON_EIF";
    case CharacterClass::kDwarf: return "ICON_DWARF";
    case CharacterClass::kSorceress: return "ICON_SORCERESS";
    case CharacterClass::kWizard: return "ICON_WIZARD";
    }
    return "";
}

inline std::optional<size_t> FindPortraitAnimation(const Mbs& mbs, std::string_view name) {
    for (size_t i = 0; i < mbs.animations.size(); ++i) {
        if (mbs.animations[i].name == name) return i;
    }
    return std::nullopt;
}

template<class ReadEntry>
bool LoadClassPortraits(ReadEntry read, std::map<CharacterClass, SpriteImage>& portraits, std::string& error) {
    std::string why;
    const std::optional<Mbs> mbs = ParseMbs(read("stage/Interface.mbs"), &why);
    if (!mbs) {
        if (!why.empty()) error = "stage/Interface.mbs: " + why;
        return false;
    }
    std::vector<uint8_t> pack = read("stage/Interface.ftx");
    if (pack.empty()) return false;
    std::map<uint8_t, FtxSurface> surfaces;
    for (const CharacterClass klass : kCharacterClasses) {
        const std::optional<size_t> animation = FindPortraitAnimation(*mbs, PortraitAnimation(klass));
        if (!animation) {
            error = "stage/Interface.mbs has no " + std::string(PortraitAnimation(klass));
            return false;
        }
        SpriteRequest request;
        request.mbs = &*mbs;
        request.animation = *animation;
        request.scale = 2.0f;
        for (const uint32_t layer : FrameLayers(*mbs, *animation, 0)) {
            const uint8_t texture = mbs->layers[layer].texture;
            if (texture >= request.textures.size()) continue;
            if (!surfaces.contains(texture)) {
                std::optional<FtxSurface> surface = ReadFtxSurface(pack, texture, &why);
                if (!surface) {
                    error = "stage/Interface.ftx: " + why;
                    return false;
                }
                surfaces.emplace(texture, std::move(*surface));
            }
            request.textures[texture] = &surfaces.at(texture);
        }
        portraits[klass] = RenderSprite(request);
    }
    return true;
}

} // namespace dcp
