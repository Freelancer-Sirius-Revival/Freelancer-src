// The pixel shader of the window gamma pass (WindowGamma.cpp): each colour channel of the picture
// is looked up in its own channel of the 256 x 1 ramp texture.
//
// WindowGammaShader.h holds the compiled code. After a change, compile it again from this
// folder with the Windows SDK's fxc:
//   fxc /nologo /T ps_2_0 /E main /Vn WINDOW_GAMMA_PIXEL_SHADER /Fh WindowGammaShader.h WindowGamma.hlsl

sampler2D s_Picture : register(s0);
sampler2D s_Ramp : register(s1);

// A channel value of 0..1 to the centre of its ramp texel.
float RampCoordinate(float value)
{
    return value * (255.0 / 256.0) + (0.5 / 256.0);
}

float4 main(float2 position : TEXCOORD0) : COLOR0
{
    float4 colour = tex2D(s_Picture, position);
    float red = tex2D(s_Ramp, float2(RampCoordinate(colour.r), 0.5)).r;
    float green = tex2D(s_Ramp, float2(RampCoordinate(colour.g), 0.5)).g;
    float blue = tex2D(s_Ramp, float2(RampCoordinate(colour.b), 0.5)).b;
    return float4(red, green, blue, colour.a);
}
