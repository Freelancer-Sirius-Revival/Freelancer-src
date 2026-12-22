// The render display list: the RDL node classes, RenderDisplayList, StyleCollection and the
// binary and XML readers and writers.
//
// Retail: Common.dll, Common\RichDisplayList.cpp.

#pragma once

#include "Common/TextRenderContext.h"

#include <windows.h>
#include <list>
#include <map>
#include <string>

class CNullNode;
class CTRANode;
class CTextNode;
class CTextPtrNode;
class CAttribStackNode;
class CImageNode;
class CPositionNode;
class CParagraphNode;
class CJustifyNode;
class CClipNode;
class CStyleNode;
class CRDLRefNode;

// A length that stands for the whole text up to the terminator.
constexpr int TEXT_TO_TERMINATOR = -1;

// The splitFlags of CRDLNode::SplitAtSize: at the last character that fits, or at the last word
// boundary before it.
constexpr unsigned int SPLIT_AT_WORD = 0;
constexpr unsigned int SPLIT_AT_CHARACTER = 1;

// One element of a render display list.
class COMMON_API CRDLNode  // retail: RDLNode
{
public:
    virtual ~CRDLNode();

    CRDLNode();

    virtual CRDLNode* Clone() const = 0;
    virtual void Execute(CTextRenderContext& ctx, bool draw) = 0;
    virtual void Update(float dt) = 0;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const = 0;
    virtual void GetElementSize(int& outSize) const = 0;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const = 0;
    // False when nothing was split: the node fits, or it cannot be split. The caller deletes both
    // parts.
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const = 0;

    // The type query: a node returns itself for its own class and null for every other.
    virtual operator CTextNode*();
    virtual operator const CTextNode*() const;
    virtual operator CTRANode*();
    virtual operator const CTRANode*() const;
    virtual operator CPositionNode*();
    virtual operator const CPositionNode*() const;
    virtual operator CParagraphNode*();
    virtual operator const CParagraphNode*() const;
    virtual operator CJustifyNode*();
    virtual operator const CJustifyNode*() const;
    virtual operator CClipNode*();
    virtual operator const CClipNode*() const;
    virtual operator CStyleNode*();
    virtual operator const CStyleNode*() const;
    virtual operator CNullNode*();
    virtual operator const CNullNode*() const;
    virtual operator CRDLRefNode*();
    virtual operator const CRDLRefNode*() const;
    virtual operator CTextPtrNode*();
    virtual operator const CTextPtrNode*() const;
    virtual operator CImageNode*();
    virtual operator const CImageNode*() const;
    virtual operator CAttribStackNode*();
    virtual operator const CAttribStackNode*() const;

protected:
};

// Draws nothing.
class COMMON_API CNullNode : public CRDLNode  // retail: NullNode
{
public:
    CNullNode();

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CNullNode*() override;
    virtual operator const CNullNode*() const override;
};

// Changes the text attributes. mask selects the bits that the node sets, defaultMask those of them
// that come from the default attributes of the context.
class COMMON_API CTRANode : public CRDLNode  // retail: TRANode
{
public:
    CTRANode();
    CTRANode(const TextRenderAttributes& attrs, unsigned int mask, unsigned int defaultMask);

    // retail: set_attributes
    void SetAttributes(const TextRenderAttributes& attrs, unsigned int mask);

    // retail: get_attributes
    const TextRenderAttributes& GetAttributes();
    unsigned int GetMask();                      // retail: get_mask
    void SetMask(unsigned int mask);             // retail: set_mask
    // retail: get_default_mask
    unsigned int GetDefaultMask();
    // retail: set_default_mask
    void SetDefaultMask(unsigned int mask);

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CTRANode*() override;
    virtual operator const CTRANode*() const override;
    friend class CBinaryRDLWriter;

private:
    TextRenderAttributes m_Attrs;
    unsigned int m_Mask;
    unsigned int m_DefaultMask;
};

// Owns its text.
class COMMON_API CTextNode : public CRDLNode  // retail: TextNode
{
public:
    CTextNode();
    // A negative len stands for the whole text.
    CTextNode(const std::wstring& text, int len);
    CTextNode(const wchar_t* text, int len);
    ~CTextNode();

    void SetText(const std::wstring& text, int len);      // retail: set_text
    void SetText(const wchar_t* text, int len);           // retail: set_text
    void AppendText(const wchar_t* text, int len);        // retail: append_text
    void AppendText(const std::wstring& text, int len);   // retail: append_text
    const std::wstring& GetText() const;  // retail: get_text

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CTextNode*() override;
    virtual operator const CTextNode*() const override;
    friend class CBinaryRDLWriter;

private:
    std::wstring m_Text;
};

// The text belongs to the caller and must outlive the node and its clones.
class COMMON_API CTextPtrNode : public CRDLNode  // retail: TextPtrNode
{
public:
    CTextPtrNode();
    CTextPtrNode(const wchar_t* text, int len);

    void SetText(const wchar_t* text, int len);  // retail: set_text
    const wchar_t* GetText() const;  // retail: get_text
    int GetTextLength() const;  // retail: get_text_length

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CTextPtrNode*() override;
    virtual operator const CTextPtrNode*() const override;
    friend class CBinaryRDLWriter;

private:
    const wchar_t* m_TextPtr;
    int m_TextLen;
};

// Pushes, pops or clears the default attributes.
class COMMON_API CAttribStackNode : public CRDLNode  // retail: AttribStackNode
{
public:
    enum Op : int { OP_PUSH = 0, OP_POP = 1, OP_CLEAR = 2, OP_NONE = 3 };

    CAttribStackNode();
    explicit CAttribStackNode(Op op);

    Op GetOperation();  // retail: get_operation
    void SetOperation(Op op);  // retail: set_operation

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CAttribStackNode*() override;
    virtual operator const CAttribStackNode*() const override;

private:
    Op m_Operation;
};

// The image belongs to the caller.
class COMMON_API CImageNode : public CRDLNode  // retail: ImageNode
{
public:
    CImageNode();
    explicit CImageNode(CTextRenderContext::CTextImage const* img);
    virtual ~CImageNode();

    // retail: get_image
    CTextRenderContext::CTextImage const* GetImage();
    // retail: set_image
    void SetImage(CTextRenderContext::CTextImage const* img);

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CImageNode*() override;
    virtual operator const CImageNode*() const override;

private:
    CTextRenderContext::CTextImage const* m_Img;
};

// Sets the pen position, or moves the pen when the position is relative.
class COMMON_API CPositionNode : public CRDLNode  // retail: PositionNode
{
public:
    CPositionNode();

    void SetPos(float h, float v);  // retail: set_pos
    float GetPosH();              // retail: get_pos_h
    float GetPosV();              // retail: get_pos_v
    void SetPosH(float h);        // retail: set_pos_h
    void SetPosV(float v);        // retail: set_pos_v
    bool IsRelH();                // retail: is_rel_h
    bool IsRelV();                // retail: is_rel_v
    void SetRelH(bool rel);  // retail: set_rel_h
    void SetRelV(bool rel);  // retail: set_rel_v

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CPositionNode*() override;
    virtual operator const CPositionNode*() const override;
    friend class CBinaryRDLWriter;
    friend class CBinaryRDLReader;

private:
    bool m_RelH;
    bool m_RelV;
    float m_PosV;
    float m_PosH;
};

class COMMON_API CParagraphNode : public CRDLNode  // retail: ParagraphNode
{
public:
    CParagraphNode();

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CParagraphNode*() override;
    virtual operator const CParagraphNode*() const override;
};

// The alignment of the line it stands in and of the lines after it.
class COMMON_API CJustifyNode : public CRDLNode  // retail: JustifyNode
{
public:
    explicit CJustifyNode(TextJustify mode = TEXT_JUSTIFY_LEFT);

    TextJustify GetJustify();  // retail: get_justify
    void SetJustify(TextJustify mode);  // retail: set_justify

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CJustifyNode*() override;
    virtual operator const CJustifyNode*() const override;

private:
    TextJustify m_JustifyMode;
};

class COMMON_API CClipNode : public CRDLNode  // retail: ClipNode
{
public:
    CClipNode();
    explicit CClipNode(tagRECT const& rect);

    void SetRect(tagRECT const& rect);  // retail: set_rect
    const tagRECT& GetRect();  // retail: get_rect

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CClipNode*() override;
    virtual operator const CClipNode*() const override;

private:
    tagRECT m_ClipRect;
};

// Stands for the nodes of a style (StyleCollection).
class COMMON_API CStyleNode : public CRDLNode  // retail: StyleNode
{
public:
    CStyleNode();
    explicit CStyleNode(unsigned short id);

    unsigned short GetStyleID();  // retail: get_style_id
    void SetStyleID(unsigned short id);  // retail: set_style_id

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CStyleNode*() override;
    virtual operator const CStyleNode*() const override;

private:
    unsigned short m_StyleID;
};

// Stands for the nodes of another list, which must outlive the node.
class COMMON_API CRDLRefNode : public CRDLNode  // retail: RDLRefNode
{
public:
    CRDLRefNode(RenderDisplayList& ref);

    const RenderDisplayList& GetList();  // retail: get_list

    virtual void Update(float dt) override;

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CRDLRefNode*() override;
    virtual operator const CRDLRefNode*() const override;
    friend class CBinaryRDLWriter;

private:
    RenderDisplayList& m_List;
};

// The list is circular. The sentinel is an RdlListNode without a Node.
struct RdlListNode
{
    RdlListNode* Next;
    RdlListNode* Prev;
    CRDLNode* Node;
};

class COMMON_API RenderDisplayList
{
public:
    RenderDisplayList();
    RenderDisplayList(const RenderDisplayList& other);
    ~RenderDisplayList();

    RenderDisplayList& operator=(const RenderDisplayList& other);

    void Execute(CTextRenderContext& ctx, bool draw);  // retail: execute
    void Update(float dt);  // retail: update
    // retail: get_dimensions
    void GetDimensions(CTextRenderContext& ctx, float& outWidth, float& outHeight, float& outDepth);
    int GetElementCount() const;  // retail: get_element_count
    // retail: get_element_pos
    bool GetElementPos(CTextRenderContext& ctx, int index, float& outH, float& outV, float& outDepth);

    RdlListNode* GetNodeList() const { return m_NodeList; }
    int GetCount() const { return m_Count; }
    void IncrementCount() { ++m_Count; }
    void DecrementCount() { --m_Count; }

private:
    unsigned char m_Allocator;
    RdlListNode* m_NodeList;     // sentinel
    int m_Count;
};

// The text styles by id.
class COMMON_API StyleCollection
{
public:
    class Style : public RenderDisplayList
    {
    public:
        // Replaces the nodes by one CTRANode with attrs.
        void ResetToAttributes(TextRenderAttributes const& attrs);
    };

    // retail: set_style
    static void __cdecl SetStyle(unsigned short id, const RenderDisplayList& rdl);
    // retail: set_style
    static void __cdecl SetStyle(unsigned short id, const TextRenderAttributes& attrs);
    static RenderDisplayList& __cdecl GetStyle(unsigned short id);  // retail: get_style

protected:
    static std::map<unsigned short, Style> s_Styles;  // retail: mStyles
};

// The chat packets carry this format: records one after the other, each with an 8-byte header
// (type, length of the payload) and the payload.
//
// - 1 CTRANode, length 8: +0 attributes, +4 mask
// - 2 text, length 2 * n + 2: UTF-16 with the terminator; read back as CTextNode
// - 4 CPositionNode, length 9: +0 flags (bit 0 horizontal relative, bit 1 vertical relative), +1
//   float vertical, +5 float horizontal
// - 5 CParagraphNode, length 0
// - 6 CStyleNode, length 2: +0 style id
// The nodes of a CRDLRefNode are written in its place.

// Server checks the records of a chat packet by these types.
enum RdlRecordType
{
    RDL_RECORD_TRA = 1,
    RDL_RECORD_TEXT = 2,
    RDL_RECORD_POSITION = 4,
    RDL_RECORD_PARAGRAPH = 5,
    RDL_RECORD_STYLE = 6,
};

class COMMON_API CBinaryRDLReader  // retail: BinaryRDLReader
{
public:
    CBinaryRDLReader();

    // retail: read_buffer
    virtual bool ReadBuffer(RenderDisplayList& rdl, const char* buffer, unsigned int size);
    // Always false.
    virtual bool ReadFile(RenderDisplayList& rdl, const char* filename);  // retail: read_file
    // The text of all text records. outSize is not set.
    // retail: extract_text_from_buffer
    virtual bool ExtractTextFromBuffer(wchar_t* dest, unsigned int maxSize, unsigned int& outSize,
                                          const char* buffer, unsigned int size);
};

class COMMON_API CBinaryRDLWriter  // retail: BinaryRDLWriter
{
public:
    CBinaryRDLWriter();

    // outSize is the number of bytes written, also when dest is too small for all records.
    // retail: write_buffer
    virtual bool WriteBuffer(const RenderDisplayList& rdl, char* dest, unsigned int maxSize,
                              unsigned int& outSize);
    // Always false.
    // retail: write_file
    virtual bool WriteFile(const RenderDisplayList& rdl, const char* filename);
};

// Reads RDLX, the XML form of a display list, with the SAX reader of MSXML. COM must be initialised
// on the calling thread.
class COMMON_API CXMLReader  // retail: XMLReader
{
public:
    CXMLReader();

    // False after a parse error; the nodes before the error stay in rdl.
    // retail: read_buffer
    virtual bool ReadBuffer(RenderDisplayList& rdl, const char* buffer, unsigned int size);
    virtual bool ReadFile(RenderDisplayList& rdl, const char* filename);  // retail: read_file
    // Always false.
    // retail: extract_text_from_buffer
    virtual bool ExtractTextFromBuffer(wchar_t* dest, unsigned int maxSize, unsigned int& outSize,
                                          const char* buffer, unsigned int size);
};

class COMMON_API CXMLWriter  // retail: XMLWriter
{
public:
    CXMLWriter();

    // Always false.
    // retail: write_buffer
    virtual bool WriteBuffer(const RenderDisplayList& rdl, char* dest, unsigned int maxSize,
                              unsigned int& outSize);
    // Always false.
    // retail: write_file
    virtual bool WriteFile(const RenderDisplayList& rdl, const char* filename);
};
