// A picture in memory to draw on: boxes, pictures and text. Colours are 0xRRGGBB, places are pixels.
#pragma once
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>

class Canvas {
public:
    enum class Align { Left, Centre, Right };
    struct Box {
        int x, y, width, height;
    };

    Canvas(int width, int height) : width_(width), height_(height), dc_(CreateCompatibleDC(nullptr)) {
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        void* pixels = nullptr;
        bitmap_ = CreateDIBSection(dc_, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
        pixels_ = static_cast<uint32_t*>(pixels);
        if (!bitmap_) return;
        before_ = SelectObject(dc_, bitmap_);
        SetBkMode(dc_, TRANSPARENT);
    }
    ~Canvas() {
        if (before_) SelectObject(dc_, before_);
        for (const auto& [_, font] : fonts_) DeleteObject(font);
        if (bitmap_) DeleteObject(bitmap_);
        DeleteDC(dc_);
    }
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;

    bool isMade() const { return pixels_; }

    void box(const Box& at, uint32_t colour, float round = 0, float cover = 1) {
        paint(at, round, cover, [&](int, int) { return colour; });
    }

    // PIXELS are 0xRRGGBB, as many as AT holds.
    void picture(const Box& at, const uint32_t* pixels, float round = 0) {
        paint(at, round, 1, [&](int x, int y) { return pixels[y * at.width + x]; });
    }

    // As many lines as fit in AT, and dots when that is not enough.
    void text(const std::string& words, const Box& at, int size, uint32_t colour, Align align = Align::Left, bool lines = false) {
        std::wstring wide(words.size(), L'\0');
        wide.resize(size_t(MultiByteToWideChar(CP_UTF8, 0, words.data(), int(words.size()), wide.data(), int(wide.size()))));
        if (wide.empty()) return;
        SelectObject(dc_, font(size));
        SetTextColor(dc_, RGB(colour >> 16 & 255, colour >> 8 & 255, colour & 255));
        RECT area{at.x, at.y, at.x + at.width, at.y + at.height};
        const UINT side = align == Align::Left ? DT_LEFT : align == Align::Centre ? DT_CENTER : DT_RIGHT;
        const UINT flow = lines ? DT_WORDBREAK | DT_EDITCONTROL : DT_SINGLELINE | DT_VCENTER;
        DrawTextW(dc_, wide.c_str(), int(wide.size()), &area, side | flow | DT_END_ELLIPSIS | DT_NOPREFIX);
        GdiFlush();
    }

    int widthOf(const std::string& ascii, int size) {
        SelectObject(dc_, font(size));
        SIZE extent{};
        GetTextExtentPoint32A(dc_, ascii.data(), int(ascii.size()), &extent);
        return extent.cx;
    }

    // Into an image of the game's, which has red first. ROUND corners are see-through.
    void copyTo(uint8_t* pixels, uint32_t pitch, float round = 0) const {
        const Box all{0, 0, width_, height_};
        for (int y = 0; y < height_; ++y) {
            auto* row = reinterpret_cast<uint32_t*>(pixels + size_t(pitch) * y);
            const uint32_t* ours = pixels_ + size_t(width_) * y;
            for (int x = 0; x < width_; ++x) row[x] = uint32_t(std::lround(inside(all, x, y, round) * 255)) << 24 | (ours[x] & 0xFF) << 16 | (ours[x] & 0xFF00) | (ours[x] >> 16 & 0xFF);
        }
    }

private:
    static uint32_t blend(uint32_t under, uint32_t over, float cover) {
        const auto part = [&](int shift) {
            const float from = float(under >> shift & 255), to = float(over >> shift & 255);
            return uint32_t(std::lround(from + (to - from) * cover)) << shift;
        };
        return part(16) | part(8) | part(0);
    }

    // How much of a pixel is inside a box with round corners.
    static float inside(const Box& box, int x, int y, float round) {
        if (round <= 0) return 1;
        const float right = std::max({round - float(x) - 0.5f, float(x) + 0.5f - float(box.width) + round, 0.0f});
        const float down = std::max({round - float(y) - 0.5f, float(y) + 0.5f - float(box.height) + round, 0.0f});
        return std::clamp(round + 0.5f - std::hypot(right, down), 0.0f, 1.0f);
    }

    template <typename Colour>
    void paint(const Box& at, float round, float cover, Colour colour) {
        for (int y = std::max(0, -at.y); y < at.height && at.y + y < height_; ++y)
            for (int x = std::max(0, -at.x); x < at.width && at.x + x < width_; ++x) {
                const float part = cover * inside(at, x, y, round);
                uint32_t& pixel = pixels_[size_t(at.y + y) * width_ + at.x + x];
                pixel = part >= 1 ? colour(x, y) : blend(pixel, colour(x, y), part);
            }
    }

    HFONT font(int size) {
        HFONT& made = fonts_[size];
        if (!made)
            made = CreateFontW(-size, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Arial");
        return made;
    }

    const int width_, height_;
    const HDC dc_;
    HBITMAP bitmap_ = nullptr;
    HGDIOBJ before_ = nullptr;
    uint32_t* pixels_ = nullptr;
    std::map<int, HFONT> fonts_;
};
