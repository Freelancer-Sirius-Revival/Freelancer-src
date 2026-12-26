// Lines of the interface, collected and drawn together, and the drawing of texts.
//
// Retail: freelancer.exe, Win3D draw helpers.

#pragma once

class Vector;

// Two lists of lines: one for the wire controls, drawn with the perspective of the camera, and one
// for the HUD, drawn in 2D.
void Win3DImmedBatchCreateAll();
void Win3DImmedBatchDestroyAll();

// Empties the lists that were drawn.
void Win3DImmedBatchReset();

void Win3DImmedBatchFlushAll();

// Adds a line from a to b in color that fades to edgeColor at the distance width on both sides.
// Draws both lists first when this one is full.
void Win3DImmedDrawWireLine(const Vector* a, const Vector* b, unsigned long color,
                            unsigned long edgeColor, float width);
// The same for the HUD.
void Win3DImmedDrawLine(const Vector* a, const Vector* b, unsigned long color,
                        unsigned long edgeColor, float width);

// Draws the collected texts.
void UIOverlayPrepPipeline();

// Draws everything that was collected so far, so that the overlay comes on top.
void Win3DFlushBeforeOverlayDraw();
