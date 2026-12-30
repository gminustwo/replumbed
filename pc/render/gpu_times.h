// The GPU's time for each part of a picture, for the log's "perf:" line. It is asked for some pictures later, so that nothing waits for it.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once

#include <algorithm>

#include "frontend/glad/glad.h"

namespace render
{
class GpuTimes
{
public:
    enum Part { Scene3D, Backgrounds, Screens, Hud, Window, kParts };

    // A new picture: the times of the one that is kPictures older.
    void Next()
    {
        if (!Queries[0][0]) glGenQueries(kPictures * kParts, Queries[0]);
        Now = (Now + 1) % kPictures;
        double all = 0;
        bool any = false;
        for (int p = 0; p < kParts; p++)
        {
            if (!Used[Now][p]) continue;
            Used[Now][p] = false;
            GLint ready = 0;
            glGetQueryObjectiv(Queries[Now][p], GL_QUERY_RESULT_AVAILABLE, &ready);
            if (!ready) continue;
            GLuint64 ns = 0;
            glGetQueryObjectui64v(Queries[Now][p], GL_QUERY_RESULT, &ns);
            if (ns > 2000000000ull) continue;           // (phones: the chip changed its clock, or slept)
            Sum[p] += ns * 1e-9;
            if (p != Window) all += ns * 1e-9;
            any = true;
        }
        if (any) Worst = std::max(Worst, all), Pictures++;
    }
    void Begin(Part p)
    {
        if (!Queries[0][0]) return;
        glBeginQuery(GL_TIME_ELAPSED, Queries[Now][p]);
        Used[Now][p] = true;
    }
    void End()
    {
        if (Queries[0][0]) glEndQuery(GL_TIME_ELAPSED);
    }
    void Clear() { std::fill(Sum, Sum + kParts, 0.0), Worst = 0, Pictures = 0; }
    void Delete()
    {
        if (Queries[0][0]) glDeleteQueries(kPictures * kParts, Queries[0]);
        Queries[0][0] = 0;
    }

    double Sum[kParts] = {}, Worst = 0;     // since Clear(), seconds (Worst: without Window, as it was before the parts were told apart)
    long Pictures = 0;

private:
    static constexpr int kPictures = 5;
    GLuint Queries[kPictures][kParts] = {};
    bool Used[kPictures][kParts] = {};
    int Now = 0;
};
}
