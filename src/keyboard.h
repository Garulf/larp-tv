// Every key press while the menu is open. ViceHook looks at the keys once per script tick, about 25 times a second,
// and misses the shorter presses of somebody typing.
#pragma once
#include <windows.h>
#include <array>
#include <atomic>
#include <future>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>
#include "game.h"
#include "menu.h"

class Keyboard {
public:
    Keyboard() = default;
    ~Keyboard() { stop(); }
    Keyboard(const Keyboard&) = delete;
    Keyboard& operator=(const Keyboard&) = delete;

    // Returns once keys are being caught, or false when Windows refuses.
    bool start() {
        if (thread_.joinable()) return true;
        std::promise<bool> ready;
        auto isReady = ready.get_future();
        thread_ = std::thread([this, &ready] { run(ready); });
        if (isReady.get()) return true;
        thread_.join();
        return false;
    }

    void stop() {
        if (!thread_.joinable()) return;
        PostThreadMessageW(threadId_, WM_QUIT, 0, 0);
        thread_.join();
        std::lock_guard lock(mutex_);
        pressed_.clear();
    }

    bool isRunning() const { return thread_.joinable(); }
    bool isAnyHeld() const { return held_ > 0; }
    std::vector<Key> take() {
        std::lock_guard lock(mutex_);
        return std::exchange(pressed_, {});
    }

private:
    static constexpr size_t kMostWaiting = 256;

    void run(std::promise<bool>& ready) {
        MSG message;
        PeekMessageW(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE);  // makes the queue that stop() posts to
        threadId_ = GetCurrentThreadId();
        isDown_ = {};
        held_ = 0;
        current_ = this;
        const HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, onEvent, GetModuleHandleW(nullptr), 0);
        ready.set_value(hook != nullptr);
        if (!hook) return;
        while (GetMessageW(&message, nullptr, 0, 0) > 0) DispatchMessageW(&message);
        UnhookWindowsHookEx(hook);
        current_ = nullptr;
    }

    static LRESULT CALLBACK onEvent(int code, WPARAM what, LPARAM event) {
        if (code == HC_ACTION && current_)
            current_->note(*reinterpret_cast<const KBDLLHOOKSTRUCT*>(event), what == WM_KEYDOWN || what == WM_SYSKEYDOWN);
        return CallNextHookEx(nullptr, code, what, event);
    }

    void note(const KBDLLHOOKSTRUCT& event, bool down) {
        if (event.vkCode >= isDown_.size()) return;
        const bool wasDown = std::exchange(isDown_[event.vkCode], down);
        held_ += int(down) - int(wasDown);
#ifdef TV_KEYLOG
        game::log("key %02lx scan %02lx flags %02lx %s, held %d", event.vkCode, event.scanCode, event.flags, down ? "down" : "up", held_.load());
#endif
        const HWND front = GetForegroundWindow();
        if (!down || (wasDown && !repeats(event.vkCode)) || !isOurs(front)) return;
        Key key{event.vkCode, "", (isDown_[VK_LCONTROL] || isDown_[VK_RCONTROL]) && !isDown_[VK_RMENU]};
        key.text = textOf(event, GetKeyboardLayout(GetWindowThreadProcessId(front, nullptr)));
        std::lock_guard lock(mutex_);
        if (pressed_.size() < kMostWaiting) pressed_.push_back(std::move(key));
    }

    // Held down, these act again and again; Enter, Escape and Delete act once.
    static bool repeats(DWORD code) { return code != VK_RETURN && code != VK_ESCAPE && code != VK_DELETE; }

    static bool isOurs(HWND window) {
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        return process == GetCurrentProcessId();
    }

    std::string textOf(const KBDLLHOOKSTRUCT& event, HKL layout) const {
        constexpr UINT kLeaveDeadKeysAlone = 4;
        BYTE state[256] = {};
        const auto hold = [&](int code) { state[code] = 0x80; };
        if (isDown_[VK_LSHIFT] || isDown_[VK_RSHIFT] || isDown_[VK_SHIFT]) hold(VK_SHIFT);
        if (isDown_[VK_LCONTROL] || isDown_[VK_RCONTROL]) hold(VK_CONTROL);
        if (isDown_[VK_LMENU]) hold(VK_MENU);
        if (isDown_[VK_RMENU]) hold(VK_MENU), hold(VK_CONTROL);  // AltGr, which types the @ on many keyboards
        wchar_t wide[8];
        const int letters = ToUnicodeEx(event.vkCode, event.scanCode, state, wide, 8, kLeaveDeadKeysAlone, layout);
        if (letters <= 0) return "";
        char text[32];
        return std::string(text, WideCharToMultiByte(CP_UTF8, 0, wide, letters, text, sizeof text, nullptr, nullptr));
    }

    static inline thread_local Keyboard* current_ = nullptr;
    std::array<bool, 256> isDown_{};  // only the hook's thread uses it
    std::atomic<int> held_{0};
    DWORD threadId_ = 0;
    std::mutex mutex_;
    std::vector<Key> pressed_;
    std::thread thread_;
};
