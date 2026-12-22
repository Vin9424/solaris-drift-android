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

class HudOverlay {
public:
    static constexpr u32 kAtlasWidth = 128;
    static constexpr u32 kAtlasHeight = 64;
    static constexpr u32 kGlyphW = 5;
    static constexpr u32 kGlyphH = 7;
    static constexpr u32 kCellW = 8;
    static constexpr u32 kCellH = 8;
    static constexpr u32 kCols = 16;

    HudOverlay();

    void Clear() noexcept;
    void AddRect(f32 x, f32 y, f32 w, f32 h, const Vec4& color);
    void AddLine(f32 x0, f32 y0, f32 x1, f32 y1, f32 thickness, const Vec4& color);
    void AddFilledCircle(f32 cx, f32 cy, f32 radius, u32 segments, const Vec4& color);
    void AddCircleRing(f32 cx, f32 cy, f32 radius, f32 thickness, u32 segments, const Vec4& color);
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
