#pragma once

#include "Game/Stage.hpp"
#include "Math/Vec.hpp"

// How large the camera shows the stage. A zoom above 1 shows more of it. See Stage::setZoom() for the usual way.
namespace Stage {

enum ZoomMode {                         // zoomMode
    ZOOM_PLAYERS,                       // each player's own, by setZoom() and zoomRequests
    ZOOM_FITS_POINTS,                   // so that the points from addZoomPoint() are on the screen
    ZOOM_GOES_BACK,                     // no points any more
    ZOOM_LINEAR                         // like ZOOM_PLAYERS, only the steps of the first player's
};

void resetZoom(fx32 zoom);                              // for everyone, at once, when an area starts
void resetPlayerZoom(fx32 zoom, u8 playerID);
void jumpToZoom(fx32 zoom, u8 playerID);                // the requests stay
void clearZoomRequests(s32 playerID);
void updateZoom();                                      // every frame

void addZoomPoint(fx32 x);                              // every frame, by up to two objects such as a boss

enum FocusFlag {
    FOCUS_MOVES_SLOWLY = 1,             // the zoom stays with one of these
    FOCUS_KEEPS_ZOOM = 2,
    FOCUS_ON_PLAYER = 8,
    FOCUS_LITTLE_ZOOM = 0x80000000      // instead of one by the distance
};

// Every frame: the players of a view see the place between them and a point.
void focusBetween(const Vec3& point, u32 flags, s32 viewID);
void resetFocus();                                      // where the players are

extern PER_PICTURE(u8, zoomClamped);               // to what StageLayout::clampZoom() lets through
extern PER_PICTURE(u8, zoomUnused);
extern PER_PICTURE(u8, focusedBetween);
extern u16 zoomBackDelay;               // frames until ZOOM_FITS_POINTS makes everything larger again
extern s32 zoomInSpeed;                 // of ZOOM_FITS_POINTS, in 1/4096 of a fx32
extern s32 zoomOutSpeed;
extern fx32 zoomPushX;                  // how far it moves the camera to the left
extern PER_PICTURE(s32, zoomTime);                 // what setZoom() was given; nothing reads it
extern PER_PICTURE(fx32, focusX);
extern PER_PICTURE(fx32, baseZoom);                // what setZoom() makes of it, on its way to targetZoom
extern PER_PICTURE(fx32, zoomStep);
extern PER_PICTURE(fx32, targetZoom);
extern PER_PICTURE(fx32, requestedZoom);           // a factor for baseZoom, by zoomRequests
extern fx32 zoomPoints[2];              // of this frame; 0 for none

extern const s16 requestZooms[ZOOM_REQUEST_COUNT];

}
