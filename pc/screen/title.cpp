// The title screen goes straight to the Mario game (user's choice, 2026-11-28: only the Mario game
// is played, any button on the title goes to the file select).
//
// The game's first menu (Mario Game, Mario vs. Luigi, Minigames, Options, on the bottom screen) is
// passed through out of sight: while the window shows the title screen, the program presses A for
// the game there (the cursor starts on Mario Game, and the player's own keys do not reach that
// menu), and the game slides its file select in. The player's first button then shows the file
// select, already in place, and is not passed on to it. B on the file select goes back to the
// title screen, which waits for a button again.
//
// Copyright (C) 2026 the nsmb-ds-recomp authors. GPL-3.0-or-later.
#include "title.h"

#include <cstdio>

#include "extra.h"
#include "state.h"

namespace nsmb
{
namespace
{
const uint32_t kKeyA = 1u << 0;

bool enabled = true;
bool entered = false;   // the player pressed a button on the title: the file select is shown
bool pending = false;   // pressed before the file select was in place
bool swallow = false;   // the keys (or touch) of that press are held back until let go
uint32_t pulse = 0;
uint32_t prevKeys = 0;
bool hold = false;
bool touchOk = true;
}

void TitleSaveExtra(ExtraWriter& w)
{
    w.Put(entered);
    w.Put(pending);
    w.Put(swallow);
    w.Put(pulse);
    w.Put(hold);
}

bool TitleLoadExtra(ExtraReader& r)
{
    bool e = false, p = false, s = false, h = false;
    uint32_t pu = 0;
    r.Get(e);
    r.Get(p);
    r.Get(s);
    r.Get(pu);
    r.Get(h);
    if (!r.ok) return false;
    entered = e;
    pending = p;
    swallow = s;
    pulse = pu;
    hold = h;
    // (the keys held now are the player's of now: a button held through the load is not a press)
    prevKeys = ~0u;
    return true;
}

void SetTitleSkip(bool on) { enabled = on; }
bool TitleHoldsLogo() { return hold; }
bool TitleTouch() { return touchOk; }

uint32_t TitleKeys(const GameState& gs, uint32_t keys, bool touching, bool clicked)
{
    const uint32_t pressed = keys & ~prevKeys;
    prevKeys = keys;
    hold = false;
    touchOk = true;
    if (!enabled || gs.scene != (uint16_t)Scene::TitleScreen || gs.titleMenu < 0)
    {
        entered = pending = swallow = false;
        return keys;
    }
    const bool press = pressed != 0 || clicked;
    const bool waiting = gs.titleMenuPhase == 2;   // (the menu in place, taking the player's keys)
    switch (gs.titleMenu)
    {
    case 0:   // the game's first menu (Mario Game, Mario vs. Luigi, ...)
        if (entered) fprintf(stderr, "title: back to the title screen\n");
        entered = swallow = false;
        pending = pending || press;
        hold = true;
        touchOk = false;
        // Phase 0: none yet (the title coming in, or a file chosen and the intro playing, both on the
        // top screen): the player's keys go on (they skip the intro).
        if (gs.titleMenuPhase == 0) return keys;
        // A for the game when the menu waits (its cursor starts on Mario Game).
        if (!waiting)
        {
            pulse = 0;
            return 0;
        }
        return (pulse++ % 8) < 2 ? kKeyA : 0;
    case 1:   // the file select
        if (!entered)
        {
            pending = pending || press;
            if (!(pending && waiting))
            {
                hold = true;
                touchOk = false;
                return 0;
            }
            entered = true;
            pending = false;
            swallow = true;
            fprintf(stderr, "title: a button: the file select\n");
        }
        if (swallow && (keys || touching))
        {
            touchOk = false;
            return 0;
        }
        swallow = false;
        return keys;
    default:  // (Options and the rest: not reached from the title now)
        swallow = false;
        return keys;
    }
}
}
