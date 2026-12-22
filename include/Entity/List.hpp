#pragma once

#include "Types.hpp"

class Base;

// An entity's place in one of the process manager's lists.
struct ProcessNode {
    ProcessNode* previous;
    ProcessNode* next;
    Base* base;
};
CHECK_SIZEOF(ProcessNode, 0xC);

struct LinkedList {
    ProcessNode* first;
    ProcessNode* last;

    // All return false when there is no node.
    bool prepend(ProcessNode* node);
    bool append(ProcessNode* node);
    bool insert(ProcessNode* node, ProcessNode* previous);      // first when there is no previous
    bool remove(ProcessNode* node);
};
CHECK_SIZEOF(LinkedList, 8);

// An entity's place in the tree of entities.
struct SceneNode {
    SceneNode* parent;
    SceneNode* firstChild;
    SceneNode* previous;
    SceneNode* next;
    Base* object;

    SceneNode();
    void reset();
    SceneNode* getNext();           // depth first: the first child, else getParentNext()
    SceneNode* getParentNext();     // the next sibling, else the closest parent's
};
CHECK_SIZEOF(SceneNode, 0x14);

struct SceneGraph {
    SceneNode* root;

    bool addChild(SceneNode* node, SceneNode* parent);      // as the last child; without a parent, as the root
    bool removeChild(SceneNode* node);                      // only one without children
};
CHECK_SIZEOF(SceneGraph, 4);
