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

    ~BTreeKey();

    _Ret_maybenull_
    BTreeKey* NextInTree();
    BOOLEAN IsLastEntry() { return (Entry->Flags & INDEX_ENTRY_END) != 0; }
    BOOLEAN IsEndOfNode() { return IsLastEntry() && !ChildNode; }
} *PBTreeKey;
