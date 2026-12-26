// Player and world options.
#pragma once

// All options work at runtime only: nothing is written to the save, and MT_ExtrasOff() puts everything back.
enum {
    O_GOD,
    O_INVISIBLE,
    O_NOWEAR,
    O_INSTANT,
    O_STAMINA,
    O_HEADSHOT,
    O_JUMP,
    O_JUMPS,
    O_SPEED,
    O_GLIDE,
    O_DEAL,
    O_TAKE,
    O_RELOAD,
    O_MACHINE,
    O_WEAR,
    O_GEAR1,
    O_GEAR2,
    O_GEAR3,
    O_TIME,
    O_CALM,
    O_WEATHER,
    O_FUEL,
    O_HEAT,
    OPTIONS
};

inline constexpr double kOff[OPTIONS] = {
    0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 100, 1, 0, 0, 1, 1, 1, 0, 0, 0, 100, 1,
};

struct Extras {
    double v[OPTIONS];

    bool On(int o) const { return v[o] != kOff[o]; }

    bool guest = false;
};

void MT_Extras(const Extras& x);

// Puts everything back to the values of the game.
void MT_ExtrasOff();
