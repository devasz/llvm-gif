#include "lodepng.h"
#include <cstdint>
#include <cstring>
#include <cmath>
#include <vector>

//==============================================================================
// Configuration - must match llvm-gif.cpp
//==============================================================================

#ifndef GLYPH_SIZE
#define GLYPH_SIZE 128
#endif

#ifndef GLYPH_STROKE_WIDTH
#define GLYPH_STROKE_WIDTH 0.025f
#endif

#ifndef GLYPH_STROKE_R
#define GLYPH_STROKE_R 0.0f
#endif
#ifndef GLYPH_STROKE_G
#define GLYPH_STROKE_G 0.0f
#endif
#ifndef GLYPH_STROKE_B
#define GLYPH_STROKE_B 0.0f
#endif

#ifndef GLYPH_BASE_HUE
#define GLYPH_BASE_HUE 0.9167f  // 330/360, pink
#endif

#ifndef GLYPH_ANGLE_AMP
#define GLYPH_ANGLE_AMP 0.05f
#endif

#ifndef GLYPH_POSITION_AMP
#define GLYPH_POSITION_AMP 0.02f
#endif

#ifndef GLYPH_ROTATION_MAX
#define GLYPH_ROTATION_MAX 360.0f
#endif

#ifndef GLYPH_HUE_VARIATION
#define GLYPH_HUE_VARIATION 0.5f
#endif

#ifndef GLYPH_MASTER_SEED
#define GLYPH_MASTER_SEED 0xDEADBEEFu
#endif

#ifndef GLYPH_MOTION_FRAMES
#define GLYPH_MOTION_FRAMES 5
#endif

// Fuzzy matching threshold - max allowed pixel differences
#ifndef GLYPH_FUZZY_THRESHOLD
#define GLYPH_FUZZY_THRESHOLD 100
#endif

namespace {

constexpr float PI = 3.14159265358979323846f;
constexpr float PHI = 1.618033988749895f;

//==============================================================================
// Fast hash (same as pass)
//==============================================================================

uint64_t fast_hash(uint64_t x, uint64_t seed) {
    x ^= seed;
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33;
    x *= 0xc4ceb9fe1a85ec53ULL;
    x ^= x >> 33;
    return x;
}

float hash_to_float(uint64_t h, float lo, float hi) {
    return lo + (float)(h & 0xFFFFFFFF) / 4294967295.0f * (hi - lo);
}

//==============================================================================
// Runtime params
//==============================================================================

struct RuntimeParams {
    float finger_t;
    float rotation;
    float hue_shift;
    float wave_amp;
    float wave_freq;
    float wave_phase;
    float stroke_r;
    float stroke_g;
    float stroke_b;
};

RuntimeParams derive_runtime_params(uint32_t value) {
    uint64_t h = fast_hash(value, GLYPH_MASTER_SEED);
    RuntimeParams p;
    p.finger_t = hash_to_float(h, 0, 2 * PI);
    h = fast_hash(h, 0x12345678);
    p.rotation = hash_to_float(h, 0, GLYPH_ROTATION_MAX);
    h = fast_hash(h, 0x87654321);
    p.hue_shift = hash_to_float(h, 0, GLYPH_HUE_VARIATION);
    h = fast_hash(h, 0xABCDEF01);
    p.wave_amp = 0;
    p.wave_freq = 1;
    p.wave_phase = 0;
    // Derive stroke color (dark colors for contrast)
    h = fast_hash(h, 0xFEDCBA98);
    p.stroke_r = hash_to_float(h, 0, 0.3f);
    h = fast_hash(h, 0x13579BDF);
    p.stroke_g = hash_to_float(h, 0, 0.3f);
    h = fast_hash(h, 0x2468ACE0);
    p.stroke_b = hash_to_float(h, 0, 0.3f);
    return p;
}

//==============================================================================
// Per-finger params
//==============================================================================

struct FingerParams {
    float angle_offset;
    float origin_offset_x;
    float origin_offset_y;
};

FingerParams compute_finger_param(int i, float t) {
    float freq_angle = 1 + i * PHI;
    float freq_x = 2 + i * 0.7f;
    float freq_y = 1.5f + i * PHI * 0.5f;
    float phase_angle = i * PHI * 2;
    float phase_x = i * 1.3f;
    float phase_y = i * PHI;
    float dist_from_center = std::abs(i - 3.5f) / 3.5f;
    float amp_scale = 0.5f + 0.5f * dist_from_center;

    FingerParams fp;
    fp.angle_offset = amp_scale * GLYPH_ANGLE_AMP * std::sin(t * freq_angle + phase_angle);
    fp.origin_offset_x = amp_scale * GLYPH_POSITION_AMP * std::sin(t * freq_x + phase_x);
    fp.origin_offset_y = amp_scale * GLYPH_POSITION_AMP * std::cos(t * freq_y + phase_y);
    return fp;
}

//==============================================================================
// Color conversion
//==============================================================================

void hsv_to_rgb(float h, float s, float v, float &r, float &g, float &b) {
    if (s == 0) { r = g = b = v; return; }
    h = h * 6;
    int i = (int)h;
    float f = h - i;
    float p = v * (1 - s);
    float q = v * (1 - s * f);
    float t = v * (1 - s * (1 - f));
    switch (i % 6) {
        case 0: r = v; g = t; b = p; break;
        case 1: r = q; g = v; b = p; break;
        case 2: r = p; g = v; b = t; break;
        case 3: r = p; g = q; b = v; break;
        case 4: r = t; g = p; b = v; break;
        default: r = v; g = p; b = q; break;
    }
}

//==============================================================================
// SDF primitives
//==============================================================================

float sdf_rounded_rect(float x, float y, float cx, float cy, float hw, float hh, float radius) {
    float px = std::abs(x - cx) - hw + radius;
    float py = std::abs(y - cy) - hh + radius;
    float outside = std::sqrt(std::max(px, 0.0f) * std::max(px, 0.0f) +
                              std::max(py, 0.0f) * std::max(py, 0.0f)) - radius;
    float inside = std::min(std::max(px, py), 0.0f) - radius;
    return (px > 0 || py > 0) ? outside : inside;
}

float sdf_capsule(float x, float y, float bx, float by, float length, float angle, float radius) {
    float dx = x - bx;
    float dy = y - by;
    float cos_a = std::cos(angle);
    float sin_a = std::sin(angle);
    float local_x = dx * cos_a + dy * sin_a;
    float local_y = -dx * sin_a + dy * cos_a;

    float t = (length > 0) ? std::max(0.0f, std::min(1.0f, -local_y / length)) : 0;
    float closest_y = -t * length;
    return std::sqrt(local_x * local_x + (local_y - closest_y) * (local_y - closest_y)) - radius;
}

//==============================================================================
// Glyph geometry constants
//==============================================================================

constexpr float PALM_CENTER_X = 0.0f;
constexpr float PALM_CENTER_Y = 0.20f;
constexpr float PALM_HALF_W = 0.22f;
constexpr float PALM_HALF_H = 0.16f;
constexpr float PALM_RADIUS = 0.08f;

constexpr float FINGER_WIDTH = 0.055f;
constexpr float FINGER_LENGTH_UP = 0.25f;
constexpr float FINGER_LENGTH_DOWN = 0.08f;

constexpr float THUMB_ANGLE = -42.0f * PI / 180.0f;
constexpr float FINGER_ANGLES[7] = {
    -7.0f * PI / 180.0f,
    -4.5f * PI / 180.0f,
    -2.0f * PI / 180.0f,
    0.0f,
    2.0f * PI / 180.0f,
    4.5f * PI / 180.0f,
    7.0f * PI / 180.0f
};

constexpr int MIDDLE_FINGER_IDX = 3;

//==============================================================================
// Glyph rendering
//==============================================================================

struct GlyphSDFs {
    float palm_sdf(float x, float y) const {
        return sdf_rounded_rect(x, y, PALM_CENTER_X, PALM_CENTER_Y,
                                PALM_HALF_W, PALM_HALF_H, PALM_RADIUS);
    }

    struct Finger {
        float base_x, base_y, angle, length;
    };
    Finger fingers[8];
    int num_up;
    int up_indices[8];
    int num_down;
    int down_indices[8];
};

GlyphSDFs build_glyph_sdfs(uint8_t value, const FingerParams* finger_params) {
    GlyphSDFs h;
    h.num_up = 0;
    h.num_down = 0;

    float all_angles[8];
    all_angles[0] = THUMB_ANGLE;
    for (int i = 0; i < 7; i++) all_angles[i + 1] = FINGER_ANGLES[i];

    for (int i = 0; i < 8; i++) {
        bool up = (value >> (7 - i)) & 1;
        float angle = all_angles[i];
        float length;

        if (i == 0) {
            length = up ? FINGER_LENGTH_UP * 0.65f : FINGER_LENGTH_DOWN * 0.8f;
        } else {
            length = up ? FINGER_LENGTH_UP : FINGER_LENGTH_DOWN;
            float mid_idx = 3.0f;
            length *= 1.0f + 0.12f * (1.0f - std::abs(i - mid_idx) / mid_idx);
        }

        float base_x, base_y;
        if (i == 0) {
            base_x = PALM_CENTER_X - PALM_HALF_W;
            base_y = PALM_CENTER_Y + 0.02f;
        } else {
            int finger_idx = i - 1;
            float t = finger_idx / 6.0f;
            base_x = PALM_CENTER_X + (t - 0.5f) * PALM_HALF_W * 1.8f;

            int dist_from_middle = i - MIDDLE_FINGER_IDX;
            float y_drop;
            if (dist_from_middle < 0) {
                y_drop = std::abs(dist_from_middle) * 0.025f;
            } else {
                y_drop = dist_from_middle * 0.005f;
            }
            if (i == 7) y_drop += 0.04f;
            base_y = PALM_CENTER_Y - PALM_HALF_H + y_drop;
        }

        if (finger_params) {
            angle += finger_params[i].angle_offset;
            base_x += finger_params[i].origin_offset_x;
            base_y += finger_params[i].origin_offset_y;
        }

        h.fingers[i] = {base_x, base_y, angle, length};

        if (up) {
            h.up_indices[h.num_up++] = i;
        } else {
            h.down_indices[h.num_down++] = i;
        }
    }
    return h;
}

float eval_digit_sdf(const GlyphSDFs::Finger& f, float x, float y) {
    return sdf_capsule(x, y, f.base_x, f.base_y, f.length, f.angle, FINGER_WIDTH / 2);
}

//==============================================================================
// Rendering
//==============================================================================

void render_glyph(uint8_t value, const RuntimeParams& rt, std::vector<uint8_t>& rgba_out) {
    FingerParams fps[8];
    for (int i = 0; i < 8; i++) {
        fps[i] = compute_finger_param(i, rt.finger_t);
    }

    GlyphSDFs glyph = build_glyph_sdfs(value, fps);

    float pixel_size = 1.0f / GLYPH_SIZE;
    float edge_width = pixel_size * 1.5f;

    float fill_hue = std::fmod(GLYPH_BASE_HUE + rt.hue_shift, 1.0f);
    float fr, fg, fb;
    hsv_to_rgb(fill_hue, 0.6f, 1.0f, fr, fg, fb);

    // Stroke color from runtime params
    float sr = rt.stroke_r, sg = rt.stroke_g, sb = rt.stroke_b;

    float rot_rad = rt.rotation * PI / 180.0f;
    float cos_r = std::cos(-rot_rad);
    float sin_r = std::sin(-rot_rad);

    rgba_out.resize(GLYPH_SIZE * GLYPH_SIZE * 4);

    for (int py = 0; py < GLYPH_SIZE; py++) {
        for (int px = 0; px < GLYPH_SIZE; px++) {
            float x = (px + 0.5f) / GLYPH_SIZE - 0.5f;
            float y = (py + 0.5f) / GLYPH_SIZE - 0.5f;

            float rx = x * cos_r - y * sin_r;
            float ry = x * sin_r + y * cos_r;

            float total_fill = 0, total_stroke = 0;

            auto composite_element = [&](float d) {
                float fill_cov = std::max(0.0f, std::min(1.0f, 0.5f - d / edge_width));
                float outer_d = d - GLYPH_STROKE_WIDTH;
                float stroke_outer = std::max(0.0f, std::min(1.0f, 0.5f - outer_d / edge_width));
                float stroke_cov = std::max(0.0f, stroke_outer - fill_cov);
                float elem_cov = std::min(1.0f, fill_cov + stroke_cov);
                total_fill = total_fill * (1 - elem_cov) + fill_cov;
                total_stroke = total_stroke * (1 - elem_cov) + stroke_cov;
            };

            for (int i = 0; i < glyph.num_up; i++) {
                composite_element(eval_digit_sdf(glyph.fingers[glyph.up_indices[i]], rx, ry));
            }

            composite_element(glyph.palm_sdf(rx, ry));

            for (int i = 0; i < glyph.num_down; i++) {
                composite_element(eval_digit_sdf(glyph.fingers[glyph.down_indices[i]], rx, ry));
            }

            float final_fill = total_fill * (1 - total_stroke);
            float final_stroke = total_stroke;
            float alpha = final_fill + final_stroke;

            float r = 0, g = 0, b = 0;
            if (alpha > 0) {
                r = (final_fill * fr + final_stroke * sr) / alpha;
                g = (final_fill * fg + final_stroke * sg) / alpha;
                b = (final_fill * fb + final_stroke * sb) / alpha;
            }

            int idx = (py * GLYPH_SIZE + px) * 4;
            rgba_out[idx + 0] = (uint8_t)(r * 255);
            rgba_out[idx + 1] = (uint8_t)(g * 255);
            rgba_out[idx + 2] = (uint8_t)(b * 255);
            rgba_out[idx + 3] = (uint8_t)(alpha * 255);
        }
    }
}

//==============================================================================
// Render i32 as 2x2 grid
//==============================================================================

std::vector<uint8_t> render_i32_png_frame(uint32_t value, int frame) {
    RuntimeParams global_rt = derive_runtime_params(value);

    int grid_size = GLYPH_SIZE * 2;
    std::vector<uint8_t> grid_rgba(grid_size * grid_size * 4, 0);

    for (int i = 0; i < 4; i++) {
        uint8_t byte_val = (value >> (i * 8)) & 0xFF;

        RuntimeParams glyph_rt;
        glyph_rt.finger_t = global_rt.finger_t + i * PHI + frame * 0.37f;
        glyph_rt.rotation = (GLYPH_ROTATION_MAX > 0)
            ? std::fmod(global_rt.rotation + i * 90 * PHI + frame * 13.0f, GLYPH_ROTATION_MAX)
            : 0;
        glyph_rt.hue_shift = std::fmod(global_rt.hue_shift + i * 0.25f + frame * 0.07f, 1.0f);
        glyph_rt.wave_amp = global_rt.wave_amp;
        glyph_rt.wave_freq = global_rt.wave_freq;
        glyph_rt.wave_phase = global_rt.wave_phase + i * PI / 2;
        // Per-glyph stroke color variation
        uint64_t stroke_h = fast_hash(value ^ (i * 0x9E3779B9), 0x5720CE01);
        glyph_rt.stroke_r = hash_to_float(stroke_h, 0, 1.0f);
        stroke_h = fast_hash(stroke_h, 0xC010E123);
        glyph_rt.stroke_g = hash_to_float(stroke_h, 0, 1.0f);
        stroke_h = fast_hash(stroke_h, 0x456C010E);
        glyph_rt.stroke_b = hash_to_float(stroke_h, 0, 1.0f);

        std::vector<uint8_t> glyph_rgba;
        render_glyph(byte_val, glyph_rt, glyph_rgba);

        int gx = (i % 2) * GLYPH_SIZE;
        int gy = (i / 2) * GLYPH_SIZE;

        for (int y = 0; y < GLYPH_SIZE; y++) {
            for (int x = 0; x < GLYPH_SIZE; x++) {
                int src = (y * GLYPH_SIZE + x) * 4;
                int dst = ((gy + y) * grid_size + (gx + x)) * 4;
                grid_rgba[dst + 0] = glyph_rgba[src + 0];
                grid_rgba[dst + 1] = glyph_rgba[src + 1];
                grid_rgba[dst + 2] = glyph_rgba[src + 2];
                grid_rgba[dst + 3] = glyph_rgba[src + 3];
            }
        }
    }

    std::vector<uint8_t> png;
    lodepng::encode(png, grid_rgba, grid_size, grid_size, LCT_RGBA, 8);
    return png;
}

void append_u32_le(std::vector<uint8_t>& out, uint32_t value) {
    out.push_back((uint8_t)(value & 0xFF));
    out.push_back((uint8_t)((value >> 8) & 0xFF));
    out.push_back((uint8_t)((value >> 16) & 0xFF));
    out.push_back((uint8_t)((value >> 24) & 0xFF));
}

uint32_t read_u32_le(const uint8_t* data) {
    return (uint32_t)data[0] |
           ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16) |
           ((uint32_t)data[3] << 24);
}

std::vector<uint8_t> render_i32_motion_blob(uint32_t value) {
    std::vector<uint8_t> blob;
    blob.push_back('M');
    blob.push_back('V');
    blob.push_back('I');
    blob.push_back('D');
    append_u32_le(blob, 1);
    append_u32_le(blob, GLYPH_MOTION_FRAMES);

    for (uint32_t frame = 0; frame < GLYPH_MOTION_FRAMES; frame++) {
        std::vector<uint8_t> png = render_i32_png_frame(value, (int)frame);
        append_u32_le(blob, (uint32_t)png.size());
        blob.insert(blob.end(), png.begin(), png.end());
    }

    return blob;
}

bool parse_motion_frame(const uint8_t* blob, uint32_t blobSize, uint32_t targetFrame,
                        const uint8_t*& frameData, uint32_t& frameSize) {
    if (blobSize < 12 || memcmp(blob, "MGIF", 4) != 0) {
        return false;
    }

    uint32_t version = read_u32_le(blob + 4);
    uint32_t frameCount = read_u32_le(blob + 8);
    if (version != 1 || targetFrame >= frameCount) {
        return false;
    }

    uint32_t offset = 12;
    for (uint32_t i = 0; i < frameCount; i++) {
        if (offset + 4 > blobSize) {
            return false;
        }
        uint32_t size = read_u32_le(blob + offset);
        offset += 4;
        if (offset + size > blobSize) {
            return false;
        }
        if (i == targetFrame) {
            frameData = blob + offset;
            frameSize = size;
            return true;
        }
        offset += size;
    }

    return false;
}

} // namespace

//==============================================================================
// GIF-like blob comparison function called at runtime
// Returns 1 if match, 0 if mismatch
//==============================================================================

extern "C" int llvm_gif_blob_eq_i32(uint32_t value, const uint8_t* expectedBlob, uint32_t expectedBlobSize) {
    // Render the runtime value
    std::vector<uint8_t> runtimeBlob = render_i32_motion_blob(value);

    // Fast path: if sizes match exactly and bytes are identical
    if (runtimeBlob.size() == expectedBlobSize &&
        memcmp(runtimeBlob.data(), expectedBlob, expectedBlobSize) == 0) {
        return 1;
    }

    const uint8_t* expectedFrame = nullptr;
    const uint8_t* runtimeFrame = nullptr;
    uint32_t expectedFrameSize = 0;
    uint32_t runtimeFrameSize = 0;
    unsigned totalDiffCount = 0;

    for (uint32_t frame = 0; frame < GLYPH_MOTION_FRAMES; frame++) {
        if (!parse_motion_frame(expectedBlob, expectedBlobSize, frame, expectedFrame, expectedFrameSize)) {
            return 0;
        }
        if (!parse_motion_frame(runtimeBlob.data(), (uint32_t)runtimeBlob.size(), frame, runtimeFrame, runtimeFrameSize)) {
            return 0;
        }

        // Fuzzy path: decode both PNG frames and compare pixels
        std::vector<uint8_t> expectedPixels, runtimePixels;
        unsigned expectedW, expectedH, runtimeW, runtimeH;

        if (lodepng::decode(expectedPixels, expectedW, expectedH, expectedFrame, expectedFrameSize, LCT_RGBA, 8) != 0) {
            return 0;
        }
        if (lodepng::decode(runtimePixels, runtimeW, runtimeH, runtimeFrame, runtimeFrameSize, LCT_RGBA, 8) != 0) {
            return 0;
        }

        // Dimensions must match
        if (expectedW != runtimeW || expectedH != runtimeH) {
            return 0;
        }

        // Count differing pixels
        unsigned totalPixels = expectedW * expectedH;

        for (unsigned i = 0; i < totalPixels * 4; i += 4) {
            // Compare RGBA channels
            int dr = (int)expectedPixels[i + 0] - (int)runtimePixels[i + 0];
            int dg = (int)expectedPixels[i + 1] - (int)runtimePixels[i + 1];
            int db = (int)expectedPixels[i + 2] - (int)runtimePixels[i + 2];
            int da = (int)expectedPixels[i + 3] - (int)runtimePixels[i + 3];

            // Consider a pixel different if any channel differs by more than 1
            // (allows for minor FP precision differences)
            if (abs(dr) > 1 || abs(dg) > 1 || abs(db) > 1 || abs(da) > 1) {
                totalDiffCount++;
            }
        }
    }

    return (totalDiffCount <= GLYPH_FUZZY_THRESHOLD * GLYPH_MOTION_FRAMES) ? 1 : 0;
}
