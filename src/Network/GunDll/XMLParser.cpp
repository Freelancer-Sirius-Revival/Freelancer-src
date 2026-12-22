// The XML reader: lexer and grammar, and the handler that builds the element tree of a
// document (XMLDocument.cpp).
//
// Retail: gundll.dll, the XML reader: driver, handler and lexer.

#include "XMLParser.h"

#include "GunMemory.h"
#include "Text.h"
#include "XMLDocument.h"
#include "GunDll/Protocol.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

// Types and helpers local to this file.
namespace
{
    // Constants local to this file.

    // The highest character the class table is looked up for; any above is no XML syntax
    // character.
    constexpr wchar_t XML_LAST_ASCII = 0x7f;
    // The elements open at the same time.
    constexpr unsigned long XML_MAX_DEPTH = 0x80;
    // The attributes of one element.
    constexpr unsigned long XML_MAX_ATTRIBUTES = 63;

    // The entries of the class table.
    constexpr int XML_CHAR_CLASS_COUNT = 0x101;

    // The classes, filled once by GunXMLInitCharClasses (s_XMLCharClassReady).
    int s_XMLCharClass[XML_CHAR_CLASS_COUNT];
    bool s_XMLCharClassReady = false;

    // The character the cursor points at once the text is used up.
    wchar_t s_XMLEndOfText = 0;

    enum XMLCharClass
    {
        XML_CLASS_SPACE = 0,
        XML_CLASS_PUNCT = 1,
        XML_CLASS_LETTER = 2,
        XML_CLASS_DIGIT = 3,
        XML_CLASS_QUOTE = 4,
        XML_CLASS_UNDERSCORE = 5,
        XML_CLASS_OTHER = 6,
        XML_CLASS_NUL = 7,
    };

    // One entity the reader decodes: the characters after '&' (';' included) and what they stand
    // for.
    struct FXMLEntity
    {
        wchar_t Name[8];
        unsigned long Length;
        wchar_t Character;
    };

    const FXMLEntity XML_ENTITIES[4] = {
        {L"quot;", 5, L'"'},
        {L"amp;", 4, L'&'},
        {L"lt;", 3, L'<'},
        {L"gt;", 3, L'>'},
    };
} // namespace

// The handler of parse events. Holds the stack of open element names (XML_MAX_DEPTH) and the
// document being built.
class CXmlSaxHandler
{
public:
    CXmlSaxHandler();

    // Converts the names to ANSI and decodes the values in place, pushes the element and adds it
    // to the document. count is the number of name and value entries (two per attribute);
    // starts and lengths come from the lexer.
    virtual HRESULT __stdcall StartElement(wchar_t* name, unsigned long nameLength, unsigned long count,
                                           wchar_t** starts, unsigned long* lengths);
    // Pops the element; for an end tag (nameLength not 0) its name must equal the open one,
    // compared case-sensitively (GUN_E_XML_TAGMISMATCH).
    virtual HRESULT __stdcall EndElement(wchar_t* name, unsigned long nameLength);
    // Decodes the text in place and stores it in the current element.
    virtual HRESULT __stdcall Text(wchar_t* start, unsigned long length);

    static HRESULT __stdcall SetDocument(CXmlSaxHandler* handler, CXmlDocument* document);
    // GUN_E_XML_TAGMISMATCH while an element is still open.
    static HRESULT __stdcall Finish(CXmlSaxHandler* handler);

private:
    CXmlDocument* m_Document;
    char* m_Stack[XML_MAX_DEPTH];    // names of the open elements
    unsigned long m_Depth;

    // GUN_E_XML_NESTING when XML_MAX_DEPTH elements are open.
    HRESULT Push(char* name);
    // GUN_E_XML_TAGMISMATCH when no element is open.
    HRESULT Pop(char** name);
};

// Token codes of XMLLexer::NextToken.
enum XMLToken
{
    XML_TOKEN_SPACE = 0,      // whitespace run
    XML_TOKEN_OPEN = 1,       // "<"
    XML_TOKEN_CLOSE = 2,      // ">"
    XML_TOKEN_END_OPEN = 3,    // "</"
    XML_TOKEN_EMPTY_CLOSE = 4, // "/>"
    XML_TOKEN_EQUALS = 5,     // "="
    XML_TOKEN_QUOTE = 6,      // '"'
    XML_TOKEN_NAME = 7,
    XML_TOKEN_VALUE = 8,
    XML_TOKEN_TEXT = 9,
    XML_TOKEN_END = 10,
    XML_TOKEN_MORE = 11,      // internal: keep scanning
    XML_TOKEN_ERROR = 12,
};

// XMLLexer::m_State: the scanner NextToken runs on the next character.
enum XMLLexState : unsigned long
{
    XML_STATE_CONTENT_SPACE = 0, // whitespace between elements, then XML_STATE_CONTENT
    XML_STATE_TAG_SPACE = 1,     // whitespace inside a tag, then XML_STATE_TAG
    XML_STATE_CONTENT = 2,       // between elements
    XML_STATE_TEXT = 3,          // a text run, up to '<'
    XML_STATE_TAG = 4,           // inside a tag
    XML_STATE_VALUE = 5,         // a quoted attribute value
    XML_STATE_CLOSE_QUOTE = 6,   // the quote that ends a value
    XML_STATE_AFTER_OPEN = 7,    // after '<'
    XML_STATE_AFTER_SLASH = 8,   // after '/' inside a tag
    XML_STATE_NAME = 9,          // a name inside a tag
};

// The lexer and grammar, built on the stack of GunXMLParse.
class XMLLexer
{
public:
    XMLLexer();
    // E_INVALIDARG for a null handler; fills the character classes once.
    HRESULT Init(CXmlSaxHandler* handlerIn);
    // Parses length characters of text (length 0: nothing, S_OK).
    HRESULT Parse(wchar_t* text, int length);
    // Line and column of the last failure.
    HRESULT GetErrorPos(int* line, int* column);

private:
    XMLLexState m_State;
    wchar_t* m_Base;
    wchar_t* m_Cursor;              // the end sentinel once the text is used up
    int m_Length;
    int m_Index;
    int m_Line;
    int m_LineStart;
    int m_ErrorLine;
    int m_ErrorColumn;
    XMLToken m_Token;               // the token the grammar looks at
    CXmlSaxHandler* m_Handler;
    wchar_t* m_TokenStart;
    int m_TokenLength;
    wchar_t* m_Starts[0x80];        // attribute names and values of the element
    unsigned long m_Lengths[0x80];
    unsigned long m_Count;          // entries in m_Starts / m_Lengths
    wchar_t* m_ElementName;
    unsigned long m_ElementLength;

    // Records the position; returns result.
    HRESULT Fail(HRESULT result);
    // Steps back one character.
    void Unget();

    XMLToken ScanPunct();              // XML_STATE_TAG, punctuation
    XMLToken ScanAfterOpen();
    XMLToken ScanAfterSlash();
    XMLToken ScanValue();
    XMLToken ScanCloseQuote();
    XMLToken ScanSpace(XMLLexState nextState); // both whitespace states
    XMLToken ScanName();
    XMLToken ScanContent();
    XMLToken ScanText();
    XMLToken ScanTag();
    // The next token.
    XMLToken NextToken();

    HRESULT Document();
    HRESULT Element(XMLToken tokenIn);
    HRESULT ElementHead(XMLToken tokenIn);
    HRESULT ElementTail(XMLToken tokenIn);
    HRESULT Content(XMLToken tokenIn);
    HRESULT TextContent(XMLToken tokenIn);
    HRESULT Children(XMLToken tokenIn);
    HRESULT ChildElement(XMLToken tokenIn);
    HRESULT AttrList(XMLToken tokenIn);
    HRESULT AttrNext(XMLToken tokenIn);
    HRESULT AttrName(XMLToken tokenIn);
    HRESULT AttrEquals(XMLToken tokenIn);
    HRESULT AttrValue(XMLToken tokenIn);
    HRESULT EndTag(XMLToken tokenIn);
    HRESULT EndTagClose(XMLToken tokenIn);
};

// Fills the character classes of the lexer (XMLCharClass).
void GunXMLInitCharClasses();

// ---------------------------------------------------------------------------------------------
// Handler
// ---------------------------------------------------------------------------------------------

// Retail: 0x1001ccc0
CXmlSaxHandler::CXmlSaxHandler()
{
    m_Document = nullptr;
    m_Depth = 0;
}

// Retail: 0x1001cce0
HRESULT __stdcall CXmlSaxHandler::SetDocument(CXmlSaxHandler* handler, CXmlDocument* documentIn)
{
    handler->m_Document = documentIn;
    return S_OK;
}

// Retail: 0x1001ccf0
HRESULT __stdcall CXmlSaxHandler::Finish(CXmlSaxHandler* handler)
{
    return handler->m_Depth >= 1 ? GUN_E_XML_TAGMISMATCH : S_OK;
}

// Retail: 0x1001d0a0
HRESULT CXmlSaxHandler::Push(char* name)
{
    if (m_Depth >= XML_MAX_DEPTH)
        return GUN_E_XML_NESTING;
    m_Stack[m_Depth] = name;
    ++m_Depth;
    return S_OK;
}

// Retail: 0x1001d0d0
HRESULT CXmlSaxHandler::Pop(char** name)
{
    if (m_Depth < 1)
        return GUN_E_XML_TAGMISMATCH;
    --m_Depth;
    *name = m_Stack[m_Depth];
    return S_OK;
}

// The NUL written behind each name and value replaces a character the lexer has already passed.
// Every attribute name is checked with the element name's length, so only the element name is
// held to 0x7e characters; a longer attribute name fails in the ANSI conversion instead (its
// 0x80-byte buffer).
// Retail: 0x1001cd10
HRESULT __stdcall CXmlSaxHandler::StartElement(wchar_t* name, unsigned long nameLength, unsigned long count,
                                               wchar_t** starts, unsigned long* lengths)
{
    unsigned long narrowed = 0;
    char** names = nullptr;
    wchar_t** values = nullptr;
    name[nameLength] = L'\0';
    HRESULT result = GunNarrowInPlace(name, nameLength, &narrowed);
    if (result < 0)
        return result;
    unsigned long pairs = count;
    if (count != 0)
    {
        names = static_cast<char**>(GunAlloc((count + 1) * sizeof(void*)));
        if (names == nullptr)
        {
            result = E_OUTOFMEMORY;
            goto Cleanup;
        }
        values = static_cast<wchar_t**>(GunAlloc((count + 1) * sizeof(void*)));
        if (values == nullptr)
        {
            result = E_OUTOFMEMORY;
            goto Cleanup;
        }
        pairs = count >> 1;
        for (unsigned long index = 0; index < pairs; ++index)
        {
            wchar_t* const attrName = starts[index * 2];
            attrName[lengths[index * 2]] = L'\0';
            result = GunNarrowInPlace(attrName, nameLength, &narrowed);
            if (result < 0)
                goto Cleanup;
            names[index] = reinterpret_cast<char*>(attrName);
            wchar_t* const value = starts[index * 2 + 1];
            value[lengths[index * 2 + 1]] = L'\0';
            result = GunXMLDecodeEntities(value, lengths[index * 2 + 1], &narrowed);
            if (result < 0)
                goto Cleanup;
            values[index] = value;
        }
        names[pairs] = nullptr;
        values[pairs] = nullptr;
    }
    result = Push(reinterpret_cast<char*>(name));
    if (result < 0)
        goto Cleanup;
    result = CXmlDocument::OpenElement(m_Document, reinterpret_cast<char*>(name), pairs, names, values);
    if (result >= 0)
        return result;
Cleanup:
    if (names != nullptr)
        GunFree(names);
    if (values != nullptr)
        GunFree(values);
    return result;
}

// An empty element closes immediately. An explicit end tag must match the opening name exactly.
// Retail: 0x1001cec0
HRESULT __stdcall CXmlSaxHandler::EndElement(wchar_t* name, unsigned long nameLength)
{
    char* open = nullptr;
    HRESULT result;
    if (nameLength == 0)
    {
        result = Pop(&open);
        if (result < 0)
            return result;
        return CXmlDocument::CloseElement(m_Document);
    }
    result = Pop(&open);
    if (result < 0)
        return result;
    name[nameLength] = L'\0';
    unsigned long narrowed;
    result = GunNarrowInPlace(name, nameLength, &narrowed);
    if (result < 0)
        return result;
    if (strcmp(reinterpret_cast<char*>(name), open) != 0)
        return GUN_E_XML_TAGMISMATCH;
    return CXmlDocument::CloseElement(m_Document);
}

// Retail: 0x1001cf70
HRESULT __stdcall CXmlSaxHandler::Text(wchar_t* start, unsigned long length)
{
    unsigned long decoded;
    start[length] = L'\0';
    const HRESULT result = GunXMLDecodeEntities(start, length, &decoded);
    if (result < 0)
        return result;
    return CXmlDocument::SetNodeText(m_Document, start);
}

// text[length] is NUL (the handler writes it first), so the comparisons never read
// past it.
// Retail: 0x1001cfb0
HRESULT __stdcall GunXMLDecodeEntities(wchar_t* text, unsigned long length, unsigned long* outLength)
{
    if (length == 0)
        return S_OK;
    const wchar_t* const first = wcschr(text, L'&');
    if (first == nullptr)
        return S_OK;
    unsigned long in = (unsigned long)(first - text);
    unsigned long out = in;
    for (; in < length; ++in)
    {
        const wchar_t character = text[in];
        if (character != L'&')
        {
            text[out++] = character;
            continue;
        }
        unsigned long entity = 0;
        for (; entity < _countof(XML_ENTITIES); ++entity)
        {
            const FXMLEntity& candidate = XML_ENTITIES[entity];
            if (text[in + 1] == candidate.Name[0] && wcsncmp(&text[in + 1], candidate.Name, candidate.Length) == 0)
                break;
        }
        if (entity >= _countof(XML_ENTITIES))
            return GUN_E_XML_AMPERSAND;
        text[out++] = XML_ENTITIES[entity].Character;
        in += XML_ENTITIES[entity].Length;
    }
    text[out] = L'\0';
    *outLength = out;
    return S_OK;
}

// ---------------------------------------------------------------------------------------------
// Lexer
// ---------------------------------------------------------------------------------------------

// Retail: 0x1002e870
void GunXMLInitCharClasses()
{
    for (int index = 0; index < XML_CHAR_CLASS_COUNT; ++index)
        s_XMLCharClass[index] = XML_CLASS_OTHER;
    s_XMLCharClass['<'] = XML_CLASS_PUNCT;
    s_XMLCharClass['>'] = XML_CLASS_PUNCT;
    s_XMLCharClass['='] = XML_CLASS_PUNCT;
    s_XMLCharClass['/'] = XML_CLASS_PUNCT;
    s_XMLCharClass[' '] = XML_CLASS_SPACE;
    s_XMLCharClass['\t'] = XML_CLASS_SPACE;
    s_XMLCharClass['\n'] = XML_CLASS_SPACE;
    s_XMLCharClass['\r'] = XML_CLASS_SPACE;
    s_XMLCharClass['"'] = XML_CLASS_QUOTE;
    s_XMLCharClass['_'] = XML_CLASS_UNDERSCORE;
    for (int index = 0; index < 26; ++index)
    {
        s_XMLCharClass['a' + index] = XML_CLASS_LETTER;
        s_XMLCharClass['A' + index] = XML_CLASS_LETTER;
    }
    for (int index = 0; index < 10; ++index)
        s_XMLCharClass['0' + index] = XML_CLASS_DIGIT;
    s_XMLCharClass[0] = XML_CLASS_NUL;
}

// Retail: 0x1002e2a0
XMLLexer::XMLLexer()
{
    m_State = XML_STATE_CONTENT;
    m_Line = 1;
    m_LineStart = 0;
    m_ErrorLine = 0;
    m_ErrorColumn = 0;
    m_Cursor = nullptr;
    m_Token = XML_TOKEN_SPACE;
    m_TokenStart = nullptr;
    m_Base = nullptr;
    m_TokenLength = 0;
    m_Handler = nullptr;
    m_ElementName = nullptr;
    m_ElementLength = 0;
    m_Count = 0;
}

// Retail: 0x1002e2e0
HRESULT XMLLexer::Init(CXmlSaxHandler* handlerIn)
{
    if (handlerIn == nullptr)
        return E_INVALIDARG;
    m_Handler = handlerIn;
    if (!s_XMLCharClassReady)
    {
        GunXMLInitCharClasses();
        s_XMLCharClassReady = true;
    }
    return S_OK;
}

// Retail: 0x1002e320
HRESULT XMLLexer::Parse(wchar_t* text, int lengthIn)
{
    m_State = XML_STATE_CONTENT;
    m_Line = 1;
    m_LineStart = 0;
    m_Token = XML_TOKEN_SPACE;
    m_Count = 0;
    m_Base = text;
    m_Cursor = text;
    m_Length = lengthIn;
    m_TokenStart = text;
    m_Index = -1;
    if (lengthIn == 0)
        return S_OK;
    return Document();
}

// Retail: 0x1002e380
HRESULT XMLLexer::GetErrorPos(int* lineOut, int* columnOut)
{
    if (lineOut != nullptr)
        *lineOut = m_ErrorLine;
    if (columnOut != nullptr)
        *columnOut = m_ErrorColumn;
    return S_OK;
}

// Retail: 0x1002e3a0
HRESULT XMLLexer::Fail(HRESULT result)
{
    m_ErrorLine = m_Line;
    m_ErrorColumn = m_Index - m_LineStart;
    return result;
}

void XMLLexer::Unget()
{
    if (m_Index >= 0)
    {
        --m_Index;
        m_Cursor = m_Base + m_Index;
    }
    if (m_Cursor[1] == L'\n')
        --m_Line;
}

// Retail: 0x1002e3e0
XMLToken XMLLexer::ScanPunct()
{
    switch (*m_Cursor)
    {
    case L'/':
        m_State = XML_STATE_AFTER_SLASH;
        return XML_TOKEN_MORE;
    case L'<':
        m_State = XML_STATE_AFTER_OPEN;
        return XML_TOKEN_MORE;
    case L'=':
        return XML_TOKEN_EQUALS;
    case L'>':
        m_State = XML_STATE_CONTENT;
        return XML_TOKEN_CLOSE;
    default:
        return XML_TOKEN_ERROR;
    }
}

// Retail: 0x1002e450
XMLToken XMLLexer::ScanAfterOpen()
{
    m_State = XML_STATE_TAG;
    if (*m_Cursor == L'/')
        return XML_TOKEN_END_OPEN;
    Unget();
    return XML_TOKEN_OPEN;
}

// Retail: 0x1002e490
XMLToken XMLLexer::ScanAfterSlash()
{
    m_State = XML_STATE_CONTENT;
    if (*m_Cursor == L'>')
    {
        m_TokenStart = m_Cursor + 1;
        return XML_TOKEN_EMPTY_CLOSE;
    }
    Unget();
    return XML_TOKEN_ERROR;
}

// Leaves the closing quote for the next token, even when the value is empty.
// Retail: 0x1002e4e0
XMLToken XMLLexer::ScanValue()
{
    const wchar_t character = *m_Cursor;
    if (character == L'"')
    {
        m_TokenLength = (int)(m_Cursor - m_TokenStart);
        m_State = XML_STATE_CLOSE_QUOTE;
        Unget();
        return XML_TOKEN_VALUE;
    }
    if (character != L'<')
        return XML_TOKEN_MORE;
    Unget();
    return XML_TOKEN_ERROR;
}

// Retail: 0x1002e560
XMLToken XMLLexer::ScanCloseQuote()
{
    m_State = XML_STATE_TAG;
    return *m_Cursor == L'"' ? XML_TOKEN_QUOTE : XML_TOKEN_ERROR;
}

// Retail: 0x1002e580
XMLToken XMLLexer::ScanSpace(XMLLexState nextState)
{
    const wchar_t character = *m_Cursor;
    if (character <= XML_LAST_ASCII && s_XMLCharClass[character] == XML_CLASS_SPACE)
        return XML_TOKEN_MORE;
    if (character != 0)
        Unget();
    m_State = nextState;
    return XML_TOKEN_SPACE;
}

// Retail: 0x1002e5e0
XMLToken XMLLexer::ScanName()
{
    const wchar_t character = *m_Cursor;
    if (character > XML_LAST_ASCII)
        return XML_TOKEN_ERROR;
    const int classValue = s_XMLCharClass[character];
    if (classValue == XML_CLASS_LETTER || classValue == XML_CLASS_DIGIT || classValue == XML_CLASS_UNDERSCORE)
        return XML_TOKEN_MORE;
    m_TokenLength = (int)(m_Cursor - m_TokenStart);
    Unget();
    m_State = XML_STATE_TAG;
    return XML_TOKEN_NAME;
}

// Retail: 0x1002e650
XMLToken XMLLexer::ScanContent()
{
    const wchar_t character = *m_Cursor;
    if (character <= XML_LAST_ASCII)
    {
        if (s_XMLCharClass[character] == XML_CLASS_SPACE)
        {
            m_State = XML_STATE_CONTENT_SPACE;
            return XML_TOKEN_MORE;
        }
        if (character == L'<')
        {
            m_State = XML_STATE_AFTER_OPEN;
            return XML_TOKEN_MORE;
        }
    }
    m_TokenStart = m_Cursor;
    m_State = XML_STATE_TEXT;
    return XML_TOKEN_MORE;
}

// Consumes '<' here so the handler can overwrite it with the text terminator.
// Retail: 0x1002e6a0
XMLToken XMLLexer::ScanText()
{
    if (*m_Cursor == L'<')
    {
        m_TokenLength = (int)(m_Cursor - m_TokenStart);
        m_State = XML_STATE_AFTER_OPEN;
        return XML_TOKEN_TEXT;
    }
    return XML_TOKEN_MORE;
}

// Retail: 0x1002e6d0
XMLToken XMLLexer::ScanTag()
{
    const wchar_t character = *m_Cursor;
    if (character > XML_LAST_ASCII)
        return XML_TOKEN_ERROR;
    switch (s_XMLCharClass[character])
    {
    case XML_CLASS_SPACE:
        m_State = XML_STATE_TAG_SPACE;
        return XML_TOKEN_MORE;
    case XML_CLASS_PUNCT:
        return ScanPunct();
    case XML_CLASS_LETTER:
        m_TokenStart = m_Cursor;
        m_State = XML_STATE_NAME;
        return XML_TOKEN_MORE;
    case XML_CLASS_QUOTE:
        m_TokenStart = m_Cursor + 1;
        m_State = XML_STATE_VALUE;
        return XML_TOKEN_QUOTE;
    case XML_CLASS_NUL:
        return XML_TOKEN_END;
    default:
        return XML_TOKEN_ERROR;
    }
}

// Running out of text sets the cursor to the end sentinel, a NUL outside the
// buffer; a step back from there returns to the last character, which is then read again.
// Retail: 0x1002e750
XMLToken XMLLexer::NextToken()
{
    while (m_Cursor != &s_XMLEndOfText)
    {
        const int next = m_Index + 1;
        if (next < m_Length)
        {
            m_Index = next;
            m_Cursor = m_Base + next;
        }
        else
        {
            m_Cursor = &s_XMLEndOfText;
        }
        if (*m_Cursor == L'\n')
        {
            ++m_Line;
            m_LineStart = m_Index - 1;
        }
        XMLToken result;
        switch (m_State)
        {
        case XML_STATE_CONTENT_SPACE:
            result = ScanSpace(XML_STATE_CONTENT);
            break;
        case XML_STATE_TAG_SPACE:
            result = ScanSpace(XML_STATE_TAG);
            break;
        case XML_STATE_CONTENT:
            result = ScanContent();
            break;
        case XML_STATE_TEXT:
            result = ScanText();
            break;
        case XML_STATE_TAG:
            result = ScanTag();
            break;
        case XML_STATE_VALUE:
            result = ScanValue();
            break;
        case XML_STATE_CLOSE_QUOTE:
            result = ScanCloseQuote();
            break;
        case XML_STATE_AFTER_OPEN:
            result = ScanAfterOpen();
            break;
        case XML_STATE_AFTER_SLASH:
            result = ScanAfterSlash();
            break;
        case XML_STATE_NAME:
            result = ScanName();
            break;
        default:
            return XML_TOKEN_ERROR;
        }
        if (result != XML_TOKEN_MORE)
            return result;
    }
    if (m_State == XML_STATE_CONTENT_SPACE)
    {
        m_State = XML_STATE_CONTENT;
        return XML_TOKEN_SPACE;
    }
    if (m_State == XML_STATE_CONTENT)
        return XML_TOKEN_END;
    m_State = XML_STATE_CONTENT;
    return XML_TOKEN_ERROR;
}

// Accepts one element after optional whitespace. The lookahead token after it is ignored.
// Retail: 0x1002e900
HRESULT XMLLexer::Document()
{
    m_Token = NextToken();
    if (m_Token == XML_TOKEN_SPACE)
        m_Token = NextToken();
    if (m_Token == XML_TOKEN_OPEN)
        return Element(m_Token);
    return Fail(GUN_E_XML_SYNTAX);
}

// Retail: 0x1002e940
HRESULT XMLLexer::Element(XMLToken tokenIn)
{
    if (tokenIn != XML_TOKEN_OPEN)
        return Fail(GUN_E_XML_SYNTAX);
    const HRESULT result = ElementHead(XML_TOKEN_OPEN);
    if (result < 0)
        return result;
    return ElementTail(m_Token);
}

// Saves the element name before the next token can overwrite it.
// Retail: 0x1002e980
HRESULT XMLLexer::ElementHead(XMLToken tokenIn)
{
    if (tokenIn != XML_TOKEN_OPEN)
        return Fail(GUN_E_XML_SYNTAX);
    m_Token = NextToken();
    if (m_Token != XML_TOKEN_NAME)
        return Fail(GUN_E_XML_SYNTAX);
    m_ElementLength = m_TokenLength;
    m_Count = 0;
    m_ElementName = m_TokenStart;
    m_Token = NextToken();
    return AttrList(m_Token);
}

// The token after '>' or "/>" is read before the handler sees the element.
// Retail: 0x1002e9f0
HRESULT XMLLexer::ElementTail(XMLToken tokenIn)
{
    if (tokenIn == XML_TOKEN_CLOSE)
    {
        m_Token = NextToken();
        m_Starts[m_Count] = nullptr;
        HRESULT result = m_Handler->StartElement(m_ElementName, m_ElementLength, m_Count, m_Starts, m_Lengths);
        m_Count = 0;
        if (result < 0)
            return result;
        result = Content(m_Token);
        if (result < 0)
            return result;
        return EndTag(m_Token);
    }
    if (tokenIn != XML_TOKEN_EMPTY_CLOSE)
        return Fail(GUN_E_XML_SYNTAX);
    m_Token = NextToken();
    m_Starts[m_Count] = nullptr;
    const HRESULT result = m_Handler->StartElement(m_ElementName, m_ElementLength, m_Count, m_Starts, m_Lengths);
    m_Count = 0;
    if (result < 0)
        return result;
    return m_Handler->EndElement(nullptr, 0);
}

// Skips leading whitespace before text, a child element or the closing tag.
// Retail: 0x1002eae0
HRESULT XMLLexer::Content(XMLToken tokenIn)
{
    switch (tokenIn)
    {
    case XML_TOKEN_SPACE:
        m_Token = NextToken();
        if (m_Token == XML_TOKEN_OPEN || m_Token == XML_TOKEN_END_OPEN || m_Token == XML_TOKEN_TEXT)
            return TextContent(m_Token);
        return Fail(GUN_E_XML_SYNTAX);
    case XML_TOKEN_OPEN:
    case XML_TOKEN_END_OPEN:
    case XML_TOKEN_TEXT:
        return TextContent(tokenIn);
    default:
        return Fail(GUN_E_XML_SYNTAX);
    }
}

// The handler's result for text is not used.
// Retail: 0x1002eb50
HRESULT XMLLexer::TextContent(XMLToken tokenIn)
{
    if (tokenIn == XML_TOKEN_OPEN)
    {
        const HRESULT result = Element(XML_TOKEN_OPEN);
        if (result < 0)
            return result;
        return Children(m_Token);
    }
    if (tokenIn == XML_TOKEN_END_OPEN)
        return S_OK;
    if (tokenIn != XML_TOKEN_TEXT)
        return Fail(GUN_E_XML_SYNTAX);
    m_Token = NextToken();
    m_Handler->Text(m_TokenStart, m_TokenLength);
    return S_OK;
}

// Retail: 0x1002ebc0
HRESULT XMLLexer::Children(XMLToken tokenIn)
{
    if (tokenIn == XML_TOKEN_SPACE)
    {
        m_Token = NextToken();
        return ChildElement(m_Token);
    }
    if (tokenIn == XML_TOKEN_OPEN || tokenIn == XML_TOKEN_END_OPEN)
        return ChildElement(tokenIn);
    return Fail(GUN_E_XML_SYNTAX);
}

// The siblings are taken in a loop that does what Children does. The original calls Children
// for the next sibling, which calls this function again: two calls deeper per sibling, so some
// 40,000 siblings from a server exhaust a 1 MB stack.
// Retail: 0x1002ec10
HRESULT XMLLexer::ChildElement(XMLToken tokenIn)
{
    for (;;)
    {
        if (tokenIn == XML_TOKEN_END_OPEN)
            return S_OK;
        if (tokenIn != XML_TOKEN_OPEN)
            return Fail(GUN_E_XML_SYNTAX);
        const HRESULT result = Element(XML_TOKEN_OPEN);
        if (result < 0)
            return result;
        tokenIn = m_Token;
        if (tokenIn == XML_TOKEN_SPACE)
        {
            m_Token = NextToken();
            tokenIn = m_Token;
        }
        else if (tokenIn != XML_TOKEN_OPEN && tokenIn != XML_TOKEN_END_OPEN)
        {
            return Fail(GUN_E_XML_SYNTAX);
        }
    }
}

// Whitespace must separate successive attributes. Trailing whitespace is optional.
// Retail: 0x1002ec50
HRESULT XMLLexer::AttrList(XMLToken tokenIn)
{
    if (tokenIn == XML_TOKEN_SPACE)
    {
        m_Token = NextToken();
        return AttrNext(m_Token);
    }
    if (tokenIn == XML_TOKEN_CLOSE || tokenIn == XML_TOKEN_EMPTY_CLOSE)
        return S_OK;
    return Fail(GUN_E_XML_SYNTAX);
}

// Retail: 0x1002ec90
HRESULT XMLLexer::AttrNext(XMLToken tokenIn)
{
    if (tokenIn == XML_TOKEN_CLOSE || tokenIn == XML_TOKEN_EMPTY_CLOSE)
        return S_OK;
    if (tokenIn != XML_TOKEN_NAME)
        return Fail(GUN_E_XML_SYNTAX);
    const HRESULT result = AttrName(XML_TOKEN_NAME);
    if (result < 0)
        return result;
    return AttrList(m_Token);
}

// Name and value take one entry each; 2 * XML_MAX_ATTRIBUTES entries.
// Retail: 0x1002ece0
HRESULT XMLLexer::AttrName(XMLToken tokenIn)
{
    if (tokenIn != XML_TOKEN_NAME)
        return Fail(GUN_E_XML_SYNTAX);
    wchar_t* const start = m_TokenStart;
    const int nameLength = m_TokenLength;
    if (m_Count >= 2 * XML_MAX_ATTRIBUTES)
        return Fail(GUN_E_XML_TOOMANYATTRIBUTES);
    m_Starts[m_Count] = start;
    m_Lengths[m_Count] = nameLength;
    ++m_Count;
    m_Token = NextToken();
    return AttrEquals(m_Token);
}

// Retail: 0x1002ed60
HRESULT XMLLexer::AttrEquals(XMLToken tokenIn)
{
    if (tokenIn == XML_TOKEN_SPACE)
    {
        tokenIn = NextToken();
        m_Token = tokenIn;
    }
    if (tokenIn != XML_TOKEN_EQUALS)
        return Fail(GUN_E_XML_SYNTAX);
    m_Token = NextToken();
    return AttrValue(m_Token);
}

// Retail: 0x1002eda0
HRESULT XMLLexer::AttrValue(XMLToken tokenIn)
{
    if (tokenIn == XML_TOKEN_SPACE)
    {
        tokenIn = NextToken();
        m_Token = tokenIn;
    }
    if (tokenIn != XML_TOKEN_QUOTE)
        return Fail(GUN_E_XML_SYNTAX);
    m_Token = NextToken();
    if (m_Token != XML_TOKEN_VALUE)
        return Fail(GUN_E_XML_SYNTAX);
    const int valueLength = m_TokenLength;
    wchar_t* const start = m_TokenStart;
    if (m_Count >= 2 * XML_MAX_ATTRIBUTES)
        return Fail(GUN_E_XML_TOOMANYATTRIBUTES);
    m_Starts[m_Count] = start;
    m_Lengths[m_Count] = valueLength;
    ++m_Count;
    m_Token = NextToken();
    if (m_Token != XML_TOKEN_QUOTE)
        return Fail(GUN_E_XML_SYNTAX);
    m_Token = NextToken();
    return S_OK;
}

// "</" not followed by a name is recorded as an error but returns S_OK without closing the
// element; the open element then fails Finish.
// Retail: 0x1002ee70
HRESULT XMLLexer::EndTag(XMLToken tokenIn)
{
    if (tokenIn != XML_TOKEN_END_OPEN)
        return Fail(GUN_E_XML_SYNTAX);
    m_Token = NextToken();
    if (m_Token != XML_TOKEN_NAME)
    {
        Fail(GUN_E_XML_SYNTAX);
        return S_OK;
    }
    const XMLToken after = NextToken();
    m_Token = after;
    // The name is taken after the next token: when that token is '"' or "/>" its start has
    // replaced the name's while the length is still the name's, and the handler writes its NUL
    // at that start plus the length. At index m_Length or m_Length + 1 the write lands in the
    // 'ZEnd' word that follows the text in the same block, and parsing goes on. An end tag whose
    // write would leave the block is refused with GUN_E_XML_TAGMISMATCH (the original damages
    // the heap there).
    if (m_TokenStart - m_Base + m_TokenLength >= m_Length + 2)
        return GUN_E_XML_TAGMISMATCH;
    const HRESULT result = m_Handler->EndElement(m_TokenStart, m_TokenLength);
    if (result < 0)
        return result;
    return EndTagClose(after);
}

// Retail: 0x1002eee0
HRESULT XMLLexer::EndTagClose(XMLToken tokenIn)
{
    if (tokenIn == XML_TOKEN_SPACE)
    {
        tokenIn = NextToken();
        m_Token = tokenIn;
    }
    if (tokenIn != XML_TOKEN_CLOSE)
        return Fail(GUN_E_XML_SYNTAX);
    m_Token = NextToken();
    return S_OK;
}

// ---------------------------------------------------------------------------------------------
// Driver
// ---------------------------------------------------------------------------------------------

// source starts at null, so a failed allocation of the document frees nothing.
// Retail: 0x1001cb50
HRESULT __stdcall GunXMLParse(wchar_t* text, int length, bool takeText, CXmlDocument** documentOut,
                              int* errorLine, int* errorColumn)
{
    XMLLexer lexer;
    CXmlSaxHandler handler;
    wchar_t* source = nullptr;
    HRESULT result;
    CXmlDocument* const document = new (std::nothrow) CXmlDocument;
    if (document == nullptr)
    {
        result = E_OUTOFMEMORY;
        goto FreeSource;
    }
    CXmlSaxHandler::SetDocument(&handler, document);
    lexer.Init(&handler);
    if (takeText)
    {
        source = text;
    }
    else
    {
        source = GunStrDupW(text);
        if (source == nullptr)
        {
            result = E_OUTOFMEMORY;
            goto FreeDocument;
        }
    }
    result = lexer.Parse(source, length);
    if (result < 0)
    {
        lexer.GetErrorPos(errorLine, errorColumn);
        goto FreeDocument;
    }
    result = CXmlSaxHandler::Finish(&handler);
    if (result < 0)
        goto FreeDocument;
    CXmlDocument::SetText(document, source);
    *documentOut = document;
    return result;

FreeDocument:
    document->~CXmlDocument();
    GunFree(document);
FreeSource:
    if (source != nullptr && !takeText)
        GunFree(source);
    return result;
}
