"""Source previews for calls resolved by Clang outside the solution."""

from __future__ import annotations

import re

# The spelling and signature come from the active SDK. Keep short descriptions
# here so the explorer also works offline.
_WINDOWS = {
    "DisableThreadLibraryCalls": "Stops thread attach and detach notifications for a loaded DLL.",
    "SearchPath": "Searches a directory list for a file and returns its full path.",
    "GetFileVersionInfoSize": "Returns the buffer size needed to read a file's version resource.",
    "GetFileVersionInfo": "Copies a file's version resource into the supplied buffer.",
    "VerQueryValue": "Retrieves a field from a version resource loaded by GetFileVersionInfo.",
    "PostQuitMessage": "Posts WM_QUIT to the calling thread. Its message loop receives the supplied exit code.",
    "MessageBox": "Displays a modal dialog and returns the ID of the button the user chose.",
    "OutputDebugString": "Sends text to the debugger attached to this process.",
    "GetLastError": "Reads the last Windows error code for the calling thread.",
    "SetLastError": "Sets the calling thread's last Windows error code.",
    "GetModuleHandle": "Finds a module already loaded into this process.",
    "GetModuleFileName": "Copies the path of a loaded module into the supplied buffer.",
    "LoadLibrary": "Loads a module into this process and returns its handle.",
    "FreeLibrary": "Releases a reference to a loaded module.",
    "GetProcAddress": "Looks up an exported function or variable in a loaded module.",
    "GetCurrentThreadId": "Returns the identifier of the calling thread.",
    "GetCurrentProcess": "Returns a pseudo-handle for this process.",
    "ExitProcess": "Ends the process and its threads with the given exit code.",
    "TerminateProcess": "Requests immediate termination of the specified process.",
    "IsDebuggerPresent": "Checks whether a user-mode debugger is attached to this process.",
    "DebugBreak": "Raises a breakpoint exception on the calling thread.",
    "CloseHandle": "Closes an open Windows object handle.",
    "Sleep": "Suspends the current thread for a requested number of milliseconds.",
    "GetTickCount": "Returns elapsed milliseconds since startup as a 32-bit value.",
    "QueryPerformanceCounter": "Reads a high-resolution counter for measuring elapsed time.",
    "QueryPerformanceFrequency": "Returns the number of performance counter ticks per second.",
    "InitializeCriticalSection": "Initializes a lock shared by threads in this process.",
    "EnterCriticalSection": "Acquires a critical section, waiting if another thread owns it.",
    "LeaveCriticalSection": "Releases one acquisition of a critical section.",
    "DeleteCriticalSection": "Releases resources held by an unused critical section.",
    "InterlockedIncrement": "Atomically increments an integer and returns the new value.",
    "InterlockedDecrement": "Atomically decrements an integer and returns the new value.",
    "WaitForSingleObject": "Waits for an object to become signalled or for the timeout to expire.",
    "CreateFile": "Opens or creates a file or device and returns a handle.",
    "ReadFile": "Reads bytes from a file or device into a buffer.",
    "WriteFile": "Writes bytes from a buffer to a file or device.",
    "LoadString": "Loads a string resource by its numeric ID.",
    "SendMessage": "Sends a window message and waits for the window procedure to handle it.",
    "PostMessage": "Queues a window message without waiting for its handler.",
    "DestroyWindow": "Destroys a window and its child windows.",
    "GetMessage": "Waits for a message from the thread queue. Returns zero for WM_QUIT.",
    "DispatchMessage": "Passes a message to its window procedure.",
    "GetPrivateProfileString": "Reads a string from an INI section, using the default if the key is missing.",
    "GetPrivateProfileInt": "Reads an integer from an INI section.",
    "WideCharToMultiByte": "Converts UTF-16 text to bytes in a selected code page.",
    "MultiByteToWideChar": "Converts text in a selected code page to UTF-16.",
}
_CRT = {
    "abort": "Terminates the process abnormally without normal exit cleanup or atexit handlers.",
    "exit": "Runs normal termination handlers, flushes streams and exits with the supplied status.",
    "atexit": "Registers a callback for normal process termination.",
    "malloc": "Allocates an uninitialized block of the requested byte size.",
    "calloc": "Allocates an array and clears its storage to zero.",
    "realloc": "Changes the size of an allocation, moving it if necessary.",
    "free": "Releases a block allocated by the C runtime.",
    "memcpy": "Copies a byte count between non-overlapping memory regions.",
    "memmove": "Copies bytes between memory regions that may overlap.",
    "memset": "Fills a memory region with a repeated byte.",
    "memcmp": "Compares two byte sequences and returns their ordering.",
    "strlen": "Counts bytes before the terminating NUL.",
    "wcslen": "Counts wide characters before the terminator.",
    "strcmp": "Compares two null-terminated strings. Zero means equal.",
    "strncmp": "Compares up to the specified number of characters.",
    "_stricmp": "Compares strings without regard to case. Zero means equal.",
    "strcpy": "Copies a string including its terminator into the destination.",
    "strncpy": "Copies up to a character limit. A full destination may lack a terminator.",
    "strcat": "Appends a string to a null-terminated destination.",
    "strchr": "Finds the first occurrence of a character in a string.",
    "strrchr": "Finds the last occurrence of a character in a string.",
    "strstr": "Finds the first occurrence of a substring.",
    "_makepath": "Combines drive, directory, filename and extension into a path.",
    "_splitpath": "Separates a path into drive, directory, filename and extension.",
    "getenv": "Looks up the value of an environment variable.",
    "_strnicmp": "Compares up to a character limit without regard to case.",
    "_vsnprintf": "Formats a variable argument list into a bounded buffer. Truncation can leave it unterminated.",
    "vsprintf": "Formats a variable argument list into a buffer without a size limit.",
    "sprintf": "Writes formatted text to a buffer without a size limit.",
    "snprintf": "Formats text within a specified buffer capacity.",
    "vsnprintf": "Formats a variable argument list within a specified buffer capacity.",
    "swprintf": "Writes formatted wide characters to the supplied buffer.",
    "printf": "Writes formatted text to standard output.",
    "fprintf": "Writes formatted text to a stream.",
    "sscanf": "Parses values from text according to a format string.",
    "fopen": "Opens a file stream in the requested mode.",
    "fclose": "Flushes and closes a file stream.",
    "fread": "Reads elements from a stream and returns the number read.",
    "fwrite": "Writes elements to a stream and returns the number written.",
    "atoi": "Converts the initial decimal part of a string to an integer.",
    "atof": "Converts the initial numeric part of a string to a floating-point value.",
    "rand": "Returns the next pseudorandom integer in the runtime sequence.",
    "srand": "Seeds the runtime pseudorandom sequence.",
    "sqrt": "Returns the square root.",
    "fabs": "Returns the absolute value of a floating-point number.",
    "pow": "Raises the first argument to the power of the second.",
    "fmod": "Returns the floating-point remainder after division.",
    "floor": "Rounds down to the nearest integer value.",
    "ceil": "Rounds up to the nearest integer value.",
    "sin": "Returns the sine of an angle in radians.",
    "cos": "Returns the cosine of an angle in radians.",
    "tan": "Returns the tangent of an angle in radians.",
    "acos": "Returns the inverse cosine in radians.",
    "asin": "Returns the inverse sine in radians.",
    "atan2": "Returns the signed angle in radians for the supplied y and x coordinates.",
}
_LINKS = {
    "PostQuitMessage": "windows/win32/api/winuser/nf-winuser-postquitmessage",
    "MessageBoxA": "windows/win32/api/winuser/nf-winuser-messageboxa",
    "OutputDebugStringA": "windows/win32/api/debugapi/nf-debugapi-outputdebugstringa",
    "abort": "cpp/c-runtime-library/reference/abort",
}


def external_preview(name: str, header: str, signature: str) -> dict | None:
    base = name[:-1] if name.endswith(("A", "W")) and name not in _WINDOWS else name
    if base in _WINDOWS:
        description = _WINDOWS[base]
        library = "Win32" + (" (User32.dll)" if header.lower() == "winuser.h" else "")
    else:
        description = _CRT.get(name)
        if name in {"sqrtf", "fabsf", "powf", "fmodf", "floorf", "ceilf", "sinf", "cosf", "tanf", "acosf", "asinf", "atan2f"}:
            description = _CRT[name[:-1]]
        if not description:
            return None
        library = "C runtime"
    info = dict(library=library, header=header, description=description, signature=signature)
    if name in _LINKS:
        info["url"] = "https://learn.microsoft.com/en-us/" + _LINKS[name]
    return info


def add_external_spans(payload: dict, calls: set[tuple], occupied: dict) -> None:
    if not calls:
        return
    lines = payload["content"].splitlines()
    info = {}
    spans = []
    for line, col, name, header, signature in sorted(calls):
        if (line, col) in occupied or not (1 <= line <= len(lines)):
            continue
        # Clang reports byte columns. Macro expansions often refer to a spelling
        # that never appears at that position, so verify the actual token first.
        text = lines[line - 1]
        prefix = text.encode("utf-8")[:col - 1].decode("utf-8", errors="ignore")
        token = re.match(r"\w+", text[len(prefix):])
        if not token or token[0] != name:
            continue
        preview = external_preview(name, header, signature)
        if not preview:
            continue
        info[name] = preview
        spans.append([line, len(prefix.encode("utf-16-le")) // 2 + 1, len(name), name])
    if spans:
        payload.update(externals=spans, externalInfo=info)
