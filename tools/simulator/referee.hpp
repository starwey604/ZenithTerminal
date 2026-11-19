#pragma once
#include <rm2027/api/server.h>

// One blue infantry round. N skips to the next phase; P toggles the referee clock.
class Referee {
public:
    void reset(double now);
    void operations(double now);
    void change_readback() { override_ = !override_; }
    void toggle_supply();
    void defeat();
    void select(unsigned chassis, unsigned shooter, double now);
    void redeem(unsigned type, unsigned quantity);
    bool override_selection() const { return override_; }
    bool in_supply() const { return supply_; }
    void advance(double now);
    void pause(double now);
    void tick(double now);
    void publish(rm2027::Server&, double now);
    const char* phase() const;
    bool paused() const { return paused_; }
    int remaining() const;
private:
    int stage_{1};
    bool operations_{}, override_{}, supply_{}, revived_{};
    int chassis_{1}, shooter_{1}, next_chassis_{}, next_shooter_{}, gold_{240}, credit_{};
    double apply_at_{}, died_at_{};
    int deaths_{};
    bool dead_{};
    int max_health() const { return chassis_ == 1 ? 350 : 300; }
    double elapsed_{}, last_{}, paused_at_{};
    double game_at_{}, robot_at_{}, teams_at_{};
    bool paused_{}, scripted_pause_{};
};
