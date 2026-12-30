"""Import the baked crowd motion and build M_CrowdFan (step 4 of Tools/blender_crowd_motion.py).

  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_crowd_motion.py -unattended
Delete M_CrowdFan.uasset and M_FanSeat.uasset in Content/Gameplay/Crowd first; this script makes them again.
Makes /Game/Gameplay/Crowd/{T_CrowdBones, M_CrowdFan, M_FanSeat}. The people and the seat come from Tools/ue_crowd_people.py.
What the meshes carry is written at the top of Tools/blender_crowd_people.py.

Per-instance data, written by ASoccerCrowdSection:
  0 seed (also the offset of his clock, s)  1 when his clip starts  2 the clip before it  3 his clip  4 team 0..3  5 look 0..15  6 when the clip before started
  A clip number + 32 means he got there from the other posture, so he stands up or sits down first.
Custom primitive data 0..2: where the crowd sees the ball (world), 3: from how far off a fan is posed roughly (cm).
"""
import json
import os
import re
import traceback

import unreal

EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
DIR = "/Game/Gameplay/Crowd"
DUDE = "/Game/Crowd/Dude"
WORK = os.path.join(unreal.Paths.project_saved_dir(), "CrowdWork", "out")


def log(msg):
    unreal.log("CROWDMOTION " + str(msg))


def import_texture(name):
    task = unreal.AssetImportTask()
    for key, value in (("filename", os.path.abspath(os.path.join(WORK, name + ".exr"))), ("destination_path", DIR), ("destination_name", name),
                       ("replace_existing", True), ("automated", True), ("save", False)):
        task.set_editor_property(key, value)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    tex = unreal.load_asset(DIR + "/" + name)
    if tex is None:
        raise RuntimeError(name + " did not import")
    for key, value in (("compression_settings", unreal.TextureCompressionSettings.TC_HDR_F32), ("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS),
                       ("filter", unreal.TextureFilter.TF_NEAREST), ("srgb", False), ("never_stream", True),
                       ("lod_group", unreal.TextureGroup.TEXTUREGROUP_16_BIT_DATA), ("max_texture_size", 0),
                       ("power_of_two_mode", unreal.TexturePowerOfTwoSetting.NONE)):
        tex.set_editor_property(key, value)
    EAL.save_loaded_asset(tex, False)
    log("%s %dx%d" % (name, tex.blueprint_get_size_x(), tex.blueprint_get_size_y()))
    return tex


MOTION_HLSL = """
static const int First[COUNT] = { FIRST };
static const int Frames[COUNT] = { FRAMES };
static const int Stands[COUNT] = { STANDS };
static const float Follows[COUNT] = { FOLLOWS };
static const float4 Joints[BONES] = { JOINTS };   // where a joint is at rest (cm), and its parent
const float3 NeckJoint = float3(NECK_JOINT), HeadJoint = float3(HEAD_JOINT);

struct FFan
{
    int Row0[4]; int Row1[4]; float Mix[4]; float Weight[4]; int Num; float Follow; bool bFar;

    float3 Turn(float4 Q, float3 V) { float3 C = 2.0 * cross(Q.xyz, V); return V + Q.w * C + cross(Q.xyz, C); }
    float4 Mul(float4 A, float4 C) { return float4(A.w * C.xyz + C.w * A.xyz + cross(A.xyz, C.xyz), A.w * C.w - dot(A.xyz, C.xyz)); }

    void Add(int FirstRow, int Count, float Frame, bool bLoop, float W)
    {
        if (W <= 0.001 || Num >= 4) { return; }
        float F = bLoop ? fmod(Frame, (float)Count) : clamp(Frame, 0.0, Count - 1.0);
        int A = min((int)F, Count - 1);
        Row0[Num] = FirstRow + A;
        Row1[Num] = FirstRow + (bLoop ? (A + 1) % Count : min(A + 1, Count - 1));
        Mix[Num] = bFar ? 0.0 : F - A;
        Weight[Num] = W;
        Num++;
    }

    // The turn of one bone, mixed over the clips he is in.
    float4 BoneTurn(Texture2D Tex, int B)
    {
        float4 Q = 0;
        UNROLL
        for (int S = 0; S < 4; S++)
        {
            BRANCH
            if (S < Num)
            {
                float4 P = Tex.Load(int3(B * 2, Row0[S], 0));
                BRANCH
                if (Mix[S] > 0.0)
                {
                    float4 Q1 = Tex.Load(int3(B * 2, Row1[S], 0));
                    P = lerp(P, dot(P, Q1) < 0 ? -Q1 : Q1, Mix[S]);
                }
                Q += (S > 0 && dot(Q, P) < 0 ? -P : P) * Weight[S];
            }
        }
        return normalize(Q);
    }

    float3 BonePlace(Texture2D Tex, int B, int S)
    {
        float3 T = Tex.Load(int3(B * 2 + 1, Row0[S], 0)).xyz;
        BRANCH
        if (Mix[S] > 0.0) { T = lerp(T, Tex.Load(int3(B * 2 + 1, Row1[S], 0)).xyz, Mix[S]); }
        return T;
    }

    // Turn and place. Between two clips the back and arms are put together again joint by joint: a place halfway between an arm
    // that hangs and an arm in the air is not on the shoulder. The legs keep the plain mix, which holds the feet still.
    void Bone(Texture2D Tex, int B, out float4 Q, out float3 T)
    {
        Q = BoneTurn(Tex, B);
        T = 0;
        int From = B < FIRST_LEG ? 0 : B;
        UNROLL
        for (int S = 0; S < 4; S++)
        {
            BRANCH
            if (S < Num) { T += BonePlace(Tex, From, S) * Weight[S]; }
        }
        BRANCH
        if (Num > 1 && From != B)
        {
            float4 Joint = Joints[B];
            float3 At = -Turn(Q, Joint.xyz);
            LOOP
            for (int Step = 0; Step < 8 && Joint.w >= 0; Step++)
            {
                int Parent = (int)round(Joint.w);
                float4 Next = Joints[Parent];
                At += Turn(BoneTurn(Tex, Parent), Joint.xyz - Next.xyz);
                Joint = Next;
            }
            T += At + Turn(BoneTurn(Tex, 0), Joint.xyz);
        }
        else if (From != B) { T = BonePlace(Tex, B, 0); }
    }

    // Turn a bone about a point.
    void About(float4 R, float3 Pivot, inout float4 Q, inout float3 T) { Q = Mul(R, Q); T = Turn(R, T - Pivot) + Pivot; }
};

FFan Fan;
Fan.Num = 0;
Fan.Follow = 0;
Fan.bFar = Away > Far;      // set by ASoccerCrowdManager::Tick, he is then about 100 pixels tall: whole frames, and every point on its strongest bone
for (int I = 0; I < 4; I++) { Fan.Row0[I] = 0; Fan.Row1[I] = 0; Fan.Mix[I] = 0; Fan.Weight[I] = 0; }

float Own = frac(Seed * 7.31);                      // 0..1, different for every fan
float Clock = (Now + Seed) * (0.90 + 0.20 * Own);   // no two keep the same time
float Changed = smoothstep(0.0, 1.0, saturate((Now - Start) / 0.35));
for (int K = 0; K < 2; K++)
{
    float W = K == 0 ? 1.0 - Changed : Changed;
    if (W <= 0.001) { continue; }
    int Code = (int)round(K == 0 ? Prev : Cur);
    int Clip = clamp(Code % 32, 0, LAST_LOOP);
    float Since = Now - (K == 0 ? PrevStart : Start);
    int Move = Stands[Clip] ? RISE : SINK;
    float Length = Frames[Move] / FPS;
    float Settled = 1.0;
    if (Code >= 32 && Since < Length)
    {
        Settled = smoothstep(0.0, 1.0, saturate((Since - Length + 0.35) / 0.35));
        Fan.Add(First[Move], Frames[Move], max(Since, 0.0) * FPS, false, W * (1.0 - Settled));
        Fan.Follow += Follows[Move] * W * (1.0 - Settled);
    }
    Fan.Add(First[Clip], Frames[Clip], Clock * FPS, true, W * Settled);
    Fan.Follow += Follows[Clip] * W * Settled;
}

// Unreal turns V over when it brings an FBX in
int2 Pair = (int2)round(float2(BonesUV.x, 1.0 - BonesUV.y));
int4 Bones4 = int4(Pair.x % 32, Pair.x / 32, Pair.y % 32, Pair.y / 32);
float4 Weights = float4(WeightsUV.x, 1.0 - WeightsUV.y, RestUV.x, 0);
Weights.w = saturate(1.0 - dot(Weights.xyz, 1.0));
if (Fan.bFar) { Weights = float4(1, 0, 0, 0); } // the bones are sorted

// The head follows the ball, each man in his own way: how far he turns, how closely he watches, where he drifts to.
float Attention = saturate(0.72 + 0.45 * sin(Now * (0.17 + 0.13 * Own) + Own * 41.0)) * (0.65 + 0.35 * frac(Own * 13.7));
float Yaw = clamp(atan2(Ball.x, Ball.y), -1.25, 1.25) + 0.16 * sin(Now * 0.41 + Own * 57.0);
float Pitch = clamp(atan2(Ball.z - 125.0, max(length(Ball.xy), 1.0)), -0.45, 0.2);
Yaw *= Fan.Follow * Attention;
Pitch *= Fan.Follow * Attention * 0.7;

float3 OutPos = 0;
float4 Whole = 0; // the mixed turn: normals turned one by one cancel out in the armpit of a raised arm
LOOP
for (int J = 0; J < (Fan.bFar ? 1 : 4); J++)
{
    if (Weights[J] <= 0.002) { continue; }
    float4 Q; float3 T;
    Fan.Bone(Tex, Bones4[J], Q, T);
    BRANCH
    if (Bones4[J] == NECK || Bones4[J] == HEAD)
    {
        float4 NeckQ; float3 NeckT;
        Fan.Bone(Tex, NECK, NeckQ, NeckT);
        float4 Yn, Yh, Px;
        sincos(-Yaw * 0.40 * 0.5, Yn.z, Yn.w); Yn.xy = 0;
        sincos(-Yaw * 0.60 * 0.5, Yh.z, Yh.w); Yh.xy = 0;
        sincos(Pitch * 0.5, Px.x, Px.w); Px.yz = 0;
        if (Bones4[J] == HEAD)
        {
            Fan.About(Fan.Mul(Yh, Px), Fan.Turn(Q, HeadJoint) + T, Q, T);
        }
        Fan.About(Yn, Fan.Turn(NeckQ, NeckJoint) + NeckT, Q, T);
    }
    OutPos += (Fan.Turn(Q, Pos) + T) * Weights[J];
    Whole += (dot(Whole, Q) < 0 ? -Q : Q) * Weights[J];
}
BodyNormal = Fan.Turn(normalize(Whole), Normal);
return OutPos - Pos;
"""

COLOUR_HLSL = """
// what he is made of, the numbers of Tools/crowd_people.py
const int SKIN = 0, CLOTH = 1, LEGS = 2, SHOE = 3, LEATHER = 4, LOCKS = 5, WHITE = 6, IRIS = 7, PUPIL = 8, CAP = 9, SCARF = 10, LIPS = 11;
// teams: 0 Cat red, 1 Cat white, 2 Duck green, 3 Duck brown
const float3 Main[4]  = { float3(0.50, 0.015, 0.02), float3(0.78, 0.77, 0.72), float3(0.015, 0.20, 0.05), float3(0.20, 0.085, 0.03) };
const float3 Other[4] = { float3(0.80, 0.78, 0.74), float3(0.50, 0.015, 0.02), float3(0.75, 0.62, 0.16), float3(0.76, 0.68, 0.50) };
const float3 Plain[8] = { float3(0.035, 0.045, 0.075), float3(0.030, 0.030, 0.032), float3(0.23, 0.23, 0.24), float3(0.62, 0.60, 0.55), float3(0.07, 0.12, 0.22), float3(0.17, 0.15, 0.10), float3(0.13, 0.03, 0.05), float3(0.30, 0.36, 0.42) };
const float3 Pants[6] = { float3(0.050, 0.085, 0.18), float3(0.028, 0.040, 0.075), float3(0.022, 0.022, 0.025), float3(0.27, 0.20, 0.12), float3(0.11, 0.17, 0.29), float3(0.12, 0.12, 0.125) };
const float3 Hair[6]  = { float3(0.012, 0.009, 0.008), float3(0.035, 0.018, 0.010), float3(0.085, 0.042, 0.019), float3(0.30, 0.19, 0.075), float3(0.20, 0.055, 0.018), float3(0.24, 0.235, 0.23) };
const float3 Tone[5]  = { float3(0.62, 0.36, 0.25), float3(0.54, 0.30, 0.19), float3(0.38, 0.19, 0.11), float3(0.20, 0.092, 0.050), float3(0.095, 0.042, 0.024) };
const float3 Eye[4]   = { float3(0.060, 0.026, 0.011), float3(0.11, 0.055, 0.02), float3(0.07, 0.16, 0.25), float3(0.09, 0.14, 0.06) };
int What = (int)round(Kind);
int T = clamp((int)round(Team), 0, 3);
int L = clamp((int)round(Look), 0, 15);
float A = frac(Seed * 3.77), B = frac(Seed * 11.13), D = frac(Seed * 23.71), E = frac(Seed * 47.9);
int S = min((int)(pow(A, 1.5) * 5.0), 4);
float Luma = dot(Base.rgb, float3(0.3, 0.59, 0.11));
float2 On = float2((UV.x - 0.5) * 200.0, (1.0 - UV.y) * 200.0);    // cm on the shirt: across, and up from his feet
float Pixel = max(fwidth(On.x), fwidth(On.y));                       // cm
float Fine = saturate(1.0 - Pixel * 0.5);                            // no pattern thinner than a pixel
float3 C = 0.5;
float Rough = 0.85;
if (What == SKIN || What == LIPS)
{
    // the picture has red cheeks and lashes: keep them, on the man's own tone
    C = Tone[S] * lerp(1.0, Base.rgb / float3(0.70, 0.27, 0.13), 0.55);
    if (What == LIPS) { C *= float3(0.86, 0.58, 0.58); }
    Rough = 0.52;
}
else if (What == CLOTH)
{
    bool bShirt = D < 0.68;                                        // two of three wear their colours
    float3 M = bShirt ? Main[T] : Plain[(int)(frac(D * 57.0) * 7.99)];
    float3 O = bShirt ? Other[T] : M * 0.55 + 0.02;
    float Side = abs(On.x);
    float Second = 0.0;
    if (bShirt)
    {
        if (B < 0.22)      { Second = lerp(0.5, step(0.5, frac(On.x / 9.0 + 0.25)), saturate(2.0 - Pixel / 2.0)) * step(Side, 21.0); }                     // stripes
        else if (B < 0.42) { Second = lerp(0.5, step(0.5, frac(On.y / 13.0)), saturate(2.0 - Pixel / 3.0)) * step(Side, 21.0) * step(On.y, 123.5); }                          // hoops
        else if (B < 0.62) { Second = step(20.5, Side); }                                                         // sleeves
        else if (B < 0.74) { Second = step(abs(On.y - 121.0), 5.5) * step(Side, 21.0); }                          // a band over the chest
        if (Side > 36.5 && Side < 41.0) { Second = 1.0 - Second; }                                                // the hem of the sleeve
        float2 Crest = On - float2(5.5, 120.5);                                                                    // a shield
        if (abs(Crest.x) < 2.3 * saturate((Crest.y + 2.8) / 2.4) && Crest.y < 1.9 && Front > 0.35) { Second = 1.0 - Second; }
    }
    else if (B < 0.35) { Second = lerp(0.28, step(0.72, frac(On.y / 6.5)), Fine); }                                                 // a striped jumper
    C = lerp(M, O, Second) * (0.80 + 0.35 * A);
    C *= 1.0 + 0.10 * Fine * sin(On.x * 7.0) * sin(On.y * 7.0);                                                   // knit
    Rough = 0.90;
}
else if (What == LEGS)    { C = Pants[(int)(E * 5.99)] * clamp(Luma * 26.0, 0.55, 1.9); Rough = 0.88; }
else if (What == SHOE)    { float3 K = B < 0.55 ? float3(0.75, 0.74, 0.71) : B < 0.8 ? float3(0.05, 0.05, 0.055) : float3(0.28, 0.05, 0.05); C = K * clamp(Luma * 1.5, 0.35, 1.1); Rough = 0.6; }
else if (What == LEATHER) { C = float3(0.03, 0.018, 0.012); Rough = 0.5; }
else if (What == LOCKS)   {
    C = Hair[S >= 3 ? 0 : min(L * 6 / 16, 5)] * (0.8 + 0.5 * B);
    Rough = 0.58;
    float Round = frac(UV.x), Along = 1.0 - UV.y, Way = Round * 6.2832;
    float Near = saturate(1.5 - fwidth(Round) * 90.0);
    float Wave = sin(Way * 31.0 + 2.2 * sin(Along * 5.0 + Way * 3.0)) * 0.5 + sin(Way * 67.0 + 1.7 * sin(Along * 8.0 + Way * 5.0)) * 0.32 + sin(Way * 139.0 + Along * 6.0) * 0.18;
    if (UV.x < 1.5) { C *= clamp(Luma * 16.0, 0.55, 1.7); }
    else if (UV.x < 5.0)
    {
        C *= 1.0 + 0.55 * Wave * Near;
        float3 Bare = Tone[S] * 0.92;
        float Rim = Along + 0.045 * Wave * Near;
        if (UV.x < 3.0)      { C = lerp(C, Bare, 0.85 * smoothstep(0.86, 0.985, Rim)); }                          // short at the hairline
        else                 { C = lerp(C, Bare, 0.9 * (1.0 - smoothstep(0.03, 0.22, Rim) * (1.0 - smoothstep(0.80, 0.98, Rim)))); }
        if (UV.x >= 4.0)     { C = lerp(C, Bare, 0.52); }                                                          // a few days old
    }
}
else if (What == WHITE)   { C = float3(0.62, 0.59, 0.56); Rough = 0.18; }
else if (What == IRIS)    { C = Eye[S >= 2 ? 0 : (int)(E * 3.99)]; Rough = 0.12; }
else if (What == PUPIL)   { C = 0.004; Rough = 0.1; }
else if (What == CAP)     { C = D < 0.75 ? Main[T] : Plain[(int)(B * 2.99)]; }
else if (What == SCARF)   { C = lerp(Main[T], Other[T], step(0.5, frac(UV.x * 9.0))); Rough = 0.95; }
Surface = float3(Rough, 0, 0);
return C * lerp(0.28, 1.0, pow(saturate(Open), 1.2));
"""

SEAT_HLSL = """
const float3 Shell[2] = { float3(0.40, 0.018, 0.022), float3(0.018, 0.16, 0.05) };
return (round(Kind) == 1.0 ? Shell[clamp((int)round(Team), 0, 1)] * (0.86 + 0.28 * frac(Seed * 5.3)) : float3(0.045, 0.047, 0.05)) * lerp(0.35, 1.0, saturate(Open));
"""


def custom(mat, code, inputs, x, y, extra=()):
    node = MEL.create_material_expression(mat, unreal.MaterialExpressionCustom, x, y)
    node.set_editor_property("code", code)
    node.set_editor_property("description", "CrowdFan")
    node.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    pins = []
    for name, _source, _pin in inputs:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", name)
        pins.append(pin)
    node.set_editor_property("inputs", pins)
    outs = []
    for name in extra:
        out = unreal.CustomOutput()
        out.set_editor_property("output_name", name)
        out.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
        outs.append(out)
    if outs:
        node.set_editor_property("additional_outputs", outs)
    for name, source, pin in inputs:
        if not MEL.connect_material_expressions(source, pin, node, name):
            raise RuntimeError("could not connect " + name)
    return node


def fresh_material(name):
    path = DIR + "/" + name
    if EAL.does_asset_exist(path):  # ASoccerCrowdManager holds it from startup, and a held material cannot be emptied
        raise RuntimeError("delete Content/Gameplay/Crowd/%s.uasset before starting Unreal, then run this again" % name)
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, DIR, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    return mat


def build_seat_material():
    mat = fresh_material("M_FanSeat")
    new = lambda cls, y: MEL.create_material_expression(mat, cls, -900, y)
    data = [new(unreal.MaterialExpressionPerInstanceCustomData, 100 * i) for i in range(2)]
    data[1].set_editor_property("data_index", 1)
    rest = new(unreal.MaterialExpressionTextureCoordinate, 200)
    rest.set_editor_property("coordinate_index", 3)
    kind = kind_of(mat, rest, -700, 200)
    tint = custom(mat, SEAT_HLSL, [("Team", data[0], ""), ("Seed", data[1], ""), ("Kind", kind, ""), ("Open", new(unreal.MaterialExpressionVertexColor, 300), "R")], -400, 0)
    MEL.connect_material_property(tint, "", unreal.MaterialProperty.MP_BASE_COLOR)
    rough = new(unreal.MaterialExpressionConstant, 400)
    rough.set_editor_property("r", 0.42)
    MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.recompile_material(mat)
    EAL.save_loaded_asset(mat, False)


def kind_of(mat, rest, x, y):
    """The V of UV3, turned back over."""
    v = MEL.create_material_expression(mat, unreal.MaterialExpressionComponentMask, x, y)
    for key, value in (("r", False), ("g", True), ("b", False), ("a", False)):
        v.set_editor_property(key, value)
    MEL.connect_material_expressions(rest, "", v, "")
    kind = MEL.create_material_expression(mat, unreal.MaterialExpressionOneMinus, x + 120, y)
    MEL.connect_material_expressions(v, "", kind, "")
    return kind


def build_material(meta, bones):
    mat = fresh_material("M_CrowdFan")
    mat.set_editor_property("tangent_space_normal", False)
    mat.set_editor_property("max_world_position_offset_displacement", 250.0)    # FAN_SCREEN in ue_crowd_people.py counts on it

    def make(cls, x, y, **props):
        node = MEL.create_material_expression(mat, cls, x, y)
        for key, value in props.items():
            node.set_editor_property(key, value)
        return node

    def texture_object(tex, y):
        return make(unreal.MaterialExpressionTextureObject, -1900, y, texture=tex, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)

    clips = meta["clips"]
    names = [c["name"] for c in clips]
    header = open(os.path.join(unreal.Paths.project_dir(), "Source/SoccerGame/Camera/SoccerCrowdSection.h"), encoding="utf-8").read()
    code_names = [n.strip() for n in re.search(r"enum EClip : int32\s*\{(.*?)ClipCount", header, re.S).group(1).split(",") if n.strip()]
    moves = [c["frames"] for c in clips if c["kind"] == "move"]
    if code_names != [c["name"] for c in clips if c["kind"] != "move"] or "StandUpSeconds = %d.f" % moves[0] not in header or "SitDownSeconds = %d.f" % moves[1] not in header:
        raise RuntimeError("ASoccerCrowdSection does not know these clips")
    loops = [c for c in clips if c["kind"] != "move"]
    join = lambda values: ", ".join(str(v) for v in values)
    code = MOTION_HLSL
    joints = ", ".join("float4(%s)" % join(j) for j in meta["joints"])
    for key, value in (("FIRST_LEG", meta["first_leg"]), ("[BONES]", "[%d]" % len(meta["joints"])), ("JOINTS", joints), ("COUNT", len(clips)), ("FIRST", join(c["start"] for c in clips)), ("FRAMES", join(c["frames"] for c in clips)),
                       ("STANDS", join(int(c["kind"] == "stand") for c in clips)), ("FOLLOWS", join(float(c["look"]) for c in clips)),
                       ("NECK_JOINT", join(meta["neck_joint"])), ("HEAD_JOINT", join(meta["head_joint"])), ("LAST_LOOP", len(loops) - 1),
                       ("RISE", names.index("SitToStand")), ("SINK", names.index("StandToSit")), ("FPS", "%.1f" % meta["fps"]),
                       ("NECK", meta["neck"]), ("HEAD", meta["head"])):
        code = code.replace(key, str(value))

    data = [make(unreal.MaterialExpressionPerInstanceCustomData, -1900, 700 + 90 * i, data_index=i) for i in range(7)]
    ball = make(unreal.MaterialExpressionVectorParameter, -2300, 500, parameter_name="Ball", use_custom_primitive_data=True, primitive_data_index=0)
    space = unreal.MaterialPositionTransformSource
    ball_here = make(unreal.MaterialExpressionTransformPosition, -2050, 500, transform_source_type=space.TRANSFORMPOSSOURCE_WORLD, transform_type=space.TRANSFORMPOSSOURCE_INSTANCE)
    MEL.connect_material_expressions(ball, "", ball_here, "")
    origin = make(unreal.MaterialExpressionTransformPosition, -2050, 640, transform_source_type=space.TRANSFORMPOSSOURCE_INSTANCE, transform_type=space.TRANSFORMPOSSOURCE_WORLD)
    MEL.connect_material_expressions(make(unreal.MaterialExpressionConstant3Vector, -2300, 640), "", origin, "")
    away = make(unreal.MaterialExpressionDistance, -1900, 640)
    MEL.connect_material_expressions(origin, "", away, "A")
    MEL.connect_material_expressions(make(unreal.MaterialExpressionCameraPositionWS, -2050, 740), "", away, "B")
    carry = [make(unreal.MaterialExpressionTextureCoordinate, -1900, 60 * i, coordinate_index=i + 1) for i in range(3)]
    motion = custom(mat, code, [
        ("Tex", texture_object(bones, -200), ""), ("BonesUV", carry[0], ""), ("WeightsUV", carry[1], ""), ("RestUV", carry[2], ""),
        ("Pos", make(unreal.MaterialExpressionPreSkinnedPosition, -1900, 300), ""), ("Normal", make(unreal.MaterialExpressionPreSkinnedNormal, -1900, 400), ""),
        ("Now", make(unreal.MaterialExpressionTime, -1900, 600, ignore_pause=False), ""), ("Ball", ball_here, ""), ("Away", away, ""), ("Far", ball, "A"),
        ("Seed", data[0], ""), ("Start", data[1], ""), ("Prev", data[2], ""), ("Cur", data[3], ""), ("PrevStart", data[6], "")],
        -1300, 200, extra=("BodyNormal",))

    def to_world(y, source_pin):
        node = make(unreal.MaterialExpressionTransform, -950, y, transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL,
                    transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
        if not MEL.connect_material_expressions(motion, source_pin, node, ""):
            raise RuntimeError("no output " + source_pin)
        return node

    MEL.connect_material_property(to_world(200, "return"), "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    carried = make(unreal.MaterialExpressionVertexInterpolator, -700, 400)
    MEL.connect_material_expressions(to_world(400, "BodyNormal"), "", carried, "")
    unit = make(unreal.MaterialExpressionNormalize, -500, 400)
    MEL.connect_material_expressions(carried, "", unit, "")
    MEL.connect_material_property(unit, "", unreal.MaterialProperty.MP_NORMAL)

    colour = make(unreal.MaterialExpressionTextureSample, -1300, -500, texture=unreal.load_asset(DUDE + "/T_DudeFan_Color"))
    front = make(unreal.MaterialExpressionVertexInterpolator, -1300, -250)      # the crest is on the chest, not on the back
    ahead = make(unreal.MaterialExpressionComponentMask, -1500, -250, r=False, g=True, b=False, a=False)
    MEL.connect_material_expressions(make(unreal.MaterialExpressionPreSkinnedNormal, -1700, -250), "", ahead, "")
    MEL.connect_material_expressions(ahead, "", front, "")
    tint = custom(mat, COLOUR_HLSL, [("Base", colour, "RGB"), ("UV", make(unreal.MaterialExpressionTextureCoordinate, -1300, -150), ""), ("Kind", kind_of(mat, carry[2], -1300, -80), ""),
                                     ("Open", make(unreal.MaterialExpressionVertexColor, -1300, 0), "R"), ("Front", front, ""),
                                     ("Team", data[4], ""), ("Look", data[5], ""), ("Seed", data[0], "")], -700, -400, extra=("Surface",))
    MEL.connect_material_property(tint, "return", unreal.MaterialProperty.MP_BASE_COLOR)
    rough = make(unreal.MaterialExpressionComponentMask, -450, -300, r=True, g=False, b=False, a=False)
    MEL.connect_material_expressions(tint, "Surface", rough, "")
    MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.recompile_material(mat)
    EAL.save_loaded_asset(mat, False)
    stats = MEL.get_statistics(mat)
    log("material built: %s vertex, %s pixel instructions" % (stats.num_vertex_shader_instructions, stats.num_pixel_shader_instructions))


def main():
    if not EAL.does_directory_exist(DIR):
        EAL.make_directory(DIR)
    with open(os.path.join(WORK, "crowd_motion.json"), encoding="utf-8") as handle:
        meta = json.load(handle)
    bones = import_texture("T_CrowdBones")
    if bones.blueprint_get_size_y() != meta["rows"]:
        raise RuntimeError("the texture does not match crowd_motion.json")
    build_material(meta, bones)
    build_seat_material()
    log("done")


try:
    main()
except Exception:
    unreal.log_error("CROWDMOTION " + traceback.format_exc())
    raise
