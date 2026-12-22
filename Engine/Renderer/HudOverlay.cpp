#include "Renderer/HudOverlay.h"

#include <array>
#include <cctype>

namespace nova {

namespace {

// Compact original 5x7 bitmap glyphs for uppercase ASCII 32..95 (+ lowercase mapped to upper)
// Each byte stores 5 pixel columns (bits 4..0) for one row (7 rows per glyph).
struct GlyphRows {
    char ch;
    u8 r[7];
};

constexpr GlyphRows kGlyphTable[] = {
    {' ', {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
    {'!', {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04}},
    {'"', {0x0A, 0x0A, 0x0A, 0x00, 0x00, 0x00, 0x00}},
    {'#', {0x0A, 0x0A, 0x1F, 0x0A, 0x1F, 0x0A, 0x0A}},
    {'%', {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03}},
    {'(', {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02}},
    {')', {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08}},
    {'*', {0x00, 0x04, 0x15, 0x0E, 0x15, 0x04, 0x00}},
    {'+', {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}},
    {',', {0x00, 0x00, 0x00, 0x00, 0x06, 0x04, 0x08}},
    {'-', {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}},
    {'.', {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C}},
    {'/', {0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10}},
    {'0', {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}},
    {'1', {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}},
    {'2', {0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F}},
    {'3', {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E}},
    {'4', {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}},
    {'5', {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}},
    {'6', {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}},
    {'7', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}},
    {'8', {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}},
    {'9', {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}},
    {':', {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00}},
    {'=', {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00}},
    {'[', {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E}},
    {']', {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E}},
    {'_', {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F}},
    {'|', {0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}},
    {'A', {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}},
    {'B', {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}},
    {'C', {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}},
    {'D', {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C}},
    {'E', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}},
    {'F', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}},
    {'G', {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}},
    {'H', {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}},
    {'I', {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}},
    {'J', {0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C}},
    {'K', {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}},
    {'L', {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}},
    {'M', {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}},
    {'N', {0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11}},
    {'O', {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}},
    {'P', {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}},
    {'Q', {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}},
    {'R', {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}},
    {'S', {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}},
    {'T', {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}},
    {'U', {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}},
    {'V', {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}},
    {'W', {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11}},
    {'X', {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}},
    {'Y', {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04}},
    {'Z', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}},
};

const u8* LookupGlyph(char c) noexcept {
    const char u = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    for (const auto& g : kGlyphTable) {
        if (g.ch == u) return g.r;
    }
    return kGlyphTable[0].r;
}

} // namespace

HudOverlay::HudOverlay() {
    vertices_.reserve(4096);
    BuildFontAtlas();
}

void HudOverlay::BuildFontAtlas() {
    atlasRgba_.assign(kAtlasWidth * kAtlasHeight * 4, 0);

    // Reserve pixel (0, 0) as solid white for untextured colored panel quads
    for (u32 y = 0; y < 4; ++y) {
        for (u32 x = 0; x < 4; ++x) {
            const std::size_t off = (y * kAtlasWidth + x) * 4;
            atlasRgba_[off + 0] = 255;
            atlasRgba_[off + 1] = 255;
            atlasRgba_[off + 2] = 255;
            atlasRgba_[off + 3] = 255;
        }
    }

    // Populate ASCII 32..127 into cells (row 1..6 to keep row 0 top-left white block clean)
    for (u32 code = 32; code < 128; ++code) {
        const u32 idx = code - 32;
        const u32 col = idx % kCols;
        const u32 row = 1 + (idx / kCols);
        if (row * kCellH >= kAtlasHeight) break;
        const u8* glyph = LookupGlyph(static_cast<char>(code));
        for (u32 gy = 0; gy < kGlyphH; ++gy) {
            const u8 bits = glyph[gy];
            for (u32 gx = 0; gx < kGlyphW; ++gx) {
                const bool on = (bits & (1u << (4u - gx))) != 0;
                if (!on) continue;
                const u32 px = col * kCellW + 1 + gx;
                const u32 py = row * kCellH + gy;
                const std::size_t off = (py * kAtlasWidth + px) * 4;
                atlasRgba_[off + 0] = 255;
                atlasRgba_[off + 1] = 255;
                atlasRgba_[off + 2] = 255;
                atlasRgba_[off + 3] = 255;
            }
        }
    }
}

void HudOverlay::Clear() noexcept {
    vertices_.clear();
}

void HudOverlay::AddRect(f32 x, f32 y, f32 w, f32 h, const Vec4& color) {
    const Vec2 uv(1.5f / kAtlasWidth, 1.5f / kAtlasHeight);
    const HudVertex v0{{x,     y},     uv, color};
    const HudVertex v1{{x + w, y},     uv, color};
    const HudVertex v2{{x + w, y + h}, uv, color};
    const HudVertex v3{{x,     y + h}, uv, color};
    vertices_.push_back(v0);
    vertices_.push_back(v1);
    vertices_.push_back(v2);
    vertices_.push_back(v0);
    vertices_.push_back(v2);
    vertices_.push_back(v3);
}

void HudOverlay::AddLine(f32 x0, f32 y0, f32 x1, f32 y1, f32 thickness, const Vec4& color) {
    const f32 dx = x1 - x0;
    const f32 dy = y1 - y0;
    const f32 len = std::sqrt(dx * dx + dy * dy);
    if (len < 1e-4f) return;
    const f32 nx = -dy / len * (thickness * 0.5f);
    const f32 ny =  dx / len * (thickness * 0.5f);
    const Vec2 uv(1.5f / kAtlasWidth, 1.5f / kAtlasHeight);
    const HudVertex v0{{x0 + nx, y0 + ny}, uv, color};
    const HudVertex v1{{x1 + nx, y1 + ny}, uv, color};
    const HudVertex v2{{x1 - nx, y1 - ny}, uv, color};
    const HudVertex v3{{x0 - nx, y0 - ny}, uv, color};
    vertices_.push_back(v0); vertices_.push_back(v1); vertices_.push_back(v2);
    vertices_.push_back(v0); vertices_.push_back(v2); vertices_.push_back(v3);
}

void HudOverlay::AddFilledCircle(f32 cx, f32 cy, f32 radius, u32 segments, const Vec4& color) {
    segments = segments < 8 ? 8 : segments;
    const Vec2 uv(1.5f / kAtlasWidth, 1.5f / kAtlasHeight);
    const HudVertex center{{cx, cy}, uv, color};
    for (u32 i = 0; i < segments; ++i) {
        const f32 a0 = (static_cast<f32>(i) / segments) * kTwoPi;
        const f32 a1 = (static_cast<f32>(i + 1) / segments) * kTwoPi;
        const HudVertex p0{{cx + std::cos(a0) * radius, cy + std::sin(a0) * radius}, uv, color};
        const HudVertex p1{{cx + std::cos(a1) * radius, cy + std::sin(a1) * radius}, uv, color};
        vertices_.push_back(center); vertices_.push_back(p0); vertices_.push_back(p1);
    }
}

void HudOverlay::AddCircleRing(f32 cx, f32 cy, f32 radius, f32 thickness, u32 segments, const Vec4& color) {
    segments = segments < 12 ? 12 : segments;
    const Vec2 uv(1.5f / kAtlasWidth, 1.5f / kAtlasHeight);
    const f32 rIn = std::max(0.0f, radius - thickness * 0.5f);
    const f32 rOut = radius + thickness * 0.5f;
    for (u32 i = 0; i < segments; ++i) {
        const f32 a0 = (static_cast<f32>(i) / segments) * kTwoPi;
        const f32 a1 = (static_cast<f32>(i + 1) / segments) * kTwoPi;
        const f32 c0 = std::cos(a0), s0 = std::sin(a0);
        const f32 c1 = std::cos(a1), s1 = std::sin(a1);
        const HudVertex i0{{cx + c0 * rIn,  cy + s0 * rIn},  uv, color};
        const HudVertex o0{{cx + c0 * rOut, cy + s0 * rOut}, uv, color};
        const HudVertex o1{{cx + c1 * rOut, cy + s1 * rOut}, uv, color};
        const HudVertex i1{{cx + c1 * rIn,  cy + s1 * rIn},  uv, color};
        vertices_.push_back(i0); vertices_.push_back(o0); vertices_.push_back(o1);
        vertices_.push_back(i0); vertices_.push_back(o1); vertices_.push_back(i1);
    }
}

void HudOverlay::AddText(f32 x, f32 y, f32 scale, const Vec4& color, std::string_view text) {
    f32 cx = x;
    f32 cy = y;
    const f32 advanceX = 6.5f * scale;
    const f32 advanceY = 9.5f * scale;
    const f32 gw = static_cast<f32>(kGlyphW) * scale;
    const f32 gh = static_cast<f32>(kGlyphH) * scale;

    for (char ch : text) {
        if (ch == '\n') {
            cx = x;
            cy += advanceY;
            continue;
        }
        unsigned char raw = static_cast<unsigned char>(std::toupper(static_cast<unsigned char>(ch)));
        if (raw < 32 || raw >= 128) raw = ' ';
        const u32 idx = raw - 32;
        const u32 col = idx % kCols;
        const u32 row = 1 + (idx / kCols);
        if (row * kCellH >= kAtlasHeight) {
            cx += advanceX;
            continue;
        }

        const f32 u0 = static_cast<f32>(col * kCellW + 1) / static_cast<f32>(kAtlasWidth);
        const f32 v0 = static_cast<f32>(row * kCellH) / static_cast<f32>(kAtlasHeight);
        const f32 u1 = static_cast<f32>(col * kCellW + 1 + kGlyphW) / static_cast<f32>(kAtlasWidth);
        const f32 v1 = static_cast<f32>(row * kCellH + kGlyphH) / static_cast<f32>(kAtlasHeight);

        const HudVertex p0{{cx,      cy},      {u0, v0}, color};
        const HudVertex p1{{cx + gw, cy},      {u1, v0}, color};
        const HudVertex p2{{cx + gw, cy + gh}, {u1, v1}, color};
        const HudVertex p3{{cx,      cy + gh}, {u0, v1}, color};
        vertices_.push_back(p0);
        vertices_.push_back(p1);
        vertices_.push_back(p2);
        vertices_.push_back(p0);
        vertices_.push_back(p2);
        vertices_.push_back(p3);
        cx += advanceX;
    }
}

} // namespace nova
