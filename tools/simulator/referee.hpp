#pragma once
#include <rm2027/api/server.h>

// One blue infantry round. N skips to the next phase; P toggles the referee clock.
class Referee {
public:
    void reset(double now);
    void advance(double now);
    void pause(double now);
    void tick(double now);
    void publish(rm2027::Server&, double now);
    const char* phase() const;
    bool paused() const { return paused_; }
    int remaining() const;
private:
    int stage_{1};
    double elapsed_{}, last_{}, paused_at_{};
    double game_at_{}, robot_at_{}, teams_at_{};
    bool paused_{}, scripted_pause_{};
};
