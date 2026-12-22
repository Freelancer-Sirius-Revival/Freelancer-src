// The rows of a material's parameter table (ShadingPropertyRecord), one function per kind of
// parameter, for tables that are constant arrays:
//
//     const ShadingPropertyRecord NEBULA_PARAMETERS[] = {
//         TextureNameParameter("Dt_name", "Texture Name"),
//         WrapModeParameter("Dt_flags", "Texture Wrap Mode"),
//     };
//
// Name is the parameter's name in the material file, description the text of the editor. A table
// lists its rows in the order of the class's parameter ids (IMaterial::GetParameterAddress).
// The rows own nothing: the default of a text parameter points to a text that is never released.

#pragma once

#include "Shading/Shading.h"

#include <cfloat>

// A colour of three floats: the default and the upper bound of each component; the lower bound
// is 0.
inline ShadingPropertyRecord ColorParameter(const char* name, const char* description, float value,
                                            float maximum = 1.0f, unsigned long flags = 0)
{
    ShadingPropertyRecord row = {flags, name, description, ""};
    row.Current = {MATERIAL_PARAM_VECTOR3, {value, value, value}};
    row.Minimum = {MATERIAL_PARAM_VECTOR3, {0.0f, 0.0f, 0.0f}};
    row.Maximum = {MATERIAL_PARAM_VECTOR3, {maximum, maximum, maximum}};
    return row;
}

// A colour with alpha: white by default, each component from 0 to 1.
inline ShadingPropertyRecord ColorAlphaParameter(const char* name, const char* description)
{
    ShadingPropertyRecord row = {0, name, description, ""};
    row.Current = {MATERIAL_PARAM_VECTOR4, {1.0f, 1.0f, 1.0f, 1.0f}};
    row.Minimum = {MATERIAL_PARAM_VECTOR4, {0.0f, 0.0f, 0.0f, 0.0f}};
    row.Maximum = {MATERIAL_PARAM_VECTOR4, {1.0f, 1.0f, 1.0f, 1.0f}};
    return row;
}

// One float; every finite value is within the default bounds.
inline ShadingPropertyRecord FloatParameter(const char* name, const char* description, float value,
                                            float minimum = -FLT_MAX, float maximum = FLT_MAX)
{
    ShadingPropertyRecord row = {0, name, description, ""};
    row.Current = {MATERIAL_PARAM_FLOAT, {value}};
    row.Minimum = {MATERIAL_PARAM_FLOAT, {minimum}};
    row.Maximum = {MATERIAL_PARAM_FLOAT, {maximum}};
    return row;
}

// A parameter of the integer or mode types.
inline ShadingPropertyRecord IntegerParameter(unsigned long type, unsigned long flags, const char* name,
                                              const char* description, unsigned long value,
                                              unsigned long maximum = 0)
{
    ShadingPropertyRecord row = {flags, name, description, ""};
    row.Current.Type = type;
    row.Current.Integer = value;
    row.Minimum.Type = type;
    row.Maximum.Type = type;
    row.Maximum.Integer = maximum;
    return row;
}

// The name of a texture; each such row gives the material one texture block. The default means
// no texture.
inline ShadingPropertyRecord TextureNameParameter(const char* name, const char* description,
                                                  const char* texture = "(None)")
{
    ShadingPropertyRecord row = {0, name, description, ""};
    row.Current.Type = MATERIAL_PARAM_TEXTURE_NAME;
    row.Current.Text = const_cast<char*>(texture);
    row.Minimum.Type = MATERIAL_PARAM_TEXTURE_NAME;
    row.Maximum.Type = MATERIAL_PARAM_TEXTURE_NAME;
    return row;
}

// The three fields of a texture's flags word: the coordinate set, and what happens outside the
// texture in U and V (0 repeats it).
inline ShadingPropertyRecord WrapModeParameter(const char* name, const char* description,
                                               unsigned long mode = TEXTURE_WRAP_FIRST_COORD_SET)
{
    return IntegerParameter(MATERIAL_PARAM_WRAP_MODE, 0, name, description, mode);
}

inline ShadingPropertyRecord AddressUParameter(const char* name, const char* description,
                                               unsigned long mode = 0)
{
    return IntegerParameter(MATERIAL_PARAM_ADDRESS_MODE, MATERIAL_PARAM_FLAG_ADDRESS_U, name,
                            description, mode);
}

inline ShadingPropertyRecord AddressVParameter(const char* name, const char* description,
                                               unsigned long mode = 0)
{
    return IntegerParameter(MATERIAL_PARAM_ADDRESS_MODE, MATERIAL_PARAM_FLAG_ADDRESS_V, name,
                            description, mode);
}

// The answer of IMaterial::GetParameterTable: the row count, and the table when asked for.
template <unsigned long count>
unsigned long ReturnParameterTable(const ShadingPropertyRecord (&table)[count],
                                   const ShadingPropertyRecord** outBase)
{
    if (outBase != nullptr)
        *outBase = table;
    return count;
}
