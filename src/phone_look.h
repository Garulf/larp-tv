// How the app on the phone looks. The phone's screen is 512 by 1024 pixels.
#pragma once
#include <array>
#include <functional>
#include "canvas.h"
#include "icon.h"
#include "phone_pages.h"
#include "spinner.h"

namespace phone {

constexpr int kWidth = 512, kHeight = 1024, kPreviewWidth = 192, kPreviewHeight = 108;
using Preview = std::vector<uint32_t>;  // empty when the video has none

struct Foot {
    std::string head, words;
};

class Look {
public:
    static size_t rowsShown(bool inChannel) { return size_t((kFootTop - kListTop) / rowHeight(inChannel)); }

    // PREVIEW gives a video's picture, or null while it is not there.
    void draw(Canvas& canvas, const Pages& pages, const Foot& foot, uint64_t now, const std::function<const Preview*(const std::string&)>& preview) const {
        canvas.box({0, 0, kWidth, kHeight}, kBack);
        drawHead(canvas, pages);
        if (pages.onLink()) return drawLink(canvas, pages.app());
        if (pages.onControls()) return drawControls(canvas, *pages.casting(), pages.button(), preview(pages.casting()->video));
        const int high = rowHeight(pages.inChannel());
        const size_t shown = rowsShown(pages.inChannel()), count = pages.rows().size();
        for (size_t i = pages.first(); i < count && i < pages.first() + shown; ++i) {
            const Canvas::Box at{kSide / 2, kListTop + high * int(i - pages.first()), kWidth - kSide, high - 4};
            if (i == pages.selected()) {
                canvas.box(at, kRed, 12);
                canvas.box({at.x + 5, at.y, at.width - 5, at.height}, kChosen, 10);
            }
            pages.inChannel() ? drawVideo(canvas, pages.rows()[i], at, preview) : drawChannel(canvas, pages.rows()[i], at);
        }
        if (count > shown) {
            const int track = high * int(shown), size = std::max(40, int(size_t(track) * shown / count));
            const int down = int(size_t(track - size) * pages.first() / (count - shown));
            canvas.box({kWidth - 7, kListTop + down, 4, size}, kFaint, 2);
        }
        if (pages.isLoading()) drawSpinner(canvas, now);
        const std::string problem = pages.problem();
        if (!problem.empty()) canvas.text(problem, {40, 400, kWidth - 80, 200}, 26, kSoft, Canvas::Align::Centre, true);
        canvas.box({0, kFootTop, kWidth, kHeight - kFootTop}, kBar);
        canvas.text(foot.head, {kSide, kFootTop + 10, kWidth - 2 * kSide, 26}, 20, kRed);
        canvas.text(foot.words, {kSide, kFootTop + 38, kWidth - 2 * kSide, 66}, 26, kWhite, Canvas::Align::Left, true);
    }

private:
    static constexpr uint32_t kBack = 0x0F0F12, kBar = 0x1D1D22, kChosen = 0x44444F, kWhite = 0xFFFFFF, kSoft = 0xB4B4BE, kFaint = 0x70707C, kRed = 0xFF4650;
    static constexpr int kListTop = 116, kFootTop = 910, kSide = 24;
    static constexpr int kMargin = 32, kInside = kWidth - 2 * kMargin;

    static int rowHeight(bool inChannel) { return inChannel ? 130 : 79; }

    static void drawHead(Canvas& canvas, const Pages& pages) {
        canvas.box({0, 0, kWidth, kListTop - 8}, kBar);
        static const auto small = smallIcon();
        canvas.picture({kSide, 26, kIcon, kIcon}, small.data(), kIcon / 2.0f);
        canvas.text(pages.onLink() ? "Your real phone" : pages.onControls() ? "Casting to TV" : pages.inChannel() ? pages.title() : "Channels", {kSide + kIcon + 18, 20, kWidth - kIcon - 2 * kSide - 18, 68}, 38, kWhite);
    }

    static void drawChannel(Canvas& canvas, const Pages::Row& row, const Canvas::Box& at) {
        const int middle = at.y + at.height / 2;
        if (row.kind == Pages::Kind::Channel) {
            static constexpr uint32_t kColours[] = {0xF4514B, 0x7B40B0, 0x00609A, 0x008A5A, 0xEF7000, 0x455C7A};
            uint32_t sum = 0;
            for (const char c : row.url) sum = sum * 31 + uint8_t(c);
            canvas.box({at.x + 14, middle - 25, 50, 50}, kColours[sum % std::size(kColours)], 25);
            canvas.text(firstLetter(row.label), {at.x + 14, middle - 25, 50, 50}, 28, kWhite, Canvas::Align::Centre);
        }
        canvas.text(row.label, {at.x + 80, at.y, at.width - 80 - (row.isOn ? 84 : 14), at.height}, 29, row.kind == Pages::Kind::Channel ? kWhite : kSoft);
        if (row.isOn) drawTag(canvas, at.x + at.width - 74, middle - 15, row.kind == Pages::Kind::Link ? "LINKED" : "ON TV");
    }

    static void drawVideo(Canvas& canvas, const Pages::Row& row, const Canvas::Box& at, const std::function<const Preview*(const std::string&)>& preview) {
        const Canvas::Box picture{at.x + 9, at.y + (at.height - kPreviewHeight) / 2, kPreviewWidth, kPreviewHeight};
        const Canvas::Box words{picture.x + kPreviewWidth + 14, picture.y, at.width - kPreviewWidth - 36, kPreviewHeight};
        if (row.kind == Pages::Kind::Everything) {
            canvas.box(picture, 0xB4101C, 10);
            canvas.text("What's on", picture, 30, kWhite, Canvas::Align::Centre);
        } else {
            const Preview* pixels = preview(row.url);
            pixels && !pixels->empty() ? canvas.picture(picture, pixels->data(), 10) : canvas.box(picture, 0x2A2A31, 10);
            const std::string time = length(row.seconds);
            const int wide = canvas.widthOf(time, 19) + 12;
            canvas.box({picture.x + picture.width - wide - 6, picture.y + picture.height - 32, wide, 26}, 0x000000, 5, 0.8f);
            canvas.text(time, {picture.x + picture.width - wide - 6, picture.y + picture.height - 32, wide, 26}, 19, kWhite, Canvas::Align::Centre);
        }
        canvas.text(row.label, {words.x, words.y, words.width, row.isOn ? 74 : words.height}, 23, kWhite, Canvas::Align::Left, true);
        if (row.isOn) drawTag(canvas, words.x, words.y + words.height - 30, "ON TV");
    }

    static void drawLink(Canvas& canvas, const AppLink& app) {
        canvas.text("Cast to this TV from the YouTube app on your real phone.", {kMargin, 150, kInside, 110}, 29, kWhite, Canvas::Align::Left, true);
        canvas.text("In the app: the cast icon, then Add a device.", {kMargin, 270, kInside, 80}, 25, kSoft, Canvas::Align::Left, true);
        canvas.box({kMargin, 380, kInside, 150}, kBar, 14);
        const std::string code = grouped(app.code), words = !app.problem.empty() ? app.problem : code.empty() ? "Asking YouTube..." : code;
        canvas.text(words, {kMargin + 12, code.empty() ? 420 : 380, kInside - 24, code.empty() ? 80 : 150}, code.empty() ? 25 : 48, kWhite, Canvas::Align::Centre, code.empty());
        canvas.text("The code is good for five minutes. The app remembers this TV after that.", {kMargin, 556, kInside, 80}, 23, kSoft, Canvas::Align::Left, true);
        if (app.phones.empty()) return;
        canvas.text("Linked now", {kMargin, 690, kInside, 30}, 23, kRed);
        canvas.text(app.phones, {kMargin, 726, kInside, 120}, 29, kWhite, Canvas::Align::Left, true);
    }

    static void drawControls(Canvas& canvas, const Casting& casting, size_t chosen, const Preview* preview) {
        const Canvas::Box picture{kMargin, 144, kInside, kInside * kPreviewHeight / kPreviewWidth};
        preview && !preview->empty() ? canvas.picture(picture, enlarged(*preview, picture).data(), 14) : canvas.box(picture, 0x2A2A31, 14);
        canvas.text(casting.title, {kMargin, 416, kInside, 76}, 29, kWhite, Canvas::Align::Left, true);
        canvas.text(casting.channel, {kMargin, 496, kInside, 32}, 23, kSoft);

        const int done = casting.seconds ? std::clamp(int(int64_t(kInside) * casting.position / casting.seconds), 0, kInside) : 0;
        canvas.box({kMargin, 560, kInside, 8}, kChosen, 4);
        canvas.box({kMargin, 560, done, 8}, kRed, 4);
        canvas.box({kMargin + done - 11, 553, 22, 22}, kRed, 11);
        canvas.text(casting.isLoading ? "Loading..." : length(casting.position), {kMargin, 582, kInside, 30}, 22, kSoft);
        canvas.text(length(casting.seconds), {kMargin, 582, kInside, 30}, 22, kSoft, Canvas::Align::Right);

        for (size_t i = 0; i < Pages::kButtons.size(); ++i) {
            const int middle = kMargin + kInside * int(2 * i + 1) / int(2 * Pages::kButtons.size());
            const uint32_t ink = i == chosen ? kBack : kWhite;
            canvas.box({middle - 44, 648, 88, 88}, i == chosen ? kWhite : kChosen, 44);
            drawSign(canvas, Pages::kButtons[i], casting.isPaused, middle, 692, ink);
        }
        canvas.text(nameOf(Pages::kButtons[chosen], casting.isPaused), {kMargin, 750, kInside, 36}, 25, kWhite, Canvas::Align::Centre);

        canvas.box({kMargin, 838, kInside, 2}, kChosen);
        canvas.text("TV volume", {kMargin, 862, kInside, 32}, 23, kSoft);
        canvas.text(std::to_string(casting.volume) + "%", {kMargin, 862, kInside, 32}, 23, kSoft, Canvas::Align::Right);
        canvas.box({kMargin, 908, kInside, 8}, kChosen, 4);
        canvas.box({kMargin, 908, kInside * casting.volume / 100, 8}, kWhite, 4);
    }

    static const char* nameOf(Act button, bool isPaused) {
        switch (button) {
            case Act::JumpBack: return "Back 10 seconds";
            case Act::JumpOn: return "Forward 10 seconds";
            case Act::Off: return "Stop casting";
            default: return isPaused ? "Play" : "Pause";
        }
    }

    static void drawSign(Canvas& canvas, Act button, bool isPaused, int x, int y, uint32_t ink) {
        if (button == Act::JumpBack || button == Act::JumpOn)
            return canvas.text(button == Act::JumpBack ? "-10" : "+10", {x - 44, y - 44, 88, 88}, 30, ink, Canvas::Align::Centre);
        if (button == Act::Off) return canvas.box({x - 15, y - 15, 30, 30}, ink, 4);
        if (!isPaused) return canvas.box({x - 16, y - 18, 11, 36}, ink, 2), canvas.box({x + 5, y - 18, 11, 36}, ink, 2);
        for (int right = 0; right < 34; ++right) canvas.box({x - 13 + right, y - 20 + right * 20 / 34, 1, 2 * (20 - right * 20 / 34)}, ink);
    }

    static std::vector<uint32_t> enlarged(const Preview& from, const Canvas::Box& to) {
        std::vector<uint32_t> pixels(size_t(to.width) * to.height);
        const auto place = [](int at, int size, int sizeFrom) { return std::clamp((float(at) + 0.5f) * float(sizeFrom) / float(size) - 0.5f, 0.0f, float(sizeFrom - 1)); };
        for (int y = 0; y < to.height; ++y)
            for (int x = 0; x < to.width; ++x) {
                const float across = place(x, to.width, kPreviewWidth), down = place(y, to.height, kPreviewHeight);
                const int left = int(across), top = int(down), right = std::min(left + 1, kPreviewWidth - 1), bottom = std::min(top + 1, kPreviewHeight - 1);
                const float toRight = across - float(left), toBottom = down - float(top);
                uint32_t pixel = 0;
                for (int shift = 0; shift < 24; shift += 8) {
                    const auto part = [&](int column, int row) { return float(from[size_t(row) * kPreviewWidth + column] >> shift & 255); };
                    const float above = part(left, top) * (1 - toRight) + part(right, top) * toRight;
                    const float below = part(left, bottom) * (1 - toRight) + part(right, bottom) * toRight;
                    pixel |= uint32_t(above * (1 - toBottom) + below * toBottom + 0.5f) << shift;
                }
                pixels[size_t(y) * to.width + x] = pixel;
            }
        return pixels;
    }

    static void drawTag(Canvas& canvas, int x, int y, const char* words) {
        canvas.box({x - 3, y, 70, 30}, kRed, 6);
        canvas.text(words, {x - 3, y, 70, 30}, 17, kWhite, Canvas::Align::Centre);
    }

    static void drawSpinner(Canvas& canvas, uint64_t now) {
        const spinner::Arc arc = spinner::arcAt(now);
        for (int y = 0; y < spinner::kSize; y += 2)
            for (int x = 0; x < spinner::kSize; x += 2)
                if (const uint8_t shade = spinner::shade(arc, x, y)) canvas.box({kWidth / 2 - spinner::kSize / 4 + x / 2, 500 + y / 2, 1, 1}, kWhite, 0, shade / 255.0f);
    }

    static std::string firstLetter(const std::string& name) {
        size_t end = name.empty() ? 0 : 1;
        while (end < name.size() && (uint8_t(name[end]) & 0xC0) == 0x80) ++end;
        return name.substr(0, end);
    }

    static constexpr int kIcon = icon::kSize / 2;
    static std::array<uint32_t, kIcon * kIcon> smallIcon() {
        std::array<uint32_t, kIcon * kIcon> pixels;
        for (int y = 0; y < kIcon; ++y)
            for (int x = 0; x < kIcon; ++x) {
                uint32_t red = 0, green = 0, blue = 0;
                for (int i = 0; i < 4; ++i) {
                    const uint32_t from = icon::pixel(x * 2 + i % 2, y * 2 + i / 2);
                    red += from & 255, green += from >> 8 & 255, blue += from >> 16 & 255;
                }
                pixels[size_t(y) * kIcon + x] = red / 4 << 16 | green / 4 << 8 | blue / 4;
            }
        return pixels;
    }
};

}  // namespace phone
