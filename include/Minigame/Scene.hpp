#pragma once

#include "Entity/Object.hpp"
#include "Minigame/Fader.hpp"

namespace Minigame {

enum SceneID {
    SCENE_RESET = 0,                    // back to the title screen of the game
    SCENE_BOOT = 0x146,
    SCENE_MULTIBOOT_CHILD = 0x147,
    SCENE_FIRST = 0x148,
    SCENE_MULTIPLAYER_MENU = 0x14A,
    SCENE_NONE = 0x181
};

// A menu or a game. As in the main program there is only ever one.
class Scene : public Object {
public:
    u32 wifiIconOBJIndex;               // where the signal strength icon's graphics go
    u32 wifiIconOBJPalette;

    Scene();
    virtual bool preCreate();
    virtual void postCreate(BaseReturnState state);
    virtual bool preDestroy();
    virtual void postDestroy(BaseReturnState state);
    virtual bool preUpdate();
    virtual void postUpdate(BaseReturnState state);
    virtual bool preRender();
    virtual void postRender(BaseReturnState state);
    virtual ~Scene();

    bool preCreateScene();              // all but the display

    static void prepareFirstScene();
    static Object* tryChangeScene();    // makes the next scene once the last one is gone
    static bool setNextScene(s32 sceneID, u32 settings);        // false: it was that one already
    static void switchScene(s32 sceneID, u32 settings, u16 fadeColor);      // ColorFader::color
    static void setFader(FaderBase* fader);     // goes on where the last one is
    static void setDefaultFader();

    static void resetDisplay();
    static void disableVRAMBanks();
    static void initGraphics();

    static bool isSceneActive;
    static u16 nextSceneID;
    static u32 nextSceneSettings;
    static Scene* currentScene;
    static FaderBase* currentFader;
    static ColorFader defaultFader;
    static BlackFader softResetFader;
};
CHECK_SIZEOF(Scene, 0x64);

}
