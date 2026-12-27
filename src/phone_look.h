// The small pictures of the app on the phone: the faces of channels, the previews of videos and the signs on buttons.
#pragma once
#include <functional>
#include "canvas.h"
#include "phone_icon.h"
#include "phone_pages.h"

namespace phone {

constexpr int kPreviewWidth = 384, kPreviewHeight = 216;
using Preview = std::vector<uint32_t>;  // empty when the video has none

class Look {
public:
    static PhonePictures::Size sizeOf(std::string_view name) {
        if (name.starts_with("PREVIEW")) return {kPreviewWidth, kPreviewHeight};
        if (name.find("_FACE_") != name.npos) return {kFace, kFace};
        return {kSign, kSign};
    }

    bool isMade() const { return face_.isMade() && sign_.isMade() && preview_.isMade(); }

    void drawFace(const std::string& name, const ticks::Channel& channel) {
        face_.box({0, 0, kFace, kFace}, colourOf(channel));
        face_.text(firstLetter(channel.name), {0, 0, kFace, kFace}, 54, kWhite, Canvas::Align::Centre);
        give(name, face_, kFace / 2.0f);
    }

    void drawPreview(const std::string& name, const Preview* pixels) {
        const Canvas::Box all{0, 0, kPreviewWidth, kPreviewHeight};
        pixels && !pixels->empty() ? preview_.picture(all, pixels->data()) : preview_.box(all, 0xD5D5DA);
        give(name, preview_, 10);
    }

    void drawButtons() {
        const auto plain = [&](const std::string& name, const std::string& words, int size) {
            drawButton(name, false, [&] { sign_.text(words, {0, 0, kSign, kSign}, size, kInk, Canvas::Align::Centre); });
        };
        plain("JUMP_BACK", "-10", 52);
        plain("JUMP_ON", "+10", 52);
        drawButton("STOP", false, [&] { sign_.box({54, 54, 52, 52}, kInk, 6); });
        drawButton("QUIETER", false, [&] { sign_.box({48, 74, 64, 12}, kInk, 2); });
        drawButton("LOUDER", false, [&] {
            sign_.box({48, 74, 64, 12}, kInk, 2);
            sign_.box({74, 48, 12, 64}, kInk, 2);
        });
        drawButton("LINK_ICON", true, [&] {
            sign_.box({56, 34, 48, 92}, kWhite, 9);
            sign_.box({62, 46, 36, 62}, kRed, 2);
        });
        drawMain(false);
    }

    void drawMain(bool isPaused) {
        drawButton("MAIN", true, [&] {
            if (isPaused) return drawPlay();
            sign_.box({56, 50, 17, 60}, kWhite, 3);
            sign_.box({87, 50, 17, 60}, kWhite, 3);
        });
    }

private:
    static constexpr int kFace = 96, kSign = 160;
    static constexpr uint32_t kWhite = 0xFFFFFF, kInk = 0x202024, kQuiet = 0xDFDFE4, kRed = 0xE0202B;

    static uint32_t colourOf(const ticks::Channel& channel) {
        static constexpr uint32_t kColours[] = {0xF4514B, 0x7B40B0, 0x00609A, 0x008A5A, 0xEF7000, 0x455C7A};
        uint32_t sum = 0;
        for (const char c : channel.url) sum = sum * 31 + uint8_t(c);
        return kColours[sum % std::size(kColours)];
    }

    static void give(const std::string& name, const Canvas& canvas, float round) {
        PhonePictures::draw(name, [&](uint8_t* pixels, uint32_t pitch) { canvas.copyTo(pixels, pitch, round); });
    }

    void drawButton(const std::string& name, bool isMain, const std::function<void()>& sign) {
        sign_.box({0, 0, kSign, kSign}, isMain ? kRed : kQuiet);
        sign();
        give(name, sign_, kSign / 2.0f);
    }

    void drawPlay() {
        constexpr int kLeft = 60, kWidth = 50;
        for (int right = 0; right < kWidth; ++right) {
            const int half = 32 * (kWidth - right) / kWidth;
            sign_.box({kLeft + right, kSign / 2 - half, 1, 2 * half}, kWhite);
        }
    }

    static std::string firstLetter(const std::string& name) {
        size_t end = name.empty() ? 0 : 1;
        while (end < name.size() && (uint8_t(name[end]) & 0xC0) == 0x80) ++end;
        return name.substr(0, end);
    }

    Canvas face_{kFace, kFace}, sign_{kSign, kSign}, preview_{kPreviewWidth, kPreviewHeight};
};

}  // namespace phone
