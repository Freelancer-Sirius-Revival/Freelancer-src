# IME composition and text entry

`imeui.dll` supports Chinese, Japanese, Korean and other multilingual text entry in chat and menu fields. It uses Windows IMM32 and TSF to manage input method editor (IME) composition, readings and candidate lists. It also handles the caret, input buffer, colours, fonts and keyboard focus. This page documents its exported classes, their layouts and the behaviour that the decomp keeps or changes.

The implementation and original function addresses are in `src/Engine/IMEUI/`. The public header `src/include/IMEUI/IMEUI.h` exports whole classes through `IMEUI_API`, so the build needs no `.def` file.

The original exports 85 names: constructors, destructors, assignment operators, vftables and class methods. The decomp matches them by class, method and number of arguments, without VC6 decoration or ordinals.

## Input controls and rendering

- `CCaret` is the blinking caret. Field `+4` is a DWORD `BlinkTimestamp` and not an HWND. The constructor ignores the input HWND. `UpdateCaret` checks composition, visibility, blinking and timer wraparound. It toggles the caret only after the elapsed time exceeds the blink interval.
- `CInputBox` holds the text buffer, DBCS and UTF-16 input, navigation (`MoveCaret*`, `AddChar`, `DeleteChar`), the character filter, the caption and the margins.
- `IMEInputBox : CInputBox` positions the composition, reading and candidate windows. It holds the font (`LOGFONT` and `HFONT`), the IME state and the toolbar.
- `IMEFocus` is a singleton. It holds the list of registered fields, the message dispatcher (`WndProc`, `OnChar`, `OnKeyDown`, `OnLButtonDown`, `OnKillFocus`), the colours (`_IMEUI_APPEARANCE`) and `Draw`.
- `CImeUiFont_Base` and `CImeUiFont` are the GDI font and string metrics. The base class has five slots (`SetHeight`, `SetColor`, `SetPosition`, `GetTextExtent`, `Draw`) and no virtual destructor. The separate `CSymbolFont` adds a sixth slot, `SetSymbol`. Its empty height, position and draw functions and its zero metrics are the behaviour of the original.
- The internal engine (`IMEUICore.cpp`) handles IMM32 (`ImmGetCandidateList`, `ImmGetCompositionString`, `ImmNotifyIME`, `GetReadingString`), the reading of legacy Chinese IMEs, composition, candidates, TSF, and hiding and restoring the language bar (`ITfLangBarMgr`). The status bar and the `g_DrawFan` geometry are in `IMEUIToolbar.cpp`.

The virtual method tables of `IMEFocus`, `CInputBox` and `IMEInputBox` have 12, 11 and 14 slots. The abstract draw and caret slots stay pure virtual. All public classes and the appearance structure are declared once in `src/include/IMEUI/IMEUI.h`, which the sources include directly.

### Input method indicator

The circle beside a focused text field displays the active input method. The original draws a grey circle even when the IME is off. In the decomp, [IMEUI_RenderToolbar](../../src/Engine/IMEUI/IMEUIToolbar.cpp) resets the animation and skips the indicator when the state is `IME_STATE_OFF`.

## Field layout, copying and focus events

- `_IMEUI_APPEARANCE` occupies `0x3c` bytes: three symbol colours, byte height, alpha and position, a font pointer, candidate colours (`+0x1c` is `CandidateColor`), five composition-attribute background colours, a byte alpha and the composition text colour (`+0x38`). String resources 1..16 and the numeric parsing keep the record widths. The resource ring is four buffers of `0x800` bytes each. The `LoadStringW` limit of 2,048 characters is kept as in the original.
- The `IMEFocus` constructor stores only the low byte of the HWND in field `+4`. The copy constructor copies that byte, and assignment leaves the previous one. List nodes are copied separately, and pointers to fields are kept. Exception handling in the constructor and destructor uses an RAII list guard. The destructor allows an outgoing exception (`noexcept(false)`), as the original does.
- `IMEFocus::Draw` calls the virtual `Draw(Context)` of every registered field between the IME render passes. `WndProc` calls the core only when the list is not empty, then dispatches size, activate and focus. `WM_ACTIVATE` uses `IMEUI_SetActive`.
- Resource initialisation starts with `LoadLibraryW` and falls back to `LoadLibraryA` on failure. The decomp has no Windows 9x and MSLU loader. The W and A branches of IMM32 and the legacy IME reading variants are kept. Exception handling, deleting-destructor thunks, PE imports and exports and DLL loading are those of the current compiler and Windows.

## Retained behaviour and test coverage

`CInputBox` makes shallow copies of the buffers and font pointer, as the original does. The decomp also retains the fixed array limits and the original call to `DeleteObject` on a device context.

The code is not tested with an installed input method editor for Chinese, Japanese or Korean.
