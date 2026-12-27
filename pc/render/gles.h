// OpenGL ES 3.2, or 3.1, for the renderer, which is written for OpenGL 3.3.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once

namespace gles
{
// In place of gladLoadGLLoader, with an OpenGL ES context: what ES doesn't have is done with what it has, and shaders are taken as they
// are written for OpenGL 3.3. false: the context has not even OpenGL ES 3.1.
bool Load(void* (*find)(const char* name));
// Whether that was done.
bool Active();
}
