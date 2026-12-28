// The send buffer for the server and its interface.
//
// A message is appended and sent at once, so each becomes one DirectPlay send. The buffer is one
// block: a GunBufferHeader and at least 0x578 bytes of data. Its sizes have 16 bits, so it holds
// at most 0xfff3 bytes. A send gives the block to DirectPlay, which keeps it until SEND_COMPLETE
// frees it.
//
// Retail: gundll.dll, class CEndpoint.

#pragma once

#include <windows.h>

#include <cstddef>

class CGunAllocator;
class CGunDP8Sender;

// In front of the data, in the same block.
struct GunBufferHeader
{
    unsigned long Owner;
    unsigned long HeaderWord;
    unsigned char CompletionFlag;  // nonzero: the end of the send is queued
};

// Header and data must stay below this size, because the sizes have 16 bits.
constexpr unsigned long GUN_BUFFER_BLOCK_LIMIT = 0x10000;

class CGunEndpoint
{
public:
    // Appends data; a full buffer is sent or made larger first. written may be null; it gets the
    // address of the bytes in the buffer.
    virtual HRESULT __stdcall Append(unsigned char** written, const void* data, unsigned long length) = 0;
    virtual unsigned long __stdcall GetOwner() const = 0;
    virtual unsigned long __stdcall GetCapacity() const = 0;
    virtual unsigned long __stdcall GetUsed() const = 0;
    virtual unsigned long __stdcall GetFree() const = 0;
    // The options of the next send. A nonzero NoGuarantee sends without DPNSEND_GUARANTEED.
    virtual void __stdcall SetPriority(unsigned long value) = 0;
    virtual unsigned long __stdcall GetPriority() const = 0;
    virtual void __stdcall SetNoGuarantee(unsigned long value) = 0;
    virtual unsigned long __stdcall GetNoGuarantee() const = 0;
    virtual void __stdcall SetTimeout(unsigned long value) = 0;
    virtual unsigned long __stdcall GetTimeout() const = 0;
    virtual void __stdcall SetHeaderWord(unsigned long value) = 0;
    virtual unsigned long __stdcall GetHeaderWord() const = 0;
    // Sends the buffer. S_OK when it is empty.
    virtual HRESULT __stdcall Flush() = 0;
    // Frees the buffer without sending it.
    virtual HRESULT __stdcall Discard() = 0;
    // Nonzero: Append sends a full buffer instead of making it larger.
    virtual void __stdcall SetAutoFlush(unsigned long value) = 0;
    virtual unsigned long __stdcall GetAutoFlush() const = 0;
    // Nonzero: the end of the send is queued for the glue; otherwise the buffer is freed at once.
    virtual void __stdcall SetCompletionFlag(unsigned char value) = 0;
    virtual unsigned char __stdcall GetCompletionFlag() const = 0;
};

class CGunEndpointBuffer
{
public:
    // Takes a reference to allocator.
    CGunEndpointBuffer(unsigned long owner, CGunAllocator* allocator);
    // A buffer that was not sent is not freed.
    virtual ~CGunEndpointBuffer();

    // Makes a buffer of at least 0x578 bytes. Only the low 16 bits of size count. E_INVALIDARG
    // when it would be too large. data may be null.
    HRESULT AllocBuffer(unsigned long size, unsigned char** data);
    // Moves the content to a larger buffer. Limits as for AllocBuffer.
    HRESULT GrowBuffer(unsigned long size, unsigned char** data);
    unsigned char* GetBuffer() const;
    // Forgets the buffer without freeing it.
    void ResetBuffer();
    void FreeBuffer();
    // Appends the low 16 bits of length bytes. E_FAIL for no bytes or when they do not fit.
    // writePosition may be null.
    HRESULT AppendBytes(unsigned char** writePosition, const void* data, unsigned long length);
    // 0x578 without a buffer.
    unsigned short GetCapacity() const;
    unsigned short GetUsed() const;
    unsigned long GetFree() const;

protected:
    unsigned long m_Owner;               // 0 for the client

private:
    CGunAllocator* m_Allocator;
    unsigned char* m_Data;               // null without a buffer
    unsigned char* m_WritePosition;
    unsigned short m_Capacity;
};

class CGunClientEndpoint : public CGunEndpointBuffer, public CGunEndpoint
{
public:
    CGunClientEndpoint(CGunDP8Sender* sender, unsigned long owner, CGunAllocator* allocator);
    ~CGunClientEndpoint() override;

    // Sends the buffer and forgets it. DPNSUCCESS_PENDING counts as S_OK.
    HRESULT SendBuffer();
    // Makes room for length more bytes and at least half of the old capacity.
    HRESULT GrowFor(unsigned long length, unsigned char** data);

    HRESULT __stdcall Append(unsigned char** written, const void* bytes, unsigned long length) override;
    unsigned long __stdcall GetOwner() const override;
    unsigned long __stdcall GetCapacity() const override;
    unsigned long __stdcall GetUsed() const override;
    unsigned long __stdcall GetFree() const override;
    void __stdcall SetPriority(unsigned long value) override;
    unsigned long __stdcall GetPriority() const override;
    void __stdcall SetNoGuarantee(unsigned long value) override;
    unsigned long __stdcall GetNoGuarantee() const override;
    void __stdcall SetTimeout(unsigned long value) override;
    unsigned long __stdcall GetTimeout() const override;
    void __stdcall SetHeaderWord(unsigned long value) override;
    unsigned long __stdcall GetHeaderWord() const override;
    HRESULT __stdcall Flush() override;
    HRESULT __stdcall Discard() override;
    void __stdcall SetAutoFlush(unsigned long value) override;
    unsigned long __stdcall GetAutoFlush() const override;
    void __stdcall SetCompletionFlag(unsigned char value) override;
    unsigned char __stdcall GetCompletionFlag() const override;

private:
    CGunDP8Sender* m_Sender;
    unsigned long m_Priority;
    unsigned long m_NoGuarantee;
    unsigned long m_Timeout;
    unsigned long m_HeaderWord;
    unsigned long m_AutoFlush;
    unsigned char m_CompletionFlag;
};
