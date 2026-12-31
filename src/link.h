// The connection to the helper, on a thread of its own.
#pragma once
#include <winsock2.h>
#include <windows.h>
#include <atomic>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include "cast.h"
#include "phone_look.h"
#include "ticks.h"

class Link {
public:
    Link(ticks::Queue& queue, uint16_t port) : queue_(queue), port_(port), thread_([this] { run(); }) {}
    ~Link() {
        ending_ = true;
        SetEvent(ended_);
        queue_.close();
        hangUp();
        thread_.join();
        CloseHandle(ended_);
    }
    Link(const Link&) = delete;
    Link& operator=(const Link&) = delete;

    bool connected() const { return connected_; }

    // Never blocks for long: commands are a few bytes and the helper always reads them.
    void say(const std::string& line) {
        std::lock_guard lock(mutex_);
        const std::string text = line + "\n";
        if (socket_ != INVALID_SOCKET) send(socket_, text.data(), int(text.size()), 0);
    }

    std::optional<std::vector<ticks::Channel>> takeChannels() {
        std::lock_guard lock(mutex_);
        return std::exchange(channels_, std::nullopt);
    }
    std::string status() const {
        std::lock_guard lock(mutex_);
        return status_;
    }
    std::vector<phone::Listing> takeListings() {
        std::lock_guard lock(mutex_);
        return std::exchange(listings_, {});
    }
    std::vector<std::pair<std::string, phone::Preview>> takePreviews() {
        std::lock_guard lock(mutex_);
        return std::exchange(previews_, {});
    }
    std::vector<cast::Command> takeCommands() {
        std::lock_guard lock(mutex_);
        return std::exchange(commands_, {});
    }
    phone::AppLink appLink() const {
        std::lock_guard lock(mutex_);
        return appLink_;
    }
    // Once, when the cast of GENERATION is over: "" when the video ended, or why it could not be played.
    std::optional<std::string> takeEnd(uint32_t generation) {
        std::lock_guard lock(mutex_);
        if (!end_ || end_->first != generation) return {};
        return std::exchange(end_, std::nullopt)->second;
    }
    void setStatus(const std::string& text) {
        std::lock_guard lock(mutex_);
        status_ = text;
    }

private:
    static constexpr int kRetryMs = 2000;

    void run() {
        WSADATA data;
        if (WSAStartup(MAKEWORD(2, 2), &data)) return;
        while (!ending_) {
            if (dial()) {
                say("larp-tv 1\nlist");
                connected_ = true;
                while (!ending_ && hear()) {}
                connected_ = false;
                forgetApp();
                hangUp();
            }
            WaitForSingleObject(ended_, kRetryMs);
        }
        WSACleanup();
    }

    void forgetApp() {
        std::lock_guard lock(mutex_);
        channels_.emplace();
        appLink_ = {};
        commands_.clear();
    }

    bool dial() {
        const SOCKET dialed = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (dialed == INVALID_SOCKET) return false;
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(port_);
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (connect(dialed, reinterpret_cast<sockaddr*>(&address), sizeof address)) {
            closesocket(dialed);
            return false;
        }
        std::lock_guard lock(mutex_);
        socket_ = dialed;
        return true;
    }

    // shutdown first: it wakes a recv that is waiting on another thread.
    void hangUp() {
        std::lock_guard lock(mutex_);
        if (socket_ == INVALID_SOCKET) return;
        shutdown(socket_, SD_BOTH);
        if (std::this_thread::get_id() == thread_.get_id()) {
            closesocket(socket_);
            socket_ = INVALID_SOCKET;
        }
    }

    bool hear() {
        return ticks::receive(
            queue_,
            [this](void* out, size_t size) {
                auto* at = static_cast<char*>(out);
                while (size) {
                    const int got = recv(socket_, at, int(size), 0);
                    if (got <= 0) return false;
                    at += got;
                    size -= got;
                }
                return true;
            },
            [this](char kind, uint32_t generation, std::string text) {
                const bool current = generation == 0 || generation == queue_.generation();
                std::lock_guard lock(mutex_);
                if (kind == 'L') channels_ = ticks::parseChannels(text);
                if (kind == 'S' && current) status_ = std::move(text);
                if (kind == 'E') end_ = {generation, std::move(text)};
                if (kind == 'C') commands_.push_back(cast::parseCommand(text));
                if (kind == 'K') appLink_ = phone::parseAppLink(text);
                if (kind == 'V') listings_.push_back(phone::parseListing(text));
                if (kind == 'P') previews_.push_back(previewOf(text));
            });
    }

    static std::pair<std::string, phone::Preview> previewOf(const std::string& text) {
        const size_t end = std::min(text.find('\n'), text.size());
        phone::Preview pixels(size_t(phone::kPreviewWidth) * phone::kPreviewHeight);
        const size_t bytes = pixels.size() * sizeof pixels[0];
        if (text.size() != end + 1 + bytes) return {text.substr(0, end), {}};
        memcpy(pixels.data(), text.data() + end + 1, bytes);
        return {text.substr(0, end), std::move(pixels)};
    }

    ticks::Queue& queue_;
    const uint16_t port_;
    const HANDLE ended_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    mutable std::mutex mutex_;
    SOCKET socket_ = INVALID_SOCKET;
    std::optional<std::vector<ticks::Channel>> channels_;
    std::vector<phone::Listing> listings_;
    std::vector<cast::Command> commands_;
    phone::AppLink appLink_;
    std::vector<std::pair<std::string, phone::Preview>> previews_;
    std::optional<std::pair<uint32_t, std::string>> end_;
    std::string status_;
    std::atomic<bool> ending_{false}, connected_{false};
    std::thread thread_;
};
