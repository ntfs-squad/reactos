#define INDEX_ENTRY_NODE 1
#define INDEX_ENTRY_END  2

struct BTreeKey;

typedef struct BTreeNode
{
    ULONGLONG VCN = 0;
    BTreeKey* FirstKey = NULL;

    ~BTreeNode();
} *PBTreeNode;

typedef struct BTreeKey
{
    /* In theory, a key does not have a link to parent node
     * In practice, we want to be able to jump back to the parent
     */
    BTreeKey* ParentNodeKey = NULL;
    PBTreeNode ChildNode = NULL;
    BTreeKey* NextKey = NULL;
    PIndexEntry Entry = NULL;

    ~BTreeKey()
    {
        delete ChildNode;
        delete[] reinterpret_cast<PUCHAR>(Entry);
    }

    bool IsLastEntry() const { return (Entry->Flags & INDEX_ENTRY_END) != 0; }
    bool IsEndOfNode() const { return IsLastEntry() && !ChildNode; }
    _Ret_maybenull_
    BTreeKey* NextInTree() const
    {
        const BTreeKey* Key = this;
        if (ChildNode)
            return ChildNode->FirstKey;
        while (Key && !Key->NextKey)
            Key = Key->ParentNodeKey;
        return Key ? Key->NextKey : NULL;
    }
} *PBTreeKey;

inline BTreeNode::~BTreeNode()
{
    for (BTreeKey* Key = FirstKey; Key;)
    {
        BTreeKey* Next = Key->NextKey;
        delete Key;
        Key = Next;
    }
}
