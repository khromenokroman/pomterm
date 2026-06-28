#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>

#include "ftxui/component/component.hpp"
#include "ftxui/component/event.hpp"
#include "ftxui/component/screen_interactive.hpp"
#include "ftxui/dom/elements.hpp"

using namespace ftxui;

enum class Phase { Work, ShortBreak, LongBreak };

constexpr int WORK_SECS = 25 * 60;
constexpr int SHORT_BREAK_SECS = 5 * 60;
constexpr int LONG_BREAK_SECS = 15 * 60;
constexpr int CYCLE_LEN = 4;

struct AppState {
    Phase phase = Phase::Work;
    int pomodoros = 0;
    int total_secs = WORK_SECS;
    int remaining_secs = WORK_SECS;
    bool running = false;
};

void play_sound() {
    std::thread([] {
        static const char* const cmds[] = {
            "pw-play /usr/share/sounds/freedesktop/stereo/complete.oga 2>/dev/null",
            "paplay /usr/share/sounds/freedesktop/stereo/complete.oga 2>/dev/null",
            "aplay /usr/share/sounds/alsa/Front_Center.wav 2>/dev/null",
            nullptr,
        };
        for (int i = 0; cmds[i]; i++)
            if (system(cmds[i]) == 0) return; // NOLINT
        write(STDOUT_FILENO, "\a\a\a", 3);
        write(STDERR_FILENO, "\a\a\a", 3);
    }).detach();
}

void advance_phase(AppState& s) {
    play_sound();
    if (s.phase == Phase::Work) {
        s.pomodoros++;
        if (s.pomodoros % CYCLE_LEN == 0) {
            s.phase = Phase::LongBreak;
            s.total_secs = LONG_BREAK_SECS;
        } else {
            s.phase = Phase::ShortBreak;
            s.total_secs = SHORT_BREAK_SECS;
        }
    } else {
        s.phase = Phase::Work;
        s.total_secs = WORK_SECS;
    }
    s.remaining_secs = s.total_secs;
    s.running = false;
}

std::string fmt_time(int secs) {
    char buf[6];
    snprintf(buf, sizeof(buf), "%02d:%02d", secs / 60, secs % 60);
    return buf;
}

int main() {
    auto screen = ScreenInteractive::Fullscreen();

    AppState st;
    std::mutex mtx;
    bool stop_timer = false;

    std::thread timer_thread([&] {
        while (true) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            {
                std::lock_guard lock(mtx);
                if (stop_timer) break;
                if (st.running) {
                    if (st.remaining_secs > 0) st.remaining_secs--;
                    if (st.remaining_secs == 0) advance_phase(st);
                }
            }
            screen.PostEvent(Event::Custom);
        }
    });

    auto renderer = Renderer([&] {
        AppState s;
        {
            std::lock_guard lock(mtx);
            s = st;
        }

        Color col;
        std::string phase_label;
        switch (s.phase) {
            case Phase::Work:
                col = Color::Red;
                phase_label = "РАБОТА";
                break;
            case Phase::ShortBreak:
                col = Color::Green;
                phase_label = "ПЕРЕРЫВ";
                break;
            case Phase::LongBreak:
                col = Color::Blue;
                phase_label = "ДОЛГИЙ ОТДЫХ";
                break;
        }

        float progress = (s.total_secs > 0) ? 1.0f - static_cast<float>(s.remaining_secs) / s.total_secs : 1.0f;

        int in_cycle = s.pomodoros % CYCLE_LEN;
        Elements dots;
        for (int i = 0; i < CYCLE_LEN; i++) {
            bool done = (i < in_cycle);
            dots.push_back(text(done ? "  ◉" : "  ○") | color(done ? Color::Red : Color::GrayLight));
        }
        dots.push_back(text("  "));

        int cycle_num = s.pomodoros / CYCLE_LEN + 1;

        auto widget = vbox({
                          text(""),
                          text("P O M O D O R O") | bold | color(col) | center,
                          text(""),
                          separatorHeavy(),
                          text(""),
                          hbox(std::move(dots)) | center,
                          text("Цикл " + std::to_string(cycle_num) + "  |  Всего: " + std::to_string(s.pomodoros)) | center | color(Color::GrayLight),
                          text(""),
                          text("[ " + phase_label + " ]") | bold | color(col) | center,
                          text(""),
                          text(fmt_time(s.remaining_secs)) | bold | center | color(col),
                          text(""),
                          hbox({
                              text(" "),
                              gauge(progress) | color(col) | flex,
                              text(" "),
                          }),
                          text(""),
                          text(s.running ? "  ▶  РАБОТАЕТ  " : "  ⏸  ПАУЗА  ") | bold | color(s.running ? Color::Green : Color::Yellow) | center,
                          text(""),
                          separatorHeavy(),
                          hbox({
                              text(" ПРОБЕЛ") | bold,
                              text(":пауза   "),
                              text("R") | bold,
                              text(":сброс   "),
                              text("N") | bold,
                              text(":след.фаза   "),
                              text("Q") | bold,
                              text(":выход "),
                          }) | center,
                      }) |
                      border | size(WIDTH, GREATER_THAN, 52);

        return vbox({
            filler(),
            hbox({filler(), std::move(widget), filler()}),
            filler(),
        });
    });

    auto handler = CatchEvent(renderer, [&](Event e) {
        if (e == Event::Character(' ')) {
            std::lock_guard lock(mtx);
            st.running = !st.running;
            return true;
        }
        if (e == Event::Character('r') || e == Event::Character('R')) {
            std::lock_guard lock(mtx);
            st.remaining_secs = st.total_secs;
            st.running = false;
            return true;
        }
        if (e == Event::Character('n') || e == Event::Character('N')) {
            std::lock_guard lock(mtx);
            advance_phase(st);
            return true;
        }
        if (e == Event::Character('q') || e == Event::Character('Q') || e == Event::Escape) {
            {
                std::lock_guard lock(mtx);
                stop_timer = true;
            }
            screen.ExitLoopClosure()();
            return true;
        }
        return false;
    });

    screen.Loop(handler);
    timer_thread.join();

    return 0;
}
