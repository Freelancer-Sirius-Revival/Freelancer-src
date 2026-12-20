// The RegExp component: Henry Spencer's regexp (compile and execute) behind the IRegExp interface,
// with its component factory.
//
// RegisterRegExpComponent registers the factory with the component manager; DllMain calls it.
//
// Retail: dacom.dll, the RegExp component.

#include "DACOMInternal.h"
#include "LuaProfile/LuaProfile.h"
#include "Decomp/MsvcrtCompat.h"

#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>
#include <map>
#include <new>

// Types and helpers local to this file.
namespace
{
    // ---------------------------------------------------------------------------------------
    // Henry Spencer's regexp compiler and matcher behind IRegExp

    // Node opcodes (OP(p) = p[0]; NEXT offset in p[1..2], big-endian; operand from p+3).
    enum RegexOpcode : char
    {
        REG_OP_END = 0,
        REG_OP_BOL = 1,
        REG_OP_EOL = 2,
        REG_OP_ANY = 3,
        REG_OP_ANY_OF = 4,
        REG_OP_ANY_BUT = 5,
        REG_OP_BRANCH = 6,
        REG_OP_BACK = 7,
        REG_OP_EXACTLY = 8,
        REG_OP_NOTHING = 9,
        REG_OP_STAR = 10,
        REG_OP_PLUS = 11,
        REG_OP_WORD_START = 12, // "\<"
        REG_OP_WORD_END = 13,   // "\>"
        REG_OP_OPEN = 20,
        REG_OP_CLOSE = 30,
    };

    const int REG_SUB_EXPRESSIONS = 10;
    const unsigned char REG_MAGIC = 0x9c;
    // The opcode and the two link bytes in front of every node's operand.
    constexpr int REG_NODE_HEADER_SIZE = 3;
    // The links are 16-bit offsets, so a program must stay below this size.
    constexpr long REG_MAX_PROGRAM_SIZE = 0x7fff;
    // GetCaptureOffsetFromMatch and GetCaptureOffsetFromSubject for a capture without a match.
    constexpr int NO_CAPTURE_OFFSET = -1;

    // Parse flags.
    enum RegexParseFlag : int
    {
        REG_WORST = 0,
        REG_HAS_WIDTH = 1,
        REG_SIMPLE = 2,
        REG_SP_START = 4,
    };

    // A compiled program, malloc'd as the header plus the code size: the capture pointers, the
    // first-character and anchor hints, the longest literal every match contains, and the code.
    struct RegexpProgram
    {
        const char* StartP[REG_SUB_EXPRESSIONS];
        const char* EndP[REG_SUB_EXPRESSIONS];
        char RegStart;
        char RegAnch;
        char* RegMust;
        int RegMLen;
        char Program[1];
    };

    // Compiler / matcher globals (not reentrant).
    const char* s_RegParse = nullptr; // borrowed pattern cursor
    int s_RegNpar = 0;
    char s_RegDummy = 0;
    char* s_RegCode = nullptr;
    long s_RegSize = 0;
    const char* s_RegInput = nullptr; // borrowed subject cursor
    const char* s_RegBol = nullptr;   // subject start
    const char** s_RegStartP = nullptr; // writable capture pointers
    const char** s_RegEndP = nullptr;   // writable capture pointers

    char* RegBranch(int* flagP);
    char* RegPiece(int* flagP);
    char* RegAtom(int* flagP);

    char* RegOperand(char* node) { return node + REG_NODE_HEADER_SIZE; }

    // Follow the relative link backwards for REG_OP_BACK and forwards for all other nodes.
    // Retail: 0x065b5a00
    char* RegNext(char* node)
    {
        if (node == &s_RegDummy)
            return nullptr;
        const int offset = (((unsigned char)(node[1])) << 8) + (unsigned char)(node[2]);
        if (offset == 0)
            return nullptr;
        if (node[0] == REG_OP_BACK)
            return node - offset;
        return node + offset;
    }

    // Emits a node (or only counts it in the sizing pass).
    // Retail: 0x065b5340
    char* RegNode(char op)
    {
        char* ret = s_RegCode;
        if (ret == &s_RegDummy)
        {
            s_RegSize += REG_NODE_HEADER_SIZE;
            return ret;
        }
        char* ptr = ret;
        *ptr++ = op;
        *ptr++ = '\0';
        *ptr++ = '\0';
        s_RegCode = ptr;
        return ret;
    }

    // Count one byte on the sizing pass and emit it on the second pass.
    // Retail: 0x065b5380
    void RegC(char byte)
    {
        if (s_RegCode != &s_RegDummy)
            *s_RegCode++ = byte;
        else
            ++s_RegSize;
    }

    // Inserts a node in front of operand, moving the code up 3 bytes.
    // Retail: 0x065b53b0
    void RegInsert(char op, char* operand)
    {
        if (s_RegCode == &s_RegDummy)
        {
            s_RegSize += REG_NODE_HEADER_SIZE;
            return;
        }
        char* source = s_RegCode;
        s_RegCode += REG_NODE_HEADER_SIZE;
        char* destination = s_RegCode;
        while (source > operand)
            *--destination = *--source;
        char* place = operand;
        *place++ = op;
        *place++ = '\0';
        *place++ = '\0';
    }

    // Points the last node of a chain at value.
    // Retail: 0x065b5400
    void RegTail(char* node, char* value)
    {
        if (node == &s_RegDummy)
            return;
        char* scan = node;
        for (;;)
        {
            char* temp = RegNext(scan);
            if (temp == nullptr)
                break;
            scan = temp;
        }
        int offset = 0;
        if (scan[0] == REG_OP_BACK)
            offset = (int)(scan - value);
        else
            offset = (int)(value - scan);
        scan[1] = (char)((offset >> 8) & 0xff);
        scan[2] = (char)(offset & 0xff);
    }

    // RegTail on the operand of a BRANCH.
    // Retail: 0x065b5460
    void RegOpTail(char* node, char* value)
    {
        if (node == nullptr || node == &s_RegDummy || node[0] != REG_OP_BRANCH)
            return;
        RegTail(RegOperand(node), value);
    }

    // Alternation, optionally parenthesised. Alternatives are separated
    // by '|' or a newline.
    // Retail: 0x065b4b60
    char* Reg(int paren, int* flagP)
    {
        int parenNumber = 0;
        char* ret = nullptr;
        int flags = 0;

        *flagP = REG_HAS_WIDTH;
        if (paren != 0)
        {
            if (s_RegNpar >= REG_SUB_EXPRESSIONS)
                return nullptr;
            parenNumber = s_RegNpar;
            ++s_RegNpar;
            ret = RegNode((char)(REG_OP_OPEN + parenNumber));
        }

        char* branch = RegBranch(&flags);
        if (branch == nullptr)
            return nullptr;
        if (ret != nullptr)
            RegTail(ret, branch);
        else
            ret = branch;
        for (;;)
        {
            if ((flags & REG_HAS_WIDTH) == 0)
                *flagP &= ~REG_HAS_WIDTH;
            *flagP |= flags & REG_SP_START;
            if (*s_RegParse != '|' && *s_RegParse != '\n')
                break;
            ++s_RegParse;
            branch = RegBranch(&flags);
            if (branch == nullptr)
                return nullptr;
            RegTail(ret, branch);
        }

        char* ender = RegNode(paren != 0 ? (char)(REG_OP_CLOSE + parenNumber) : REG_OP_END);
        RegTail(ret, ender);
        for (char* scan = ret; scan != nullptr; scan = RegNext(scan))
            RegOpTail(scan, ender);

        if (paren != 0)
        {
            if (*s_RegParse++ != ')')
                return nullptr;
        }
        else if (*s_RegParse != '\0')
        {
            return nullptr;
        }
        return ret;
    }

    // One alternative - a run of pieces.
    // Retail: 0x065b4c80
    char* RegBranch(int* flagP)
    {
        *flagP = REG_WORST;
        char* ret = RegNode(REG_OP_BRANCH);
        char* chain = nullptr;
        while (*s_RegParse != '\0' && *s_RegParse != ')' && *s_RegParse != '\n' && *s_RegParse != '|')
        {
            int flags = 0;
            char* latest = RegPiece(&flags);
            if (latest == nullptr)
                return nullptr;
            *flagP |= flags & REG_HAS_WIDTH;
            if (chain == nullptr)
                *flagP |= flags & REG_SP_START;
            else
                RegTail(chain, latest);
            chain = latest;
        }
        if (chain == nullptr)
            RegNode(REG_OP_NOTHING);
        return ret;
    }

    bool RegIsMultiplier(char ch) { return ch == '*' || ch == '+' || ch == '?'; }

    // An atom with an optional '*', '+' or '?'.
    // Retail: 0x065b4d20
    char* RegPiece(int* flagP)
    {
        int flags = 0;
        char* ret = RegAtom(&flags);
        if (ret == nullptr)
            return nullptr;

        const char op = *s_RegParse;
        if (!RegIsMultiplier(op))
        {
            *flagP = flags;
            return ret;
        }
        if ((flags & REG_HAS_WIDTH) == 0 && op != '?')
            return nullptr;
        *flagP = op != '+' ? (REG_WORST | REG_SP_START) : (REG_WORST | REG_HAS_WIDTH);

        if (op == '*' && (flags & REG_SIMPLE) != 0)
        {
            RegInsert(REG_OP_STAR, ret);
        }
        else if (op == '*')
        {
            // x* as (x&|), where & means "self".
            RegInsert(REG_OP_BRANCH, ret);
            RegOpTail(ret, RegNode(REG_OP_BACK));
            RegOpTail(ret, ret);
            RegTail(ret, RegNode(REG_OP_BRANCH));
            RegTail(ret, RegNode(REG_OP_NOTHING));
        }
        else if (op == '+' && (flags & REG_SIMPLE) != 0)
        {
            RegInsert(REG_OP_PLUS, ret);
        }
        else if (op == '+')
        {
            // x+ as x(&|).
            char* next = RegNode(REG_OP_BRANCH);
            RegTail(ret, next);
            RegTail(RegNode(REG_OP_BACK), ret);
            RegTail(next, RegNode(REG_OP_BRANCH));
            RegTail(ret, RegNode(REG_OP_NOTHING));
        }
        else if (op == '?')
        {
            // x? as (x|).
            RegInsert(REG_OP_BRANCH, ret);
            RegTail(ret, RegNode(REG_OP_BRANCH));
            char* next = RegNode(REG_OP_NOTHING);
            RegTail(ret, next);
            RegOpTail(ret, next);
        }
        ++s_RegParse;
        if (RegIsMultiplier(*s_RegParse))
            return nullptr;
        return ret;
    }

    // The lowest level. Besides Spencer's original this build knows "\<"
    // and "\>" (word start / end), backslash escapes inside literal runs, and the class
    // escapes \- \\ \d \n \r \s \t (any other class escape is dropped).
    // Retail: 0x065b4e90
    char* RegAtom(int* flagP)
    {
        char* ret = nullptr;
        *flagP = REG_WORST;

        const char first = *s_RegParse++;
        bool literal = false;
        switch (first)
        {
        case '^':
            return RegNode(REG_OP_BOL);
        case '$':
            return RegNode(REG_OP_EOL);
        case '.':
            ret = RegNode(REG_OP_ANY);
            *flagP |= REG_HAS_WIDTH | REG_SIMPLE;
            return ret;
        case '[':
        {
            if (*s_RegParse == '^')
            {
                ret = RegNode(REG_OP_ANY_BUT);
                ++s_RegParse;
            }
            else
            {
                ret = RegNode(REG_OP_ANY_OF);
            }
            if (*s_RegParse == ']' || *s_RegParse == '-')
                RegC(*s_RegParse++);
            while (*s_RegParse != '\0' && *s_RegParse != ']')
            {
                const char ch = *s_RegParse++;
                if (ch == '-')
                {
                    if (*s_RegParse == ']' || *s_RegParse == '\0')
                    {
                        RegC('-');
                    }
                    else
                    {
                        int classValue = (unsigned char)(s_RegParse[-2]) + 1;
                        const int classEnd = (unsigned char)(*s_RegParse);
                        if (classValue > classEnd + 1)
                            return nullptr;
                        for (; classValue <= classEnd; ++classValue)
                            RegC((char)classValue);
                        ++s_RegParse;
                    }
                }
                else if (ch == '\\')
                {
                    const char escaped = *s_RegParse++;
                    switch (escaped)
                    {
                    case '-':
                        RegC('-');
                        break;
                    case '\\':
                        RegC('\\');
                        break;
                    case 'd':
                        for (int digit = '0'; digit <= '9'; ++digit)
                            RegC((char)digit);
                        break;
                    case 'n':
                        RegC('\n');
                        break;
                    case 'r':
                        RegC('\r');
                        break;
                    case 's':
                        RegC(' ');
                        RegC('\t');
                        RegC('\n');
                        RegC('\r');
                        break;
                    case 't':
                        RegC('\t');
                        break;
                    default:
                        break;
                    }
                }
                else
                {
                    RegC(ch);
                }
            }
            RegC('\0');
            if (*s_RegParse != ']')
                return nullptr;
            ++s_RegParse;
            *flagP |= REG_HAS_WIDTH | REG_SIMPLE;
            return ret;
        }
        case '(':
        {
            int flags = 0;
            ret = Reg(1, &flags);
            if (ret == nullptr)
                return nullptr;
            *flagP |= flags & (REG_HAS_WIDTH | REG_SP_START);
            return ret;
        }
        case '\0':
        case '\n':
        case '|':
        case ')':
        case '?':
        case '+':
        case '*':
            return nullptr;
        case '\\':
        {
            const char escaped = *s_RegParse++;
            if (escaped == '\0')
                return nullptr;
            if (escaped == '<')
                return RegNode(REG_OP_WORD_START);
            if (escaped == '>')
                return RegNode(REG_OP_WORD_END);
            literal = true; // the escaped char starts a literal run
            break;
        }
        default:
            literal = true;
            break;
        }

        if (!literal)
            return nullptr;

        // Literal run: back up to the first char, then copy chars while the next
        // one is not special. Before a multiplier the last char is given back (unless it is
        // the only one) so the multiplier applies to it alone.
        --s_RegParse;
        ret = RegNode(REG_OP_EXACTLY);
        const char* lastStart = nullptr;
        for (;;)
        {
            const char ch = *s_RegParse;
            ++s_RegParse;
            const char next = *s_RegParse;
            if (next == '*' || next == '+' || next == '?')
            {
                if (lastStart == nullptr)
                    RegC(ch);
                else
                    s_RegParse = lastStart;
                break;
            }
            if (next == '\0' || next == '\n' || next == '$' || next == '(' || next == ')' || next == '.' ||
                next == '[' || next == '^' || next == '|')
            {
                RegC(ch);
                break;
            }
            if (next == '\\')
            {
                RegC(ch);
                const char escaped = s_RegParse[1];
                if (escaped == '\0' || escaped == '<' || escaped == '>')
                    break;
                lastStart = s_RegParse;
                ++s_RegParse;
                continue;
            }
            RegC(ch);
            lastStart = s_RegParse;
        }
        RegC('\0');
        *flagP |= REG_HAS_WIDTH;
        if (lastStart == nullptr)
            *flagP |= REG_SIMPLE;
        return ret;
    }

    // Two passes (size, then emit). Unlike Spencer's original there is
    // no regerror; every failure just returns null (the second-pass failure leaks the block).
    // Retail: 0x065b4a10
    RegexpProgram* RegComp(const char* expression)
    {
        if (expression == nullptr)
            return nullptr;

        int flags = 0;
        s_RegParse = expression;
        s_RegNpar = 1;
        s_RegSize = 0;
        s_RegCode = &s_RegDummy;
        RegC((char)REG_MAGIC);
        if (Reg(0, &flags) == nullptr)
            return nullptr;
        if (s_RegSize >= REG_MAX_PROGRAM_SIZE)
            return nullptr;

        RegexpProgram* program = static_cast<RegexpProgram*>(malloc(sizeof(RegexpProgram) + s_RegSize));
        if (program == nullptr)
            return nullptr;

        s_RegParse = expression;
        s_RegNpar = 1;
        s_RegCode = program->Program;
        RegC((char)REG_MAGIC);
        if (Reg(0, &flags) == nullptr)
            return nullptr;

        program->RegStart = '\0';
        program->RegAnch = 0;
        program->RegMust = nullptr;
        program->RegMLen = 0;
        char* scan = program->Program + 1;
        if (RegNext(scan)[0] != REG_OP_END)
            return program;

        scan = RegOperand(scan);
        if (scan[0] == REG_OP_EXACTLY)
            program->RegStart = *RegOperand(scan);
        else if (scan[0] == REG_OP_BOL)
            ++program->RegAnch;

        if ((flags & REG_SP_START) == 0)
            return program;

        char* longest = nullptr;
        int length = 0;
        for (; scan != nullptr; scan = RegNext(scan))
        {
            if (scan[0] == REG_OP_EXACTLY && (int)(std::strlen(RegOperand(scan))) >= length)
            {
                longest = RegOperand(scan);
                length = (int)(std::strlen(RegOperand(scan)));
            }
        }
        program->RegMust = longest;
        program->RegMLen = length;
        return program;
    }

    int RegMatch(char* program);

    // How many times the simple node
    // at node matches from s_RegInput; s_RegInput is left after the run.
    // Retail: 0x065b5910
    int RegRepeat(char* node)
    {
        int count = 0;
        const char* scan = s_RegInput;
        char* operand = RegOperand(node);
        switch (node[0])
        {
        case REG_OP_ANY:
            count = (int)(std::strlen(scan));
            scan += count;
            break;
        case REG_OP_EXACTLY:
            while (*operand == *scan)
            {
                ++count;
                ++scan;
            }
            break;
        case REG_OP_ANY_OF:
            while (*scan != '\0' && std::strchr(operand, *scan) != nullptr)
            {
                ++count;
                ++scan;
            }
            break;
        case REG_OP_ANY_BUT:
            while (*scan != '\0' && std::strchr(operand, *scan) == nullptr)
            {
                ++count;
                ++scan;
            }
            break;
        default:
            count = 0;
            break;
        }
        s_RegInput = scan;
        return count;
    }

    // isalnum gets the byte value so the CRT's range assertion cannot fire.
    bool RegIsWordChar(char ch) { return isalnum((unsigned char)ch) != 0 || ch == '_'; }

    // Try alternatives in order and shorten greedy repetitions on failure.
    // Record capture boundaries only when the rest of the pattern matches.
    // Retail: 0x065b55f0
    int RegMatch(char* program)
    {
        char* scan = program;
        while (scan != nullptr)
        {
            char* next = RegNext(scan);
            const int op = (int)(scan[0]);
            if (op == REG_OP_BOL)
            {
                if (s_RegInput != s_RegBol)
                    return 0;
            }
            else if (op == REG_OP_EOL)
            {
                if (*s_RegInput != '\0')
                    return 0;
            }
            else if (op == REG_OP_WORD_START)
            {
                if (!RegIsWordChar(*s_RegInput))
                    return 0;
                if (s_RegInput > s_RegBol && RegIsWordChar(s_RegInput[-1]))
                    return 0;
            }
            else if (op == REG_OP_WORD_END)
            {
                if (RegIsWordChar(*s_RegInput))
                    return 0;
            }
            else if (op == REG_OP_ANY)
            {
                if (*s_RegInput == '\0')
                    return 0;
                ++s_RegInput;
            }
            else if (op == REG_OP_EXACTLY)
            {
                char* operand = RegOperand(scan);
                if (*operand != *s_RegInput)
                    return 0;
                const int length = (int)(std::strlen(operand));
                if (length > 1 && std::strncmp(operand, s_RegInput, length) != 0)
                    return 0;
                s_RegInput += length;
            }
            else if (op == REG_OP_ANY_OF)
            {
                if (*s_RegInput == '\0' || std::strchr(RegOperand(scan), *s_RegInput) == nullptr)
                    return 0;
                ++s_RegInput;
            }
            else if (op == REG_OP_ANY_BUT)
            {
                if (*s_RegInput == '\0' || std::strchr(RegOperand(scan), *s_RegInput) != nullptr)
                    return 0;
                ++s_RegInput;
            }
            else if (op == REG_OP_NOTHING || op == REG_OP_BACK)
            {
            }
            else if (op > REG_OP_OPEN && op < REG_OP_OPEN + REG_SUB_EXPRESSIONS)
            {
                const int number = op - REG_OP_OPEN;
                const char* save = s_RegInput;
                if (RegMatch(next) == 0)
                    return 0;
                if (s_RegStartP[number] == nullptr)
                    s_RegStartP[number] = save;
                return 1;
            }
            else if (op > REG_OP_CLOSE && op < REG_OP_CLOSE + REG_SUB_EXPRESSIONS)
            {
                const int number = op - REG_OP_CLOSE;
                const char* save = s_RegInput;
                if (RegMatch(next) == 0)
                    return 0;
                if (s_RegEndP[number] == nullptr)
                    s_RegEndP[number] = save;
                return 1;
            }
            else if (op == REG_OP_BRANCH)
            {
                if (next[0] != REG_OP_BRANCH)
                {
                    next = RegOperand(scan); // no choice, avoid recursion
                }
                else
                {
                    do
                    {
                        const char* save = s_RegInput;
                        if (RegMatch(RegOperand(scan)) != 0)
                            return 1;
                        s_RegInput = save;
                        scan = RegNext(scan);
                    } while (scan != nullptr && scan[0] == REG_OP_BRANCH);
                    return 0;
                }
            }
            else if (op == REG_OP_STAR || op == REG_OP_PLUS)
            {
                char nextCh = '\0';
                if (next[0] == REG_OP_EXACTLY)
                    nextCh = *RegOperand(next);
                const int minimum = op == REG_OP_STAR ? 0 : 1;
                const char* save = s_RegInput;
                int number = RegRepeat(RegOperand(scan));
                while (number >= minimum)
                {
                    if (nextCh == '\0' || *s_RegInput == nextCh)
                    {
                        if (RegMatch(next) != 0)
                            return 1;
                    }
                    --number;
                    s_RegInput = save + number;
                }
                return 0;
            }
            else if (op == REG_OP_END)
            {
                return 1;
            }
            else
            {
                return 0; // OPEN+0, CLOSE+0 and unknown opcodes
            }
            scan = next;
        }
        return 0;
    }

    // One attempt at start.
    // Retail: 0x065b5580
    int RegTry(RegexpProgram* program, const char* start)
    {
        s_RegInput = start;
        s_RegStartP = program->StartP;
        s_RegEndP = program->EndP;
        for (int index = 0; index < REG_SUB_EXPRESSIONS; ++index)
        {
            program->StartP[index] = nullptr;
            program->EndP[index] = nullptr;
        }
        if (RegMatch(program->Program + 1) != 0)
        {
            program->StartP[0] = start;
            program->EndP[0] = s_RegInput;
            return 1;
        }
        return 0;
    }

    // A missing required substring rules out the whole input. Only the anchor and the first
    // character restrict where a match can start.
    // Retail: 0x065b5490
    int RegExec(RegexpProgram* program, const char* string)
    {
        if (program == nullptr || string == nullptr)
            return 0;
        if ((unsigned char)(program->Program[0]) != REG_MAGIC)
            return 0;

        if (program->RegMust != nullptr)
        {
            const char* scan = std::strchr(string, program->RegMust[0]);
            while (scan != nullptr)
            {
                if (std::strncmp(scan, program->RegMust, program->RegMLen) == 0)
                    break;
                ++scan;
                scan = std::strchr(scan, program->RegMust[0]);
            }
            if (scan == nullptr)
                return 0;
        }

        s_RegBol = string;
        if (program->RegAnch != 0)
            return RegTry(program, string);

        const char* scan = string;
        if (program->RegStart != '\0')
        {
            scan = std::strchr(scan, program->RegStart);
            while (scan != nullptr)
            {
                if (RegTry(program, scan) != 0)
                    return 1;
                ++scan;
                scan = std::strchr(scan, program->RegStart);
            }
            return 0;
        }
        for (;;)
        {
            if (RegTry(program, scan) != 0)
                return 1;
            if (*scan++ == '\0')
                return 0;
        }
    }

    // The RegExp object: the compiled program, the last subject and match result, and a
    // scratch buffer for CopyCapture.
    class CRegExp final : public IRegExp
    {
    public:
        // Retail: 0x065b5a30
        CRegExp() : m_CaptureBuffer(nullptr), m_Program(nullptr), m_Subject(nullptr), m_RefCount(1) {}

        // Retail: 0x065b5a50
        ~CRegExp()
        {
            if (m_Program != nullptr)
                free(m_Program);
            FreeBuffer();
        }

        CRegExp(const CRegExp&) = delete;
        CRegExp& operator=(const CRegExp&) = delete;

        // "1.11_IRegExp" and "1.11_IDAComponent" both answer with the same face; *out is
        // cleared only on a miss.
        // Retail: 0x065b5d60
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            if (std::strcmp(IID_IRegExp, iid) == 0 || std::strcmp(IID_IDAComponent, iid) == 0)
            {
                IDAComponent* face = static_cast<IRegExp*>(this);
                face->AddRef();
                *out = face;
                return GR_OK;
            }
            *out = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }

        // Retail: 0x065b5e10
        unsigned long DACOM_API AddRef() override { return ++m_RefCount; }

        // Retail: 0x065b5e20
        unsigned long DACOM_API Release() override
        {
            if (m_RefCount > 0)
                --m_RefCount;
            if (m_RefCount != 0)
                return m_RefCount;
            m_RefCount = 1;
            delete this;
            return 0;
        }

        // Retail: 0x065b5ac0
        bool DACOM_API CompilePattern(const char* pattern) override
        {
            if (m_Program != nullptr)
            {
                free(m_Program);
                m_Program = nullptr;
            }
            m_Program = RegComp(pattern);
            return m_Program != nullptr;
        }

        // Captures point into the caller's subject until the next search or recompile.
        // Retail: 0x065b5b00
        int DACOM_API Search(const char* subjectIn) override
        {
            m_Subject = subjectIn;
            m_MatchResult = 0;
            if (m_Program != nullptr)
                m_MatchResult = RegExec(m_Program, subjectIn);
            return m_MatchResult;
        }

        // A null buffer requests scratch space owned by this object. For a caller's buffer,
        // size limits the bytes copied and excludes the trailing NUL.
        // Retail: 0x065b5b30
        char* DACOM_API CopyCapture(int index, char* buffer, int size, int skip, int nullOnFail) override
        {
            if (m_Program != nullptr && m_MatchResult != 0 && m_Program->StartP[index] != nullptr &&
                m_Program->EndP[index] != nullptr)
            {
                int length = (int)(m_Program->EndP[index] - m_Program->StartP[index]) - skip;
                char* destination = buffer;
                if (destination != nullptr)
                {
                    if (length > size)
                        length = size;
                }
                else
                {
                    AllocateBuffer((unsigned int)(length + 1));
                    destination = m_CaptureBuffer;
                }
                std::memcpy(destination, m_Program->StartP[index] + skip, (size_t)length);
                destination[length] = '\0';
                return destination;
            }

            char* destination = buffer;
            if (destination == nullptr)
            {
                AllocateBuffer(1);
                destination = m_CaptureBuffer;
            }
            destination[0] = '\0';
            return nullOnFail != 0 ? nullptr : destination;
        }

        // Retail: 0x065b5be0
        int DACOM_API GetCaptureOffsetFromMatch(int index) override
        {
            if (m_Program == nullptr || m_MatchResult == 0 || m_Program->StartP[index] == nullptr)
                return NO_CAPTURE_OFFSET;
            return (int)(m_Program->StartP[index] - m_Program->StartP[0]);
        }

        // Retail: 0x065b5c10
        int DACOM_API GetCaptureOffsetFromSubject(int index) override
        {
            if (m_Program == nullptr || m_MatchResult == 0 || m_Program->StartP[index] == nullptr)
                return NO_CAPTURE_OFFSET;
            return (int)(m_Program->StartP[index] - m_Subject);
        }

    private:
        // Retail: 0x065b5a80
        void AllocateBuffer(unsigned int bytes)
        {
            FreeBuffer();
            m_CaptureBuffer = new char[bytes];
        }

        // Retail: 0x065b5aa0
        void FreeBuffer()
        {
            if (m_CaptureBuffer != nullptr)
            {
                delete[] m_CaptureBuffer;
                m_CaptureBuffer = nullptr;
            }
        }

        char* m_CaptureBuffer;
        RegexpProgram* m_Program;
        int m_MatchResult;         // left unset by the constructor
        const char* m_Subject;
        unsigned long m_RefCount;
    };

    // The "RegExp" factory. QueryInterface, AddRef and Release are the same code as the parser
    // factories'.
    class CRegExpFactory final : public IComponentFactory
    {
    public:
        explicit CRegExpFactory(const char* nameIn) : m_RefCount(1), m_Name(nameIn) {}

        // Retail: 0x065b4700
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            *out = nullptr;
            if (std::strcmp(iid, IID_IComponentFactory) != 0)
                return GR_INTERFACE_UNSUPPORTED;
            *out = static_cast<IComponentFactory*>(this);
            AddRef();
            return GR_OK;
        }

        // Retail: 0x065b4740
        unsigned long DACOM_API AddRef() override { return ++m_RefCount; }

        // Retail: 0x065b5c90
        unsigned long DACOM_API Release() override
        {
            if (m_RefCount > 0)
                --m_RefCount;
            if (m_RefCount != 0)
                return m_RefCount;
            m_RefCount = 1;
            delete this;
            return 0;
        }

        // Plain 8-byte ComponentDesc whose name matches (strcmp).
        // Retail: 0x065b5cc0
        Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override
        {
            if (desc->Size != sizeof(ComponentDesc) || std::strcmp(desc->InterfaceName, m_Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            CRegExp* object = new (std::nothrow) CRegExp();
            if (object == nullptr)
            {
                *instance = nullptr;
                return GR_OUT_OF_MEMORY;
            }
            *instance = static_cast<IRegExp*>(object);
            return GR_OK;
        }

    private:
        unsigned long m_RefCount;
        const char* m_Name;
    };
} // namespace

// The registration priority of the RegExp factory.
constexpr unsigned long REGEXP_REGISTER_PRIORITY = 0x40000000;

// Called from DllMain.
// Retail: 0x065b5c40
void RegisterRegExpComponent()
{
    CRegExpFactory* factory = new (std::nothrow) CRegExpFactory("RegExp");
    if (factory == nullptr)
        return;
    DACOM_Acquire()->RegisterComponent(factory, "RegExp",
                                       reinterpret_cast<void*>((uintptr_t)REGEXP_REGISTER_PRIORITY));
    factory->Release();
}
