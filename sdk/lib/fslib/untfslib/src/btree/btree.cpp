/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS B-tree nodes and keys
 */

#include "untfslib_internal.h"

BTreeNode::~BTreeNode()
{
    for (BTreeKey* Key = FirstKey; Key;)
    {
        BTreeKey* Next = Key->NextKey;
        delete Key;
        Key = Next;
    }
}

BTreeKey::~BTreeKey()
{
    delete ChildNode;
    delete[] reinterpret_cast<PUCHAR>(Entry);
}

_Ret_maybenull_
BTreeKey*
BTreeKey::NextInTree()
{
    BTreeKey* Key = this;
    if (ChildNode)
        return ChildNode->FirstKey;
    while (Key && !Key->NextKey)
        Key = Key->ParentNodeKey;
    return Key ? Key->NextKey : NULL;
}
