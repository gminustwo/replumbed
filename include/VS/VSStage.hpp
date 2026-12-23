#pragma once

#include "Types.hpp"

class StageScene;

// What a stage of Mario vs. Luigi needs. Unlike in a normal game, most of it stays loaded from one stage to the next.
namespace VSStage {

void loadFiles();                       // once, before the first menu
void unloadFiles();

void openArea(StageScene* scene);       // loads the area the scene was told, and makes what is always there
void closeArea();

}
