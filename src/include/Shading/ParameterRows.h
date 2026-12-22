// Functions that make the rows of a material's parameter table: const ShadingPropertyRecord
// NEBULA_PARAMETERS[] = { TextureNameParameter("Dt_name", "Texture Name"),
// WrapModeParameter("Dt_flags", "Texture Wrap Mode"), }; name is the name in the material file,
// description the text for an editor. The order of the rows is that of the class's parameter ids
// (IMaterial::GetParameterAddress).

#pragma once

#include "Shading/Shading.h"

#include <cfloat>

// The smallest value of each component is 0.
inline ShadingPropertyRecord ColorParameter(const char* name, const char* description, float value,
                                            float maximum = 1.0f, unsigned long flags = 0)
{
    ShadingPropertyRecord row = {flags, name, description, ""};
    row.Current = {MATERIAL_PARAM_VECTOR3, {value, value, value}};
    row.Minimum = {MATERIAL_PARAM_VECTOR3, {0.0f, 0.0f, 0.0f}};
    row.Maximum = {MATERIAL_PARAM_VECTOR3, {maximum, maximum, maximum}};
    return row;
}

inline ShadingPropertyRecord ColorAlphaParameter(const char* name, const char* description)
{
    ShadingPropertyRecord row = {0, name, description, ""};
    row.Current = {MATERIAL_PARAM_VECTOR4, {1.0f, 1.0f, 1.0f, 1.0f}};
    row.Minimum = {MATERIAL_PARAM_VECTOR4, {0.0f, 0.0f, 0.0f, 0.0f}};
    row.Maximum = {MATERIAL_PARAM_VECTOR4, {1.0f, 1.0f, 1.0f, 1.0f}};
    return row;
}

inline ShadingPropertyRecord FloatParameter(const char* name, const char* description, float value,
                                            float minimum = -FLT_MAX, float maximum = FLT_MAX)
{
    ShadingPropertyRecord row = {0, name, description, ""};
    row.Current = {MATERIAL_PARAM_FLOAT, {value}};
    row.Minimum = {MATERIAL_PARAM_FLOAT, {minimum}};
    row.Maximum = {MATERIAL_PARAM_FLOAT, {maximum}};
    return row;
}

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

// Each such row gives the material one texture block. "(None)" means no texture.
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

// The wrap mode and the two address modes are fields of the texture's flags word. An address mode
// of 0 repeats the texture.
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

template <unsigned long count>
unsigned long ReturnParameterTable(const ShadingPropertyRecord (&table)[count],
                                   const ShadingPropertyRecord** outBase)
{
    if (outBase != nullptr)
        *outBase = table;
    return count;
}
