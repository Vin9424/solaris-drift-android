#pragma once

#include "Core/Math.h"
#include "Core/Types.h"
#include <string_view>
#include <vector>

namespace nova {

struct HudVertex {
    Vec2 pos{};
    Vec2 uv{};
    Vec4 color{};
};

// CPU-side bitmap font atlas generator + 2D quad batcher for Vulkan telemetry HUD
class HudOverlay {
public:
    static constexpr u32 kAtlasWidth = 128;
    static constexpr u32 kAtlasHeight = 64;
    static constexpr u32 kGlyphW = 5;
    static constexpr u32 kGlyphH = 7;
    static constexpr u32 kCellW = 8;
    static constexpr u32 kCellH = 8;
    static constexpr u32 kCols = 16; // ASCII 32..127 -> 96 glyphs in 16x6 grid

    HudOverlay();

    void Clear() noexcept;
    void AddRect(f32 x, f32 y, f32 w, f32 h, const Vec4& color);
    void AddText(f32 x, f32 y, f32 scale, const Vec4& color, std::string_view text);

    [[nodiscard]] const std::vector<HudVertex>& Vertices() const noexcept { return vertices_; }
    [[nodiscard]] const std::vector<u8>& FontAtlasRGBA() const noexcept { return atlasRgba_; }
    [[nodiscard]] bool Visible() const noexcept { return visible_; }
    void SetVisible(bool v) noexcept { visible_ = v; }

private:
    void BuildFontAtlas();

    std::vector<u8> atlasRgba_;
    std::vector<HudVertex> vertices_;
    bool visible_ = true;
};

} // namespace nova
