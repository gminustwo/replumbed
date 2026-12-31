#include "Game/StageLayout.hpp"
#include "PC/LayoutPlaces.hpp"
#include "PC/View.hpp"

// What the wide screen needs to work out.

// The program around the game finds the level's map by these numbers: they have to be right in both builds.
#ifdef PC_COOP
#define PLACES(check) PC_LAYOUT_PLACES_COOP(check)
#else
#define PLACES(check) PC_LAYOUT_PLACES(check)
#endif
#define CHECK_PLACE(member, place) typedef char member##_place[__builtin_offsetof(StageLayout, member) == (place) ? 1 : -1];
PLACES(CHECK_PLACE)

#ifdef PC_ARM64
static double root(double x)
{
    double y = x > 1 ? x : 1;
    for (double next = (y + x / y) / 2; next < y; next = (y + x / y) / 2)
        y = next;
    return y;
}

// (angles of a quarter turn at most)
static double sine(double x)
{
    double sum = x, part = x;
    for (s32 i = 2; i < 24; i += 2) {
        part *= -x * x / (i * (i + 1));
        sum += part;
    }
    return sum;
}

static inline double cosine(double x) { return sine(3.14159265358979323846 / 2 - x); }

static double angleOf(double y, double x)       // (x is not negative)
{
    double t = y / (x + root(x * x + y * y));       // the tangent of its half
    t /= 1 + root(1 + t * t);
    t /= 1 + root(1 + t * t);
    double sum = 0;
    for (s32 i = 25; i > 0; i -= 2)
        sum = 1.0 / i - t * t * sum;
    return sum * t * 8;
}
#else
static inline double sine(double x) { asm("fsin" : "+t"(x)); return x; }
static inline double cosine(double x) { asm("fcos" : "+t"(x)); return x; }
static inline double root(double x) { asm("fsqrt" : "+t"(x)); return x; }

static inline double angleOf(double y, double x)
{
    double result;
    asm("fpatan" : "=t"(result) : "0"(x), "u"(y) : "st(1)");
    return result;
}
#endif

// How much further than on the DS the world map's camera sees to each side, at the farthest ground that is on the screen: its
// upper edge.
fx32 PC_mapCameraMargin(const Vec3* eye, const Vec3* target, fx32 halfFov)
{
    double wider = PC_value(PC_MAP_ASPECT) / 4096.0 - 4.0 / 3;
    if (wider < 0.001)
        return 0;
    double height = (eye->y - target->y) / 4096.0;
    double x = (eye->x - target->x) / 4096.0;
    double z = (eye->z - target->z) / 4096.0;
    double across = root(x * x + z * z);
    double distance = root(across * across + height * height);
    double half = halfFov / 4096.0 * 3.14159265358979 / 180;
    double upper = angleOf(height, across) - half;          // below the horizon
    double depth = upper > 0.05 ? height / sine(upper) * cosine(half) : distance * 8;
    if (depth < 0)
        depth = 0;
    if (depth > distance * 8)
        depth = distance * 8;
    return (fx32)(depth * sine(half) / cosine(half) * wider * 4096);
}
