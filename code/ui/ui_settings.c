/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.

This file is part of Quake III Arena source code.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake III Arena source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Quake III Arena source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/
#include "ui_web.h"

#define ST_MAX_INPUT 200
#define ST_INPUT_LINES 24
#define ST_DOUBLE_CLICK 500
#define ST_MAX_AUDIO_DEVICES 32
#define ST_AUDIO_DEVICE_LEN 128
#define ST_MAX_REFRESH_RATES 64

#define ST_TEAM_GAP 12.0f
#define ST_TEAM_MODEL_W 360.0f

#include "ui_settings.h"
#include "ui_settings_table.h"

#include "../qcommon/crosshair.h"

#define ST_NUM_CVARS ((int)ARRAY_LEN(stCvars))

int UI_SettingsCount(void) {
    return ST_NUM_CVARS;
}

const stCvar_t* UI_SettingsAt(int i) {
    return i >= 0 && i < ST_NUM_CVARS ? &stCvars[i] : NULL;
}

const stCvar_t* UI_SettingsCvar(const char* cvar) {
    int i;

    for (i = 0; i < ST_NUM_CVARS; i++) {
        if (stCvars[i].cvar && !Q_stricmp(stCvars[i].cvar, cvar)) {
            return &stCvars[i];
        }
    }
    return NULL;
}

typedef enum {
    ST_HIT_NONE,
    ST_HIT_TAB,
    ST_HIT_GROUP,
    ST_HIT_SELECT,
    ST_HIT_MENU,
    ST_HIT_OPTION,
    ST_HIT_RANGE,
    ST_HIT_INPUT,
    ST_HIT_PALETTE,
    ST_HIT_RGB,
    ST_HIT_BOOL,
    ST_HIT_BIND,
    ST_HIT_PREV,
    ST_HIT_NEXT,
    ST_HIT_ROW,
    ST_HIT_TRACK,
    ST_HIT_THUMB,
    ST_HIT_ACTION,
    ST_HIT_DONE,
    ST_HIT_RGBSLIDER,
    ST_HIT_RGBPANEL,
    ST_HIT_MODEL,
    ST_HIT_MODELITEM,
    ST_HIT_MODELPANE,
    ST_HIT_SKINITEM,
    ST_HIT_MODELOK,
    ST_HIT_MODELCANCEL,
    ST_HIT_MODELCLEAR,
    ST_HIT_PREVIEW,
    ST_HIT_RESET,
    ST_HIT_BLOCK,
    ST_HIT_RGBOK,
    ST_HIT_RGBCANCEL,
    ST_HIT_CODECOPY,
    ST_HIT_CODEPASTE
} stHitType_t;

#define ST_MAX_SKINS 10

static struct {
    qboolean loaded;
    int tab;
    float scroll[ST_NUM_TABS];

    char values[ST_NUM_CVARS][MAX_CVAR_VALUE_STRING];

    int audioDeviceCount;
    char audioDevices[ST_MAX_AUDIO_DEVICES][ST_AUDIO_DEVICE_LEN];

    int refreshCount;
    char refreshLabels[ST_MAX_REFRESH_RATES + 1][24];
    char refreshValues[ST_MAX_REFRESH_RATES + 1][12];

    int select;
    smRect_t selectControl;
    float selectScroll;
    int drag;
    int edit, editCursor, editStart, editTime;
    int editAnchor, editClicks, editClickTime, editClickPos;
    qboolean editDrag;
    float editX, editY;
    int binding;
    int rgb;
    int rgbDrag;
    int rgbPick[3];
    smRect_t rgbSlider[3];

    int model;
    int pickModel;
    int pickSkin;
    int pickSkinRow;
    playerInfo_t modelInfo;
    char modelShown[MAX_QPATH];
    char bodyShown[MAX_QPATH];
    qhandle_t body;
    int bodyW, bodyH;

    playerInfo_t preview[2];
    qhandle_t weaponIcon[10];
    char previewShown[2][MAX_QPATH];
    float previewYaw[2];
    int previewDrag;
    float previewGrab;

    qboolean scrollDrag;
    float scrollGrab;

    float left, top;
    float colW;
    float listTop, view, content;
    float listBottom;
    int crosshairPreviewRow;
    int selectFocus;
    qboolean fromIngame;
} st;

static const vec4_t strBlack80 = {0.0f, 0.0f, 0.0f, 0.66f};
static const vec4_t strRowOdd = {0.50f, 0.62f, 0.80f, 0.015f};
static const vec4_t strRowEven = {0.50f, 0.62f, 0.80f, 0.035f};
static const vec4_t strRowHover = {0.48f, 0.64f, 0.86f, 0.090f};
static const vec4_t strBindHover = {0.42f, 0.58f, 0.78f, 0.10f};
static const vec4_t strYellow = SM_RGB(124, 190, 255);
static const vec4_t strSelect = {0.030f, 0.040f, 0.055f, 0.78f};
static const vec4_t strSelectHover = {0.055f, 0.072f, 0.098f, 0.90f};
static const vec4_t strSelectValue = SM_RGB(234, 239, 246);
static const vec4_t strPlaceholder = SM_RGB(128, 140, 158);
static const vec4_t strOption = SM_RGB(194, 203, 216);
static const vec4_t strOptionFocus = {0.42f, 0.58f, 0.78f, 0.14f};
static const vec4_t strInput = {0.025f, 0.034f, 0.048f, 0.84f};
static const vec4_t strInputMark = {0.49f, 0.75f, 1.0f, 0.28f};
static const vec4_t strBorder = {0.22f, 0.28f, 0.38f, 0.68f};
static const vec4_t strBorderHi = {0.49f, 0.75f, 1.0f, 0.85f};
static const vec4_t strRange = {0.040f, 0.052f, 0.070f, 0.76f};
static const vec4_t strHover = {0.42f, 0.58f, 0.78f, 0.14f};
static const vec4_t strLink = SM_RGB(124, 190, 255);
static const vec4_t strLinkHover = SM_RGB(188, 224, 255);
static const vec4_t strOff = SM_RGB(122, 134, 152);
static const vec4_t strOn = SM_RGB(234, 239, 246);
static const vec4_t strSwatchEdge = {0.70f, 0.80f, 1.0f, 0.18f};
static const vec4_t strDialog = {0.032f, 0.042f, 0.058f, 0.97f};
static const vec4_t strEdge = {0.55f, 0.68f, 0.86f, 0.12f};
static const vec4_t strThumb = {0.35f, 0.45f, 0.58f, 0.62f};
static const vec4_t strThumbHover = {0.49f, 0.75f, 1.0f, 0.92f};
static const vec4_t strMenuThumb = {0.49f, 0.75f, 1.0f, 0.86f};

static void ST_MixColor(vec4_t out, const vec4_t a, const vec4_t b, float t) {
    int k;

    if (t < 0.0f) {
        t = 0.0f;
    } else if (t > 1.0f) {
        t = 1.0f;
    }
    for (k = 0; k < 4; k++) {
        out[k] = a[k] + (b[k] - a[k]) * t;
    }
}

#define STR_TITLE_H SM_TITLE_H
#define STR_NAV_H SM_Len(34.0f)
#define STR_NAV_PAD SM_Len(20.0f)
#define STR_NAV_GAP SM_Len(12.0f)
#define STR_SECTION_PAD SM_Len(4.0f)
#define STR_ROW_PAD SM_Len(7.5f)
#define STR_TEXT_LINE SM_LineHeight(15.0f, 1.6f)
#define STR_BAR 8.0f
#define STR_OPTION_H 40.0f
#define STR_MENU_H 198.0f
#define STR_FRAME_TOP (HM_NAV_H + SM_Len(6.0f))
#define STR_SIDE_W SM_Len(272.0f)
#define STR_SIDE_GAP SM_Len(30.0f)
#define STR_GROUP_H SM_Len(50.0f)
#define STR_GROUP_GAP SM_Len(4.0f)
#define STR_PANE_PAD_X SM_Len(28.0f)
#define STR_PANE_PAD_Y SM_Len(22.0f)
#define STR_PANE_HEAD SM_Len(104.0f)

static void ST_RefreshAudioDevices(void) {
    char buf[ST_AUDIO_DEVICE_LEN];
    int count, i;

    count = trap_AudioDeviceCount();
    if (count < 1) {
        count = 1;
    }
    if (count > ST_MAX_AUDIO_DEVICES) {
        count = ST_MAX_AUDIO_DEVICES;
    }
    st.audioDeviceCount = count;
    for (i = 0; i < count; i++) {
        buf[0] = '\0';
        if (!trap_AudioDeviceName(i, buf, sizeof(buf)) || !buf[0]) {
            if (i == 0) {
                Q_strncpyz(buf, "System Default", sizeof(buf));
            } else {
                Com_sprintf(buf, sizeof(buf), "Audio Device %d", i + 1);
            }
        }
        Q_strncpyz(st.audioDevices[i], buf, sizeof(st.audioDevices[i]));
    }
}

static int ST_AudioDeviceOptionCount(void) {
    return st.audioDeviceCount > 0 ? st.audioDeviceCount : 1;
}

static int ST_OptionCount(int i);

static qboolean ST_IsRefreshCvar(const stCvar_t* cv) {
    return (qboolean)(cv && cv->widget == ST_SELECT && cv->cvar && !Q_stricmp(cv->cvar, "r_displayRefresh"));
}

static void ST_RefreshDisplayRates(void) {
    char buf[MAX_STRING_CHARS];
    int rates[ST_MAX_REFRESH_RATES];
    int count = 0;
    int i, j;
    int current;
    const char* p;

    Q_strncpyz(buf, "", sizeof(buf));
    trap_Cvar_VariableStringBuffer("r_availableRefresh", buf, sizeof(buf));
    p = buf;
    while (p && *p && count < ST_MAX_REFRESH_RATES) {
        char* end;
        long rate = strtol(p, &end, 10);

        if (end == p) {
            p++;
            continue;
        }
        p = end;
        if (rate <= 0 || rate > 500) {
            continue;
        }
        for (i = 0; i < count; i++) {
            if (rates[i] == (int)rate) {
                break;
            }
        }
        if (i == count) {
            rates[count++] = (int)rate;
        }
    }
    if (count == 0) {
        static const int fallback[] = {50, 59, 60, 70, 72, 75, 100, 120, 144, 165, 200, 240, 300, 360, 390, 480, 500};
        for (i = 0; i < (int)ARRAY_LEN(fallback) && count < ST_MAX_REFRESH_RATES; i++) {
            rates[count++] = fallback[i];
        }
    }
    {
        char currentBuf[16];

        Q_strncpyz(currentBuf, "", sizeof(currentBuf));
        trap_Cvar_VariableStringBuffer("r_displayRefresh", currentBuf, sizeof(currentBuf));
        current = atoi(currentBuf);
    }
    if (current > 0 && current <= 500) {
        for (i = 0; i < count; i++) {
            if (rates[i] == current) {
                break;
            }
        }
        if (i == count && count < ST_MAX_REFRESH_RATES) {
            rates[count++] = current;
        }
    }
    for (i = 1; i < count; i++) {
        int value = rates[i];

        for (j = i; j > 0 && rates[j - 1] > value; j--) {
            rates[j] = rates[j - 1];
        }
        rates[j] = value;
    }
    Q_strncpyz(st.refreshLabels[0], "Automatic", sizeof(st.refreshLabels[0]));
    Q_strncpyz(st.refreshValues[0], "0", sizeof(st.refreshValues[0]));
    st.refreshCount = count + 1;
    for (i = 0; i < count; i++) {
        Com_sprintf(st.refreshValues[i + 1], sizeof(st.refreshValues[i + 1]), "%d", rates[i]);
        Com_sprintf(st.refreshLabels[i + 1], sizeof(st.refreshLabels[i + 1]), "%d Hz", rates[i]);
    }
}

static const char* ST_OptionLabel(int i, int k) {
    const stCvar_t* cv = &stCvars[i];

    if (cv->widget == ST_AUDIODEVICE) {
        if (k == 0) {
            return "System Default";
        }
        if (k > 0 && k < st.audioDeviceCount && st.audioDevices[k][0]) {
            return st.audioDevices[k];
        }
        return "";
    }
    if (ST_IsRefreshCvar(cv)) {
        if (k >= 0 && k < st.refreshCount) {
            return st.refreshLabels[k];
        }
        if (st.refreshCount <= 1 && cv->options && k >= 0 && k < cv->numOptions) {
            return cv->options[k].label;
        }
        return "";
    }
    if (!cv->options || k < 0 || k >= cv->numOptions) {
        return "";
    }
    return cv->options[k].label;
}

static const char* ST_OptionValue(int i, int k) {
    const stCvar_t* cv = &stCvars[i];

    if (cv->widget == ST_AUDIODEVICE) {
        return k == 0 ? "default" : ST_OptionLabel(i, k);
    }
    if (ST_IsRefreshCvar(cv)) {
        if (k >= 0 && k < st.refreshCount) {
            return st.refreshValues[k];
        }
        if (st.refreshCount <= 1 && cv->options && k >= 0 && k < cv->numOptions) {
            return cv->options[k].value;
        }
        return "";
    }
    if (!cv->options || k < 0 || k >= cv->numOptions) {
        return "";
    }
    return cv->options[k].value;
}

static const char* ST_AudioDeviceShown(int i, qboolean* chosen) {
    const char* value = st.values[i];
    int k, count = ST_AudioDeviceOptionCount();

    if (!value[0] || !Q_stricmp(value, "default")) {
        if (chosen) {
            *chosen = qtrue;
        }
        return "System Default";
    }
    for (k = 0; k < count; k++) {
        const char* option = ST_OptionValue(i, k);

        if (option[0] && !Q_stricmp(option, value)) {
            if (chosen) {
                *chosen = qtrue;
            }
            return ST_OptionLabel(i, k);
        }
    }
    if (chosen) {
        *chosen = qtrue;
    }
    return value;
}

static void ST_ReadBind(int i) {
    const char* command = stCvars[i].cvar;    int count = 0;
    int k;

    st.values[i][0] = '\0';
    for (k = 0; k < K_LAST_KEY; k++) {
        char buf[MAX_STRING_CHARS];
        char name[32];

        trap_Key_GetBindingBuf(k, buf, sizeof(buf));
        if (!buf[0] || Q_stricmp(buf, command)) {
            continue;
        }
        trap_Key_KeynumToStringBuf(k, name, sizeof(name));
        if (count) {
            Q_strcat(st.values[i], sizeof(st.values[i]), "\n");
        }
        Q_strcat(st.values[i], sizeof(st.values[i]), name);
        count++;
    }
}

#define ST_VIDEO_PRESET_CVARS 14

static const char* const stVideoPresetCvars[ST_VIDEO_PRESET_CVARS] = {
    "r_vertexlight", "r_picmip", "r_texturemode", "r_ext_multisample",
    "r_ext_texture_filter_anisotropic", "r_ext_max_anisotropy", "r_dynamiclight", "cg_shadows",
    "r_fastsky", "cg_waterwarp", "r_enablepostprocess", "r_enablecolorcorrect",
    "r_enablebloom", "cg_vignette"
};

typedef struct {
    const char* name;
    const char* values[ST_VIDEO_PRESET_CVARS];
} stVideoPreset_t;

static const stVideoPreset_t stVideoPresets[] = {
    {"Low",       {"1", "8", "GL_NEAREST_MIPMAP_NEAREST", "0", "0", "2",  "0", "0", "1", "0", "0", "0", "0", "0"}},
    {"Medium",    {"0", "2", "GL_LINEAR_MIPMAP_NEAREST",  "0", "1", "4",  "1", "1", "0", "1", "1", "1", "0", "0"}},
    {"High",      {"0", "0", "GL_LINEAR_MIPMAP_LINEAR",   "2", "1", "8",  "1", "1", "0", "1", "1", "1", "1", "1"}},
    {"Very High", {"0", "0", "GL_LINEAR_MIPMAP_LINEAR",   "4", "1", "16", "1", "1", "0", "1", "1", "1", "1", "1"}},
    {"Ultra",     {"0", "0", "GL_LINEAR_MIPMAP_LINEAR",   "4", "1", "16", "1", "1", "0", "1", "1", "1", "2", "1"}},
};

static int ST_VideoPresetDetect(void) {
    int p, k;
    char buf[MAX_CVAR_VALUE_STRING];

    for (p = 0; p < (int)ARRAY_LEN(stVideoPresets); p++) {
        qboolean match = qtrue;

        for (k = 0; k < ST_VIDEO_PRESET_CVARS; k++) {
            trap_Cvar_VariableStringBuffer(stVideoPresetCvars[k], buf, sizeof(buf));
            if (Q_stricmp(buf, stVideoPresets[p].values[k])) {
                match = qfalse;
                break;
            }
        }
        if (match) {
            return p;
        }
    }
    return -1;
}

static void ST_Read(int i) {
    if (!stCvars[i].cvar) {
        return;
    }
    if (stCvars[i].widget == ST_BIND) {
        ST_ReadBind(i);
        return;
    }
    if (!Q_stricmp(stCvars[i].cvar, "r_videoPreset")) {
        int preset = ST_VideoPresetDetect();

        if (preset >= 0) {
            Com_sprintf(st.values[i], sizeof(st.values[i]), "%d", preset);
        } else {
            st.values[i][0] = '\0';
        }
        return;
    }
    trap_Cvar_VariableStringBuffer(stCvars[i].cvar, st.values[i], sizeof(st.values[i]));
    if (stCvars[i].widget == ST_AUDIODEVICE && !st.values[i][0]) {
        Q_strncpyz(st.values[i], "default", sizeof(st.values[i]));
    }
}

static void ST_ReadAll(void) {
    int i;

    for (i = 0; i < ST_NUM_CVARS; i++) {
        ST_Read(i);
    }
}

static void ST_ReadVideoPresetRow(void) {
    int i;

    for (i = 0; i < ST_NUM_CVARS; i++) {
        if (stCvars[i].cvar && !Q_stricmp(stCvars[i].cvar, "r_videoPreset")) {
            ST_Read(i);
            return;
        }
    }
}

static void ST_ApplyVideoPreset(int index) {
    char text[16];
    int k;

    if (index < 0 || index >= (int)ARRAY_LEN(stVideoPresets)) {
        return;
    }
    Com_sprintf(text, sizeof(text), "%d", index);
    trap_Cvar_Set("r_videoPreset", text);
    for (k = 0; k < ST_VIDEO_PRESET_CVARS; k++) {
        trap_Cvar_Set(stVideoPresetCvars[k], stVideoPresets[index].values[k]);
    }
    ST_ReadAll();
}

typedef struct {
    int shape;
    int sides;
    float thickness, gap, length, innerAlpha;
    int outer;
    float outerThickness, outerGap, outerLength, outerAlpha;
    int dot;
    float dotSize, dotAlpha;
    int outline;
    float outlineThickness, outlineAlpha;
} stPreset_t;

static const stPreset_t stCrosshairPresets[] = {
    {CH_SHAPE_CROSS, CH_SIDES_ALL, 1.5f, 4.0f, 6.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.65f},
    {CH_SHAPE_CROSS, CH_SIDES_ALL, 2.0f, 4.0f, 7.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.65f},
    {CH_SHAPE_CROSS, CH_SIDES_ALL, 2.0f, 5.0f, 7.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 1, 2.0f, 1.0f, 1, 1.0f, 0.65f},
    {CH_SHAPE_DOT, CH_SIDES_ALL, 2.0f, 0.0f, 0.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 1, 3.0f, 1.0f, 1, 1.0f, 0.7f},
    {CH_SHAPE_DOT, CH_SIDES_ALL, 2.0f, 0.0f, 0.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 1, 2.0f, 1.0f, 0, 1.0f, 0.5f},
    {CH_SHAPE_CROSS, CH_SIDES_ALL, 1.5f, 8.0f, 8.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.6f},
    {CH_SHAPE_CROSS, CH_SIDES_ALL, 4.0f, 6.0f, 10.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.6f},
    {CH_SHAPE_CROSS, CH_SIDES_ALL & ~CH_SIDE_TOP, 2.0f, 5.0f, 7.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.65f},
    {CH_SHAPE_CIRCLE, CH_SIDES_ALL, 1.5f, 10.0f, 0.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.6f},
    {CH_SHAPE_CIRCLE, CH_SIDES_ALL, 1.5f, 12.0f, 0.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 1, 2.0f, 1.0f, 1, 1.0f, 0.6f},
    {CH_SHAPE_TRIANGLE, CH_SIDES_ALL, 2.0f, 7.0f, 4.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.6f},
    {CH_SHAPE_SQUARE, CH_SIDES_ALL, 1.5f, 7.0f, 4.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.6f},
    {CH_SHAPE_DIAMOND, CH_SIDES_ALL, 1.5f, 7.0f, 4.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.6f},
    {CH_SHAPE_CHEVRON, CH_SIDES_ALL, 2.0f, 7.0f, 5.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.6f},
    {CH_SHAPE_ASTERISK, CH_SIDES_ALL, 1.5f, 4.0f, 6.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.6f},
    {CH_SHAPE_BRACKET, CH_SIDES_ALL, 1.5f, 9.0f, 5.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.6f},
};

static void ST_SetCrosshairValue(const char* name, float value) {
    char text[32];

    Com_sprintf(text, sizeof(text), "%g", value);
    trap_Cvar_Set(name, text);
}

static void ST_ApplyCrosshairPreset(int index) {
    const stPreset_t* p;

    if (index <= 0) {
        return;
    }
    if (index == 1) {
        trap_Cvar_Set("cg_crosshairstyle", "0");
    } else {
        index -= 2;
        if (index >= (int)ARRAY_LEN(stCrosshairPresets)) {
            return;
        }
        p = &stCrosshairPresets[index];

        trap_Cvar_Set("cg_crosshairstyle", "1");
        trap_Cvar_Set("cg_crosshairscale", "1");
        ST_SetCrosshairValue("cg_crosshairshape", (float)p->shape);
        ST_SetCrosshairValue("cg_crosshairsides", (float)p->sides);
        ST_SetCrosshairValue("cg_crosshairthickness", p->thickness);
        ST_SetCrosshairValue("cg_crosshairgap", p->gap);
        ST_SetCrosshairValue("cg_crosshairlength", p->length);
        ST_SetCrosshairValue("cg_crosshairinneralpha", p->innerAlpha);
        ST_SetCrosshairValue("cg_crosshairouter", (float)p->outer);
        ST_SetCrosshairValue("cg_crosshairouterthickness", p->outerThickness);
        ST_SetCrosshairValue("cg_crosshairoutergap", p->outerGap);
        ST_SetCrosshairValue("cg_crosshairouterlength", p->outerLength);
        ST_SetCrosshairValue("cg_crosshairouteralpha", p->outerAlpha);
        ST_SetCrosshairValue("cg_crosshairdot", (float)p->dot);
        ST_SetCrosshairValue("cg_crosshairdotsize", p->dotSize);
        ST_SetCrosshairValue("cg_crosshairdotalpha", p->dotAlpha);
        ST_SetCrosshairValue("cg_crosshairoutline", (float)p->outline);
        ST_SetCrosshairValue("cg_crosshairoutlinethickness", p->outlineThickness);
        ST_SetCrosshairValue("cg_crosshairoutlinealpha", p->outlineAlpha);
        trap_Cvar_Set("cg_crosshairinner", "1");
        trap_Cvar_Set("cg_crosshairvertical", "0");
        trap_Cvar_Set("cg_crosshairoutervertical", "0");
    }

    trap_Cvar_Set("cg_crosshairpreset", "");
    ST_ReadAll();
}

static void ST_Set(int i, const char* value) {
    if (stCvars[i].cvar && !Q_stricmp(stCvars[i].cvar, "r_videoPreset")) {
        ST_ApplyVideoPreset(atoi(value));
        return;
    }
    trap_Cvar_Set(stCvars[i].cvar, value);
    Q_strncpyz(st.values[i], value, sizeof(st.values[i]));
    if (stCvars[i].cvar && !Q_stricmp(stCvars[i].cvar, "cg_crosshairpreset")) {
        ST_ApplyCrosshairPreset(atoi(value));
    } else {
        ST_ReadVideoPresetRow();
    }
}

static int ST_StepDecimals(const stCvar_t* cv) {
    double scaled = cv->step;
    int decimals;

    if (cv->step <= 0) {
        return 0;
    }
    for (decimals = 0; decimals < 4; decimals++) {
        if (fabs(scaled - floor(scaled + 0.5)) < 0.0001) {
            break;
        }
        scaled *= 10.0;
    }
    return decimals;
}

static void ST_FormatShown(const stCvar_t* cv, float value, char* out, int size) {
    Com_sprintf(out, size, "%.*f", ST_StepDecimals(cv), value);
}

static void ST_FormatStep(const stCvar_t* cv, float value, char* out, int size) {
    int len;

    ST_FormatShown(cv, value, out, size);
    if (!strchr(out, '.')) {
        return;
    }
    len = (int)strlen(out);
    while (len > 0 && out[len - 1] == '0') {
        out[--len] = '\0';
    }
    if (len > 0 && out[len - 1] == '.') {
        out[--len] = '\0';
    }
    if (!strcmp(out, "-0")) {
        Q_strncpyz(out, "0", size);
    }
}

static float ST_Snap(const stCvar_t* cv, float value) {
    float step = cv->step;

    if (step > 0) {
        value = cv->min + step * (float)floor((value - cv->min) / step + 0.5f);
    }
    if (value < cv->min) {
        value = cv->min;
    } else if (value > cv->max) {
        value = cv->max;
    }
    return value;
}

static float ST_Fraction(const stCvar_t* cv, float value) {
    float frac;

    if (cv->max <= cv->min) {
        return 0;
    }
    frac = (value - cv->min) / (cv->max - cv->min);
    return frac < 0 ? 0 : frac > 1 ? 1 : frac;
}

static const char* ST_Shown(int i) {
    const stCvar_t* cv = &stCvars[i];
    int k, count;

    if (cv->widget == ST_AUDIODEVICE) {
        return ST_AudioDeviceShown(i, NULL);
    }
    count = ST_OptionCount(i);
    for (k = 0; k < count; k++) {
        if (!Q_stricmp(ST_OptionValue(i, k), st.values[i])) {
            return ST_OptionLabel(i, k);
        }
    }
    return st.values[i][0] ? st.values[i] : "Custom";
}

static void ST_ParseRGB(const char* text, int* rgb) {
    unsigned int value = 0;

    rgb[0] = rgb[1] = rgb[2] = 255;
    if (!text || !text[0]) {
        return;
    }
    if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        text += 2;
    }
    while (*text) {
        int digit;

        if (*text >= '0' && *text <= '9') {
            digit = *text - '0';
        } else if (*text >= 'a' && *text <= 'f') {
            digit = *text - 'a' + 10;
        } else if (*text >= 'A' && *text <= 'F') {
            digit = *text - 'A' + 10;
        } else {
            break;
        }
        value = value * 16 + digit;
        text++;
    }
    rgb[0] = (value >> 24) & 0xff;
    rgb[1] = (value >> 16) & 0xff;
    rgb[2] = (value >> 8) & 0xff;
}

static void ST_SetRGB(int i, const int* rgb) {
    char text[16];

    Com_sprintf(text, sizeof(text), "0x%02X%02X%02XFF", rgb[0] & 0xff, rgb[1] & 0xff, rgb[2] & 0xff);
    ST_Set(i, text);
}

static int ST_ModelTint(const char* cvarName) {
    char buf[64];
    int rgb[3];

    trap_Cvar_VariableStringBuffer(cvarName, buf, sizeof(buf));
    ST_ParseRGB(buf, rgb);
    return (rgb[0] << 24) | (rgb[1] << 16) | (rgb[2] << 8) | 0xff;
}

static qboolean ST_TabShown(int tab) {
    if (tab == ST_TAB_GAMEPAD) {
        return trap_Cvar_VariableValue("ui_joyavail") > 0;
    }
    return qtrue;
}

typedef struct {
    const char* label;
    int tabs[5];
} stGroup_t;

static const stGroup_t stGroups[] = {
    {"Gameplay", {ST_TAB_GAME, ST_TAB_SPECTATING, ST_TAB_TEAM, -1, -1}},
    {"Video", {ST_TAB_VIDEO, -1, -1, -1, -1}},
    {"Audio", {ST_TAB_SOUND, -1, -1, -1, -1}},
    {"Controls", {ST_TAB_INPUT, ST_TAB_GAMEPAD, -1, -1, -1}},
    {"HUD", {ST_TAB_HUD, ST_TAB_CROSSHAIR, ST_TAB_WEAPONS, -1, -1}},
    {"Scoreboard", {ST_TAB_SCOREBOARD, -1, -1, -1, -1}},
    {"Interface", {ST_TAB_BASIC, ST_TAB_STREAMING, -1, -1, -1}},
};
#define ST_NUM_GROUPS ((int)ARRAY_LEN(stGroups))
static float stSideActive[ST_NUM_GROUPS];

static int ST_GroupShownCount(int g) {
    int i, n = 0;

    if (g < 0 || g >= ST_NUM_GROUPS) {
        return 0;
    }
    for (i = 0; i < (int)ARRAY_LEN(stGroups[g].tabs) && stGroups[g].tabs[i] >= 0; i++) {
        if (ST_TabShown(stGroups[g].tabs[i])) {
            n++;
        }
    }
    return n;
}

static int ST_GroupFirstShown(int g) {
    int i;

    if (g < 0 || g >= ST_NUM_GROUPS) {
        return ST_TAB_BASIC;
    }
    for (i = 0; i < (int)ARRAY_LEN(stGroups[g].tabs) && stGroups[g].tabs[i] >= 0; i++) {
        if (ST_TabShown(stGroups[g].tabs[i])) {
            return stGroups[g].tabs[i];
        }
    }
    return ST_TAB_BASIC;
}

static int ST_GroupForTab(int tab) {
    int g, i;

    for (g = 0; g < ST_NUM_GROUPS; g++) {
        for (i = 0; i < (int)ARRAY_LEN(stGroups[g].tabs) && stGroups[g].tabs[i] >= 0; i++) {
            if (stGroups[g].tabs[i] == tab) {
                return g;
            }
        }
    }
    return 0;
}

static const char* ST_TabLabel(int tab) {
    switch (tab) {
        case ST_TAB_INPUT:
            return "Keyboard & Mouse";
        case ST_TAB_GAMEPAD:
            return "Gamepad";
        case ST_TAB_BASIC:
            return "Profile & Basic";
        case ST_TAB_GAME:
            return "Gameplay";
        case ST_TAB_CROSSHAIR:
            return "Crosshair";
        case ST_TAB_HUD:
            return "HUD";
        case ST_TAB_SCOREBOARD:
            return "Scoreboard";
        case ST_TAB_TEAM:
            return "Teams";
        case ST_TAB_WEAPONS:
            return "Weapons";
        case ST_TAB_VIDEO:
            return "Video";
        case ST_TAB_SOUND:
            return "Audio";
        case ST_TAB_SPECTATING:
            return "Spectating";
        case ST_TAB_STREAMING:
            return "Streaming";
        default:
            return stTabNames[tab < ST_NUM_TABS ? tab : 0];
    }
}

static const char* ST_TabAction(int tab) {
    switch (tab) {
        case ST_TAB_INPUT:
            return "Reset default bindings";
        case ST_TAB_BASIC:
        case ST_TAB_VIDEO:
            return "Apply video settings";
        case ST_TAB_SOUND:
            return "Apply sound settings";
        case ST_TAB_HUD:
            return "Edit HUD";
        case ST_TAB_CROSSHAIR:
            return "Reset crosshair";
        default:
            return NULL;
    }
}

static void ST_ResetCrosshair(void) {
    static const char* const names[] = {
        "cg_crosshairstyle",      "cg_crosshairshape",       "cg_crosshairsides",
        "cg_crosshairscale",      "cg_crosshairthickness",   "cg_crosshairgap",
        "cg_crosshairlength",     "cg_crosshairinneralpha",  "cg_crosshairouter",
        "cg_crosshairouterthickness", "cg_crosshairoutergap", "cg_crosshairouterlength",
        "cg_crosshairouteralpha", "cg_crosshairdot",         "cg_crosshairdotsize",
        "cg_crosshairdotalpha",   "cg_crosshairoutline",     "cg_crosshairoutlinethickness",
        "cg_crosshairoutlinealpha", "cg_crosshairoutlinergb", "cg_crosshairrgb",
        "cg_crosshairusergb",     "cg_crosshairdynamicsize", "cg_crosshairdynamic",
        "cg_crosshairpreset",     "cg_crosshairinner",       "cg_crosshairvertical",
        "cg_crosshairverticallength", "cg_crosshairoutervertical", "cg_crosshairouterverticallength",
    };
    int i;

    for (i = 0; i < (int)ARRAY_LEN(names); i++) {
        trap_Cvar_Reset(names[i]);
    }
    ST_ReadAll();
}

static void ST_DoTabAction(int tab) {
    switch (tab) {
        case ST_TAB_INPUT:
            trap_Cmd_ExecuteText(EXEC_APPEND, "exec default.cfg\n");
            break;
        case ST_TAB_BASIC:
        case ST_TAB_VIDEO:
            trap_Cmd_ExecuteText(EXEC_APPEND, "vid_restart\n");
            break;
        case ST_TAB_SOUND:
            trap_Cmd_ExecuteText(EXEC_APPEND, "snd_restart\n");
            break;
        case ST_TAB_CROSSHAIR:
            ST_ResetCrosshair();
            break;
        case ST_TAB_HUD:
            if (st.edit >= 0) {
                ST_Set(st.edit, st.values[st.edit]);
                st.edit = -1;
            }
            if (!st.fromIngame) {
                UI_HudEditor_Start();
            } else {
                st.fromIngame = qfalse;
                _UI_SetActiveMenu(UIMENU_NONE);
                trap_Cmd_ExecuteText(EXEC_APPEND, "hudedit\n");
            }
            break;
        default:
            break;
    }
}

static struct {
    float x, y, w, h;
    qboolean odd;
} stLayout[ST_NUM_CVARS];

static float stPanelX, stPanelY, stPanelW, stPanelH;
static float stViewX, stViewY, stViewW, stViewH;
static float stSubY;

static struct {
    float x, y, w, h;
} stModelBox[2];

static int stTipRow = -1;
static int stTipShownRow = -1;
static int stTipSince;
static float stTipX, stTipY, stTipW, stTipRowH;

static qboolean ST_RowShown(int i) {
    qboolean custom;

    if (!stCvars[i].only) {
        return qtrue;
    }
    switch (stCvars[i].only) {
        case ST_ONLY_PLUMSTACK:
            return (int)trap_Cvar_VariableValue("cg_damagePlumStack") != 0;
        case ST_ONLY_PLUMCUSTOM:
            return (int)trap_Cvar_VariableValue("cg_damagePlumColorStyle") == 4;
        case ST_ONLY_PLUMOUTLINE:
            return trap_Cvar_VariableValue("cg_damagePlumOutline") > 0.0f;
        default:
            break;
    }
    custom = (int)trap_Cvar_VariableValue("cg_crosshairstyle") == CH_STYLE_CUSTOM;
    return stCvars[i].only == ST_ONLY_CUSTOM ? custom : !custom;
}

static qboolean ST_InTab(int i) {
    return stCvars[i].tab == st.tab && ST_RowShown(i);
}

static float ST_InputHeight(void) {
    return 2 * SM_Len(8.0f) + 2 * SM_LenBorder(1.0f) + SM_NormalLine(FONT_SANS, 15);
}

static float ST_ControlW(int i);

static qboolean ST_InputWraps(int i) {
    return stCvars[i].widget == ST_INPUT && stCvars[i].tab == ST_TAB_WEAPONS;
}

static float ST_InputTextW(int i) {
    return ST_ControlW(i) - 2 * SM_LenBorder(1.0f) - SM_Len(8.0f) - 2.0f / smScale;
}

static int ST_InputLines(int i, int* starts, int* lens) {
    const char* value = st.values[i];
    int len = (int)strlen(value);
    float width = ST_InputTextW(i);
    int s = 0, count = 0;

    if (ST_InputWraps(i)) {
        while (count < ST_INPUT_LINES - 1) {
            int n = s, brk = -1;

            while (n < len && SM_AdvanceRaw(FONT_SANS, 15, value + s, n + 1 - s, qfalse) <= width) {
                if (value[n] == ';' || value[n] == ' ') {
                    brk = n + 1;
                }
                n++;
            }
            if (n >= len) {
                break;
            }
            if (brk > s) {
                n = brk;
            }
            if (n == s) {
                n = s + 1;
            }
            starts[count] = s;
            lens[count] = n - s;
            count++;
            s = n;
        }
    }
    starts[count] = s;
    lens[count] = len - s;
    return count + 1;
}

static float ST_SelectHeight(void) {
    return 2 * SM_Len(6.0f) + STR_TEXT_LINE;
}

static float ST_ContentHeight(int widget) {
    switch (widget) {
        case ST_BIND:
            return STR_TEXT_LINE;
        case ST_INPUT:
            return ST_InputHeight();
        case ST_SELECT:
        case ST_AUDIODEVICE:
            return ST_SelectHeight();
        case ST_BOOL:
        case ST_PALETTE:
            return SM_Len(36.0f);
        case ST_CODE:
            return SM_Len(36.0f) + SM_WEB_BUTTON_H;
        case ST_MODEL:
        case ST_MODELSKIN:
            return SM_Len(48.0f);
        case ST_RGB:
            return SM_Len(3.0f) + SM_Len(38.0f);
        case ST_CROSSHAIR:
            return SM_Len(64.0f);
        case ST_CROSSHAIRPREVIEW:
            return SM_Len(148.0f);
        default:
            return 0;
    }
}

static int ST_BindKeys(int i, char* keys, int size) {
    const char* p = st.values[i];
    int n = 0;

    keys[0] = '\0';
    while (*p) {
        const char* end = strchr(p, '\n');
        int len = end ? (int)(end - p) : (int)strlen(p);

        Q_strcat(keys, size, n++ ? ", " : "");
        if ((int)strlen(keys) + len < size) {
            strncat(keys, p, len);
        }
        p += len;
        if (*p == '\n') {
            p++;
        }
    }
    if (!n) {
        Q_strncpyz(keys, "None", size);
    }
    return n;
}

static int ST_WordSpaced(float x, float base, const char* text, float width, const smRect_t* clip, qboolean draw) {
    float left = x, right = x + width, gap = SM_Advance(FONT_SANS, 15, " ", 1) + SM_LetterSpacing(5.0f);
    int lines = 1;

    while (*text) {
        const char* end = strchr(text, ' ');
        int len = end ? (int)(end - text) : (int)strlen(text);
        float advance = SM_Advance(FONT_SANS, 15, text, len);

        if (x > left && x + advance > right) {
            x = left;
            base += STR_TEXT_LINE;
            lines++;
        }
        if (draw && SM_TextInside(base, 15, clip)) {
            if (x + advance > right) {
                char word[MAX_CVAR_VALUE_STRING];

                Q_strncpyz(word, text, MIN(len + 1, (int)sizeof(word)));
                SM_Text(x, base, FONT_SANS, 15, smText, word, SM_Fit(FONT_SANS, 15, word, right - x), qfalse);
            } else {
                SM_Text(x, base, FONT_SANS, 15, smText, text, len, qfalse);
            }
        }
        x += advance + gap;
        text += len;
        while (*text == ' ') {
            text++;
        }
    }
    return lines;
}

static float ST_BindWidth(int i) {
    return SM_Percent(stLayout[i].w - 2 * STR_ROW_PAD, 40.0f);
}

static float ST_RowHeight(int i) {
    int widget = stCvars[i].widget;
    float minH = SM_Len(widget == ST_BIND ? 32.0f : 50.0f);
    float h = 2 * STR_ROW_PAD + ST_ContentHeight(widget);

    if (widget == ST_BIND) {
        char keys[128];

        ST_BindKeys(i, keys, sizeof(keys));
        h += (ST_WordSpaced(0, 0, keys, ST_BindWidth(i), NULL, qfalse) - 1) * STR_TEXT_LINE;
    }
    if (ST_InputWraps(i)) {
        int starts[ST_INPUT_LINES], lens[ST_INPUT_LINES];

        h += (ST_InputLines(i, starts, lens) - 1) * SM_NormalLine(FONT_SANS, 15);
    }
    return h > minH ? h : minH;
}

static float ST_TextHeight(int i, float w) {
    int starts[SM_MAX_LINES], lens[SM_MAX_LINES];

    if (stCvars[i].widget == ST_BREAK) {
        return STR_TEXT_LINE;
    }
    return SM_Wrap(FONT_SANS, 15, stCvars[i].title, w, starts, lens) * STR_TEXT_LINE;
}

static float ST_HeadingHeight(qboolean first) {
    return SM_Len(first ? 4.0f : 22.0f) + SM_LineHeight(17.0f, 1.25f) + SM_Len(8.0f);
}

static void ST_LayoutTeam(float inner) {
    float rowsW = inner - ST_TEAM_MODEL_W - 24;
    float x = st.left + STR_SECTION_PAD;
    float y = 0;
    int block, i;

    for (block = 0; block < 2; block++) {
        float blockTop;
        int n = 0;

        if (block) {
            y += ST_TEAM_GAP;
        }
        for (i = 0; i < ST_NUM_CVARS; i++) {
            if (ST_InTab(i) && stCvars[i].widget == ST_HEADING && stCvars[i].column == block) {
                stLayout[i].x = x;
                stLayout[i].y = y;
                stLayout[i].w = rowsW;
                stLayout[i].h = ST_HeadingHeight(y == 0);
                y += stLayout[i].h;
            }
        }
        blockTop = y;
        for (i = 0; i < ST_NUM_CVARS; i++) {
            if (!ST_InTab(i) || stCvars[i].widget == ST_HEADING || stCvars[i].column != block) {
                continue;
            }
            stLayout[i].x = x;
            stLayout[i].y = y;
            stLayout[i].w = rowsW;
            stLayout[i].h = ST_RowHeight(i);
            stLayout[i].odd = !(n++ & 1);
            y += stLayout[i].h;
        }
        stModelBox[block].x = x + rowsW + 24;
        stModelBox[block].y = blockTop;
        stModelBox[block].w = ST_TEAM_MODEL_W;
        stModelBox[block].h = y - blockTop;
    }
    st.listBottom = y;
}

static void ST_Layout(void) {
    float inner = stViewW - SM_Len(STR_BAR) - 2 * STR_SECTION_PAD;
    float x = st.left + STR_SECTION_PAD;
    float gap = SM_Percent(inner, 4.0f);
    float y[2];
    int n[2];
    float pairTop = -1, pairH = 0;
    int i;

    st.colW = SM_Percent(inner, 48.0f);
    st.crosshairPreviewRow = -1;
    if (st.tab == ST_TAB_TEAM) {
        ST_LayoutTeam(inner);
        return;
    }

    y[0] = y[1] = 0;
    n[0] = n[1] = 0;
    for (i = 0; i < ST_NUM_CVARS; i++) {
        int c;

        if (!ST_InTab(i)) {
            continue;
        }
        if (stCvars[i].widget == ST_BREAK && stCvars[i].column < 0) {
            float top = y[0] > y[1] ? y[0] : y[1];

            stLayout[i].x = x;
            stLayout[i].y = top;
            stLayout[i].w = inner;
            stLayout[i].h = STR_TEXT_LINE;
            y[0] = y[1] = top + STR_TEXT_LINE;
            n[0] = n[1] = 0;
            pairTop = -1;
            continue;
        }
        if (stCvars[i].widget == ST_CROSSHAIRPREVIEW) {
            float top = y[0] > y[1] ? y[0] : y[1];

            st.crosshairPreviewRow = i;
            stLayout[i].x = x;
            stLayout[i].y = top;
            stLayout[i].w = inner;
            stLayout[i].h = ST_RowHeight(i);
            stLayout[i].odd = qtrue;
            y[0] = y[1] = top + stLayout[i].h;
            n[0] = n[1] = 0;
            pairTop = -1;
            continue;
        }
        if (stCvars[i].widget != ST_HEADING) {
            pairTop = -1;
        } else {
            float top = y[0] > y[1] ? y[0] : y[1];
            int col = stCvars[i].column;
            float h = ST_HeadingHeight(top == 0);

            if (col >= 0 && pairTop >= 0) {
                top = pairTop;
                h = pairH;
            }
            pairTop = col >= 0 ? top : -1;
            pairH = h;
            stLayout[i].x = x + (col > 0 ? st.colW + gap : 0);
            stLayout[i].y = top;
            stLayout[i].w = col < 0 ? inner : st.colW;
            stLayout[i].h = h;
            y[0] = y[1] = top + h;
            n[0] = n[1] = col >= 0 ? 1 : 0;
            continue;
        }
        c = stCvars[i].column ? 1 : 0;
        stLayout[i].x = x + c * (st.colW + gap);
        stLayout[i].y = y[c];
        stLayout[i].w = st.colW;
        if (stCvars[i].widget == ST_TEXT || stCvars[i].widget == ST_BREAK) {
            stLayout[i].h = ST_TextHeight(i, st.colW);
            n[c]++;
        } else {
            stLayout[i].h = ST_RowHeight(i);
            stLayout[i].odd = !(n[c]++ & 1);
        }
        y[c] += stLayout[i].h;
    }
    st.listBottom = y[0] > y[1] ? y[0] : y[1];
}

static float ST_ClampScroll(float scroll) {
    if (scroll > st.content - st.view) {
        scroll = st.content - st.view;
    }
    return scroll < 0 ? 0 : scroll;
}

static float ST_RowY(int i) {
    return st.listTop + stLayout[i].y - st.scroll[st.tab];
}

static float ST_ControlX(int i) {
    float inner = stLayout[i].w - 2 * STR_ROW_PAD;

    return stLayout[i].x + STR_ROW_PAD + SM_Percent(inner, 56.6666666667f) + SM_Percent(inner, 4.0f);
}

static float ST_ControlW(int i) {
    return SM_Percent(stLayout[i].w - 2 * STR_ROW_PAD, 39.3333333333f);
}

static void ST_SelectArrow(float right, float y, qboolean up, const smRect_t* clip) {
    int n = SM_Px(SM_LenBorder(5.0f));
    float px = 1.0f / smScale;
    float x = right - SM_Len(10.0f) - 2 * n * px;
    int k;

    for (k = 0; k < n; k++) {
        int inset = up ? n - 1 - k : k;

        SM_Fill(x + (inset + 1) * px, y + k * px, (2 * n - 2 * inset - 1) * px, px, smMuted, clip);
    }
}

static void ST_DrawSelectBox(int i, float x, float y, float w, float h, const smRect_t* clip) {
    qboolean open = st.select == i;
    qboolean over = SM_Over(ST_HIT_SELECT, i) || open;

    SM_Fill(x, y, w, h, over ? strSelectHover : strSelect, clip);
    SM_Border(x, y, w, h, SM_LenBorder(1.0f), over ? strBorderHi : strBorder, clip);
    ST_SelectArrow(x + w, y + SM_Len(18.0f), open, clip);
    SM_Hit(x, y, w, h, ST_HIT_SELECT, i, clip);
    if (open) {
        st.selectControl = SM_R(x, y, w, h);
    }
}

static void ST_DrawSelect(int i, float x, float y, const smRect_t* clip) {
    const stCvar_t* cv = &stCvars[i];
    const char* label = "Select...";
    qboolean chosen = qfalse;
    float w = ST_ControlW(i);
    float base = SM_Baseline(FONT_SANS, 15, y + SM_Len(8.0f), STR_TEXT_LINE);
    int k;

    if (cv->widget == ST_AUDIODEVICE) {
        label = ST_AudioDeviceShown(i, &chosen);
    } else {
        int count = ST_OptionCount(i);

        for (k = 0; k < count; k++) {
            if (!Q_stricmp(ST_OptionValue(i, k), st.values[i])) {
                label = ST_OptionLabel(i, k);
                chosen = qtrue;
                break;
            }
        }
        if (!chosen && cv->cvar && !Q_stricmp(cv->cvar, "r_videoPreset")) {
            label = "Custom";
            chosen = qtrue;
        }
    }
    ST_DrawSelectBox(i, x, y, w, ST_SelectHeight(), clip);
    if (SM_TextInside(base, 15, clip)) {
        SM_Text(x + SM_Len(10.0f), base, FONT_SANS, 15, chosen ? strSelectValue : strPlaceholder, label,
                SM_Fit(FONT_SANS, 15, label, w + SM_Len(15.0f) - SM_Len(10.0f) - SM_Len(52.0f)), qfalse);
    }
}

static void ST_DrawBool(int i, float x, float y, const smRect_t* clip) {
    qboolean on = atoi(st.values[i]) != 0;
    qboolean over = SM_Over(ST_HIT_BOOL, i);
    float h = SM_Len(36.0f);
    float sw = SM_Len(8.0f);
    float tx = x + sw + SM_SWITCH_W + SM_Len(14.0f);
    float base = SM_Baseline(FONT_SANS, 15, y + SM_Len(9.0f), STR_TEXT_LINE);
    float tw = SM_Advance(FONT_SANS, 15, on ? "On" : "Off", -1);

    SM_Switch(x + sw, y + SM_Len(8.0f), on, over);
    if (SM_TextInside(base, 15, clip)) {
        SM_Text(tx, base, FONT_SANS, 15, on ? strOn : strOff, on ? "On" : "Off", -1, on);
    }
    SM_Hit(x, y, sw + SM_SWITCH_W + SM_Len(14.0f) + tw + SM_Len(8.0f), h, ST_HIT_BOOL, i, clip);
}

static void ST_DrawCode(int i, float x, float y, const smRect_t* clip) {
    const char* code = st.values[i][0] ? st.values[i] : "-";
    float pad = SM_Len(8.0f), gap = SM_Len(8.0f);
    float base = y + SM_Len(9.0f) + SM_Ascent(FONT_SANS, 15);
    float by = y + SM_Len(36.0f);
    float bx = x + pad;
    float copyW = SM_WebButtonWidth("Copy"), pasteW = SM_WebButtonWidth("Paste");

    if (SM_TextInside(base, 15, clip)) {
        float size = 15.0f, room = ST_ControlW(i) - pad;

        while (size > 10.0f && SM_Fit(FONT_SANS, size, code, room) < (int)strlen(code)) {
            size -= 1.0f;
        }
        SM_Text(x + pad, base, FONT_SANS, size, smText, code, SM_Fit(FONT_SANS, size, code, room), qfalse);
    }
    SM_WebButton(bx, by, copyW, "Copy", (qboolean)!st.values[i][0], SM_Over(ST_HIT_CODECOPY, i), clip);
    if (st.values[i][0]) {
        SM_Hit(bx, by, copyW, SM_WEB_BUTTON_H, ST_HIT_CODECOPY, i, clip);
    }
    bx += copyW + gap;
    SM_WebButton(bx, by, pasteW, "Paste", qfalse, SM_Over(ST_HIT_CODEPASTE, i), clip);
    SM_Hit(bx, by, pasteW, SM_WEB_BUTTON_H, ST_HIT_CODEPASTE, i, clip);
}

static void ST_DrawRange(int i, float x, float y, const smRect_t* clip) {
    const stCvar_t* cv = &stCvars[i];
    float w = ST_ControlW(i);
    float border = SM_LenBorder(1.0f), thumb = SM_Len(16.0f);
    float bx = x + SM_Percent(w, 20.0f), bw = SM_Percent(w, 80.0f), bh = thumb + 2 * border;
    float value = ST_Snap(cv, (float)atof(st.values[i]));
    float base = SM_Baseline(FONT_SANS, 15, y + SM_Len(1.0f), SM_Len(16.0f));
    float frac = ST_Fraction(cv, value);
    float tx = bx + border + (float)(int)(frac * SM_Px(bw - 2 * border - thumb)) / smScale;
    char text[32];

    ST_FormatShown(cv, (float)atof(st.values[i]), text, sizeof(text));
    if (SM_TextInside(base, 15, clip)) {
        SM_Text(x + SM_Len(8.0f), base, FONT_SANS, 15, smText, text, -1, qfalse);
    }
    SM_Fill(bx, y, bw, bh, SM_Over(ST_HIT_RANGE, i) || st.drag == i ? strHover : strRange, clip);
    SM_Fill(bx + border, y + border, (tx - bx - border) + thumb * 0.5f, thumb, strInputMark, clip);
    SM_Border(bx, y, bw, bh, 1, SM_Over(ST_HIT_RANGE, i) || st.drag == i ? strBorderHi : strBorder, clip);
    SM_Fill(tx, y + border, thumb, thumb, strYellow, clip);
    SM_Hit(bx, y, bw, bh, ST_HIT_RANGE, i, clip);
}

static void ST_DrawInput(int i, float x, float y, const smRect_t* clip) {
    const char* value = st.values[i];
    float w = ST_ControlW(i), h = ST_InputHeight();
    float border = SM_LenBorder(1.0f), pad = SM_Len(8.0f);
    float inner = 1.0f / smScale;
    float tx = x + border + pad + inner, ty = y + border + pad;
    float width = ST_InputTextW(i);
    float lineH = SM_NormalLine(FONT_SANS, 15);
    int len = (int)strlen(value);
    int start = 0;
    int starts[ST_INPUT_LINES], lens[ST_INPUT_LINES];
    int lines = ST_InputLines(i, starts, lens);
    int markA = 0, markB = 0;
    int l;
    qboolean editing = st.edit == i;

    h += (lines - 1) * lineH;
    SM_Fill(x, y, w, h, strInput, clip);
    SM_Border(x, y, w, h, 1, editing ? strBorderHi : strBorder, clip);
    if (editing) {
        if (st.editCursor > len) {
            st.editCursor = len;
        }
        if (st.editStart > st.editCursor) {
            st.editStart = st.editCursor;
        }
        while (st.editStart < st.editCursor &&
               SM_Advance(FONT_SANS, 15, value + st.editStart, st.editCursor - st.editStart) > width) {
            st.editStart++;
        }
        if (st.editAnchor > len) {
            st.editAnchor = len;
        }
        markA = MIN(st.editAnchor, st.editCursor);
        markB = MAX(st.editAnchor, st.editCursor);
        st.editX = tx;
        st.editY = ty;
        if (!ST_InputWraps(i)) {
            start = st.editStart;
            starts[0] = start;
            lens[0] = SM_Fit(FONT_SANS, 15, value + start, width);
        }
    }
    for (l = 0; l < lines; l++) {
        float ly = ty + l * lineH;
        float base = ly + SM_Ascent(FONT_SANS, 15);
        int from = starts[l], count = lens[l];
        int last = l == lines - 1;
        const char* run = value + from;

        if (!SM_TextInside(base, 15, clip)) {
            continue;
        }
        if (editing && markB > markA && markA < from + count && markB > from) {
            int a = MAX(markA, from), b = MIN(markB, from + count);
            float ax = SM_AdvanceRaw(FONT_SANS, 15, run, a - from, qfalse);
            float bx = SM_AdvanceRaw(FONT_SANS, 15, run, b - from, qfalse);

            SM_Fill(tx + ax, ly, bx - ax, lineH, strInputMark, clip);
        }
        SM_TextRaw(tx, base, FONT_SANS, 15, smText, run, count, qfalse);
        if (editing && markA == markB && ((uiInfo.uiDC.realTime - st.editTime) / 500) % 2 == 0 &&
            st.editCursor >= from && (st.editCursor < from + count || last)) {
            SM_Fill(tx + SM_AdvanceRaw(FONT_SANS, 15, run, st.editCursor - from, qfalse), ly, 1.0f / smScale, lineH,
                    smText, clip);
        }
    }
    SM_Hit(x, y, w, h, ST_HIT_INPUT, i, clip);
}

static void ST_DrawSwatch(float x, float y, float w, int value, const smRect_t* clip) {
    const vec4_t* palette = UI_CrosshairPalette();

    if (value < 1 || value > 27) {
        return;
    }
    SM_Fill(x, y, w, SM_Len(21.0f), palette[value - 1], clip);
    SM_Border(x, y, w, SM_Len(21.0f), SM_LenBorder(3.0f), strSwatchEdge, clip);
}

static float ST_LineRoom(float w) {
    return w + SM_Len(15.0f) - SM_Len(10.0f) - SM_Len(52.0f);
}

static void ST_DrawPalette(int i, float x, float y, const smRect_t* clip) {
    float w = ST_ControlW(i);
    float sw = w - SM_Len(10.0f) - SM_Len(52.0f);

    ST_DrawSelectBox(i, x, y, w, SM_Len(36.0f), clip);
    ST_DrawSwatch(x + SM_Len(10.0f) + SM_CenterLine(ST_LineRoom(w), sw), y + SM_Len(8.0f), sw, atoi(st.values[i]),
                  clip);
}

static void ST_DrawRGB(int i, float x, float y, const smRect_t* clip) {
    int rgb[3];
    vec4_t color;
    float w = ST_ControlW(i), top = y + SM_Len(3.0f), h = SM_Len(38.0f);

    ST_ParseRGB(st.values[i], rgb);
    color[0] = rgb[0] / 255.0f;
    color[1] = rgb[1] / 255.0f;
    color[2] = rgb[2] / 255.0f;
    color[3] = 1.0f;
    SM_Fill(x, top, w, h, color, clip);
    SM_Border(x, top, w, h, 5, strSwatchEdge, clip);
    SM_Hit(x, top, w, h, ST_HIT_RGB, i, clip);
}

static void ST_DrawCrosshair(int i, float x, float y, const smRect_t* clip) {
    int shape = atoi(st.values[i]);
    float w = ST_ControlW(i), size = SM_Len(64.0f);
    float base = SM_Baseline(FONT_SANS, 15, y + SM_Len(8.0f), STR_TEXT_LINE);

    ST_DrawSelectBox(i, x, y, w, size, clip);
    if (shape > 0 && shape < NUM_CROSSHAIRS) {
        SM_Pic(x + SM_Len(10.0f) + SM_CenterLine(ST_LineRoom(w), size), y, size, size,
               uiInfo.uiDC.Assets.crosshairShader[shape], clip);
    } else if (SM_TextInside(base, 15, clip)) {
        SM_Text(x + SM_Len(10.0f), base, FONT_SANS, 15, strPlaceholder, "None", -1, qfalse);
    }
}

static const char* const stCrosshairCvars[CHV_COUNT] = {
    "cg_crosshairStyle",     "cg_crosshairShape",           "cg_crosshairSides",
    "cg_crosshairScale",     "cg_crosshairThickness",       "cg_crosshairGap",
    "cg_crosshairLength",    "cg_crosshairInnerAlpha",      "cg_crosshairOuter",
    "cg_crosshairOuterThickness", "cg_crosshairOuterGap",   "cg_crosshairOuterLength",
    "cg_crosshairOuterAlpha", "cg_crosshairDot",            "cg_crosshairDotSize",
    "cg_crosshairDotAlpha",  "cg_crosshairOutline",         "cg_crosshairOutlineThickness",
    "cg_crosshairOutlineAlpha", "cg_crosshairUseRGB",       "cg_crosshairDynamic",
    "cg_crosshairDynamicSize", "cg_crosshairInner",         "cg_crosshairVertical",
    "cg_crosshairVerticalLength", "cg_crosshairOuterVertical", "cg_crosshairOuterVerticalLength",
};

static void ST_CrosshairValues(float* v) {
    int i;

    for (i = 0; i < CHV_COUNT; i++) {
        v[i] = trap_Cvar_VariableValue(stCrosshairCvars[i]);
    }
}

static void ST_CrosshairPaletteColor(vec4_t color) {
    const vec4_t* palette = UI_CrosshairPalette();
    int index = (int)trap_Cvar_VariableValue("cg_crosshairColor") - 1;

    if (index < 0 || index > 25) {
        index = 24;
    }
    Vector4Copy(palette[index], color);
    VectorScale(color, trap_Cvar_VariableValue("cg_crosshairBrightness"), color);
    color[3] = 1.0f;
}

static void ST_CrosshairFillColor(vec4_t color) {
    char text[64];
    float rgb[3];

    if (trap_Cvar_VariableValue("cg_crosshairUseRGB") != 0.0f) {
        trap_Cvar_VariableStringBuffer("cg_crosshairRGB", text, sizeof(text));
        CH_ParseRGB(text, rgb);
        color[0] = rgb[0];
        color[1] = rgb[1];
        color[2] = rgb[2];
        color[3] = 1.0f;
        VectorScale(color, trap_Cvar_VariableValue("cg_crosshairBrightness"), color);
        color[3] = 1.0f;
        return;
    }
    ST_CrosshairPaletteColor(color);
}

static void ST_CrosshairBuild(float baseScale, float cx, float cy, chGeometry_t* geo, chStyle_t* style) {
    float v[CHV_COUNT];
    char text[64];

    ST_CrosshairValues(v);
    CH_StyleFromValues(v, style);
    trap_Cvar_VariableStringBuffer("cg_crosshairOutlineRGB", text, sizeof(text));
    CH_ParseRGB(text, style->outlineColor);
    CH_BuildPixels(style, baseScale * CH_Clamp(v[CHV_SCALE], 0.05f, 8.0f), cx, cy, geo);
}

static qboolean ST_CrosshairPassColor(int pass, const chStyle_t* style, const vec4_t base, vec4_t out) {
    float alpha;

    switch (pass) {
        case CH_PASS_OUTLINE:
            out[0] = style->outlineColor[0];
            out[1] = style->outlineColor[1];
            out[2] = style->outlineColor[2];
            alpha = style->outlineAlpha;
            break;
        case CH_PASS_OUTER:
            Vector4Copy(base, out);
            alpha = base[3] * style->outerAlpha;
            break;
        case CH_PASS_DOT:
            Vector4Copy(base, out);
            alpha = base[3] * style->dotAlpha;
            break;
        default:
            Vector4Copy(base, out);
            alpha = base[3] * style->alpha;
            break;
    }
    out[3] = alpha;
    return alpha > 0.0f;
}

void UI_CustomCrosshair_DrawSM(float cx, float cy, float zoom, const float* clip) {
    static chGeometry_t geo;
    chStyle_t style;
    vec4_t base, color;
    smRect_t clipRect;
    float px = (float)floor(cx * smScale), py = (float)floor(smTop + cy * smScale);
    int pass, i;

    ST_CrosshairBuild((float)uiInfo.uiDC.glconfig.vidWidth / CH_REFERENCE_WIDTH, px + 0.5f, py + 0.5f, &geo, &style);
    if (style.shape <= CH_SHAPE_NONE) {
        return;
    }
    ST_CrosshairFillColor(base);
    if (clip) {
        clipRect = SM_R(clip[0], clip[1], clip[2], clip[3]);
    }
    for (pass = 0; pass < CH_NUM_PASSES; pass++) {
        if (!geo.count[pass] || !ST_CrosshairPassColor(pass, &style, base, color)) {
            continue;
        }
        for (i = 0; i < geo.count[pass]; i++) {
            const float* r = geo.rect[pass][i];
            float x = px + (r[0] - px) * zoom, y = py + (r[1] - py) * zoom;

            SM_Fill(x / smScale, (y - smTop) / smScale, r[2] * zoom / smScale, r[3] * zoom / smScale, color,
                    clip ? &clipRect : NULL);
        }
    }
}

void UI_CustomCrosshair_DrawPx(float cx, float cy, float unitScale) {
    static chGeometry_t geo;
    chStyle_t style;
    vec4_t base, color;
    int pass, i;

    ST_CrosshairBuild(unitScale, cx, cy, &geo, &style);
    if (style.shape <= CH_SHAPE_NONE) {
        return;
    }
    ST_CrosshairFillColor(base);
    for (pass = 0; pass < CH_NUM_PASSES; pass++) {
        if (!geo.count[pass] || !ST_CrosshairPassColor(pass, &style, base, color)) {
            continue;
        }
        trap_R_SetColor(color);
        for (i = 0; i < geo.count[pass]; i++) {
            const float* r = geo.rect[pass][i];

            trap_R_DrawStretchPic(r[0], r[1], r[2], r[3], 0, 0, 0, 0, uiInfo.uiDC.whiteShader);
        }
    }
    trap_R_SetColor(NULL);
}

static void ST_DrawCrosshairBox(const smRect_t* box, float zoom, const smRect_t* clip) {
    float cx = box->x + box->w * 0.5f, cy = box->y + box->h * 0.5f;
    float labelLine = SM_LineHeight(10.0f, 1.2f), labelBase;
    char label[64];
    int style = (int)trap_Cvar_VariableValue("cg_crosshairStyle");

    SM_Fill(box->x, box->y, box->w, box->h, strInput, clip);
    SM_Border(box->x, box->y, box->w, box->h, SM_LenBorder(1.0f), strBorder, clip);

    if (style == CH_STYLE_CUSTOM) {
        float clipf[4];

        clipf[0] = box->x;
        clipf[1] = box->y;
        clipf[2] = box->w;
        clipf[3] = box->h;
        UI_CustomCrosshair_DrawSM(cx, cy, zoom, clipf);
    } else {
        int n = (int)trap_Cvar_VariableValue("cg_drawCrosshair");
        float size = trap_Cvar_VariableValue("cg_crosshairSize") * ((float)uiInfo.uiDC.glconfig.vidWidth / 640.0f) /
                     smScale * zoom;
        vec4_t color;

        if (n > 0 && n % NUM_CROSSHAIRS != 0 && size > 0.0f) {
            ST_CrosshairPaletteColor(color);
            trap_R_SetColor(color);
            SM_Pic(cx - size * 0.5f, cy - size * 0.5f, size, size, uiInfo.uiDC.Assets.crosshairShader[n % NUM_CROSSHAIRS],
                   clip);
            trap_R_SetColor(NULL);
        }
    }

    Com_sprintf(label, sizeof(label), "%s %s", style == CH_STYLE_CUSTOM ? "CUSTOM" : "CLASSIC",
                zoom > 1.0f ? "4X" : "1:1");
    labelBase = SM_Baseline(FONT_SANS, 10, box->y + SM_Len(5.0f), labelLine);
    if (SM_TextInside(labelBase, 10, clip)) {
        SM_Label(box->x + SM_Len(8.0f), labelBase, 10, smSubtle, label, 1.2f);
    }
}

static void ST_DrawCrosshairPanel(float x, float y, float w, float h, const smRect_t* clip) {
    float gap = SM_Len(10.0f), boxW, boxH, startX;
    smRect_t boxes[2], vis;
    int k;

    vis = SM_R(x, y, w, h);
    if (!SM_Clip(&vis, clip)) {
        return;
    }
    SM_Fill(x, y, w, h, strSelect, clip);
    SM_Border(x, y, w, h, SM_LenBorder(1.0f), strBorder, clip);

    boxW = (w - 3.0f * gap) * 0.5f;
    if (boxW > SM_Len(340.0f)) {
        boxW = SM_Len(340.0f);
    }
    boxH = h - 2.0f * gap;
    startX = x + SM_Center(w, 2.0f * boxW + gap);
    boxes[0] = SM_R(startX, y + gap, boxW, boxH);
    boxes[1] = SM_R(startX + boxW + gap, y + gap, boxW, boxH);
    for (k = 0; k < 2; k++) {
        vis = boxes[k];
        if (SM_Clip(&vis, clip)) {
            ST_DrawCrosshairBox(&boxes[k], k ? 4.0f : 1.0f, clip);
        }
    }
}

static void ST_DrawBind(int i, float y, const smRect_t* clip) {
    float x = stLayout[i].x, w = stLayout[i].w, h = stLayout[i].h;
    float base = SM_Baseline(FONT_SANS, 15, y + STR_ROW_PAD, STR_TEXT_LINE);
    float nameW = SM_Percent(w - 2 * STR_ROW_PAD, 60.0f);
    float nameBase;
    char keys[128];
    int lines;

    ST_BindKeys(i, keys, sizeof(keys));
    SM_Fill(x, y, w, h, SM_Over(ST_HIT_BIND, i) ? strBindHover : stLayout[i].odd ? strRowOdd : strRowEven, clip);
    SM_Fill(x, y + h - 1.0f / smScale, w, 1.0f / smScale, strEdge, clip);
    lines = ST_WordSpaced(x + STR_ROW_PAD + nameW, base, keys, ST_BindWidth(i), clip, qtrue);
    nameBase = base + (lines - 1) * STR_TEXT_LINE;
    if (SM_TextInside(nameBase, 15, clip)) {
        SM_Text(x + STR_ROW_PAD, nameBase, FONT_SANS, 15, smText, stCvars[i].title,
                SM_Fit(FONT_SANS, 15, stCvars[i].title, nameW), qfalse);
    }
    SM_Hit(x, y, w, h, ST_HIT_BIND, i, clip);
}

static unsigned int ST_ParseHexColor(const char* s, unsigned int fallback) {
    unsigned int v = 0;
    int n = 0;

    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2;
    }
    for (; *s && n < 8; s++, n++) {
        int d;

        if (*s >= '0' && *s <= '9') {
            d = *s - '0';
        } else if (*s >= 'a' && *s <= 'f') {
            d = *s - 'a' + 10;
        } else if (*s >= 'A' && *s <= 'F') {
            d = *s - 'A' + 10;
        } else {
            return fallback;
        }
        v = (v << 4) | (unsigned int)d;
    }
    if (n == 6) {
        v = (v << 8) | 0xFFu;
    } else if (n != 8) {
        return fallback;
    }
    return v;
}

static void ST_DrawTeamPreview(int slot, float x, float y, float w, float h) {
    static const char* const models[2] = {"cg_forceTeamModel", "cg_forceEnemyModel"};
    static const char* const skins[2] = {"cg_forceTeamSkin", "cg_forceEnemySkin"};
    static const char* const head[2] = {"cg_teamHeadColor", "cg_enemyHeadColor"};
    static const char* const upper[2] = {"cg_teamUpperColor", "cg_enemyUpperColor"};
    static const char* const lower[2] = {"cg_teamLowerColor", "cg_enemyLowerColor"};
    char model[MAX_QPATH], skin[MAX_QPATH], composed[MAX_QPATH];
    playerInfo_t* pi = &st.preview[slot];
    char* slash;
    const char* hint;
    float hw;

    SM_Fill(x, y, w, h, smPanel, NULL);
    SM_Border(x, y, w, h, SM_LenBorder(1.0f), smBorder, NULL);

    trap_Cvar_VariableStringBuffer(models[slot], model, sizeof(model));
    trap_Cvar_VariableStringBuffer(skins[slot], skin, sizeof(skin));
    if (slot == 1 && trap_Cvar_VariableValue("cg_fullbright") != 0.0f) {
        Q_strncpyz(skin, "fb", sizeof(skin));
        if (!model[0]) {
            Q_strncpyz(model, "sarge", sizeof(model));
        }
    }
    if (!model[0] && !skin[0]) {
        const char* text = slot ? "Enemies keep their own model" : "Teammates keep their own model";

        SM_Centered(x + w * 0.5f, SM_Baseline(FONT_SANS, 14, y, h), 14, smSubtle, text, qfalse);
        return;
    }
    if (!model[0]) {
        Q_strncpyz(model, "sarge", sizeof(model));
    }
    slash = strchr(model, '/');
    if (slash) {
        *slash = '\0';
    }
    Com_sprintf(composed, sizeof(composed), "%s/%s", model, skin[0] ? skin : "default");

    if (Q_stricmp(composed, st.previewShown[slot])) {
        Q_strncpyz(st.previewShown[slot], composed, sizeof(st.previewShown[slot]));
        SM_BuildPlayer(pi, composed, st.previewYaw[slot], WP_MACHINEGUN);
    }
    SM_TurnPlayer(pi, st.previewYaw[slot]);
    pi->customColor = qtrue;
    pi->headColor = ST_ModelTint(head[slot]);
    pi->torsoColor = ST_ModelTint(upper[slot]);
    pi->legsColor = ST_ModelTint(lower[slot]);
    pi->outlineLevel = 0;
    pi->weaponBright = qfalse;
    if (slot == 1) {
        char col[32];

        pi->outlineLevel = (int)trap_Cvar_VariableValue("cg_enemyOutline");
        trap_Cvar_VariableStringBuffer("cg_enemyOutlineColor", col, sizeof(col));
        pi->outlineColor = ST_ParseHexColor(col, 0xFF3030FFu);
        pi->outlineEdge = trap_Cvar_VariableValue("cg_enemyOutlineEdge") != 0.0f;
        pi->weaponBright = ((int)trap_Cvar_VariableValue("cg_drawBrightWeapons") & (4 | 8)) != 0;
        pi->weaponOutlineLevel = (int)trap_Cvar_VariableValue("cg_brightWeaponsOutline");
        trap_Cvar_VariableStringBuffer("cg_brightWeaponsOutlineColor", col, sizeof(col));
        pi->weaponOutlineColor = ST_ParseHexColor(col, 0xFFFFFFFFu);
        pi->weaponOutlineEdge = trap_Cvar_VariableValue("cg_brightWeaponsOutlineEdge") != 0.0f;
    }

    SM_DrawPlayerIn(pi, x, y + 14, w, h - 44);

    hint = "Drag to turn";
    hw = SM_LabelWidth(10, hint, 1.4f);
    SM_Label(x + (w - hw) * 0.5f, SM_Baseline(FONT_SANS, 10, y + h - 30, 22), 10, smSubtle, hint, 1.4f);
    SM_Hit(x, y, w, h, ST_HIT_PREVIEW, slot, NULL);
}

typedef struct {
    const char* model;
    const char* name;
    const char* skins[ST_MAX_SKINS + 1];
} stModel_t;

static const stModel_t stModels[] = {
    {"anarki", "Anarki", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
    {"biker", "Biker",
     {"default", "red", "blue", "bright", "hossman", "slammer", "sport", "sport_blue", "sport_red", "stroggo"}},
    {"bitterman", "Bitterman", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
    {"bones", "Bones", {"default", "red", "blue", "bright", "bones", "sport", "sport_blue", "sport_red"}},
    {"crash", "Crash", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
    {"doom", "Doom", {"default", "red", "blue", "bright", "phobos", "sport", "sport_blue", "sport_red"}},
    {"grunt", "Grunt", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red", "stripe"}},
    {"hunter", "Hunter", {"default", "red", "blue", "bright", "harpy", "sport", "sport_blue", "sport_red"}},
    {"james", "James", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
    {"janet", "Janet", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
    {"keel", "Keel", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
    {"klesk", "Klesk", {"default", "red", "blue", "bright", "flisk", "sport", "sport_blue", "sport_red"}},
    {"lucy", "Lucy", {"default", "red", "blue", "bright", "angel", "sport", "sport_blue", "sport_red"}},
    {"major", "Major", {"default", "red", "blue", "bright", "daemia", "sport", "sport_blue", "sport_red"}},
    {"mynx", "Mynx", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
    {"orbb", "Orbb", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
    {"ranger", "Ranger", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red", "wrack"}},
    {"razor", "Razor", {"default", "red", "blue", "bright", "id", "patriot", "sport", "sport_blue", "sport_red"}},
    {"santa", "Santa", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
    {"sarge", "Sarge",
     {"default", "red", "blue", "bright", "krusade", "roderic", "sport", "sport_blue", "sport_red"}},
    {"slash", "Slash", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red", "yuriko"}},
    {"sorlag", "Sorlag", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
    {"tankjr", "Tank Jr.", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
    {"uriel", "Uriel", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red", "zael"}},
    {"visor", "Visor", {"default", "red", "blue", "bright", "gorre", "sport", "sport_blue", "sport_red"}},
    {"xaero", "Xaero", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
};

#define ST_NUM_MODELS ((int)ARRAY_LEN(stModels))
#define ST_DEFAULT_MODEL 19

static qhandle_t stIcons[ST_NUM_MODELS][ST_MAX_SKINS];

static qhandle_t ST_IconFor(int model, const char* skin) {
    int k;

    for (k = 0; k < ST_MAX_SKINS && stModels[model].skins[k]; k++) {
        if (!Q_stricmp(stModels[model].skins[k], skin)) {
            qhandle_t* h = &stIcons[model][k];

            if (!*h) {
                *h = trap_R_RegisterShaderNoMip(va("webui/img/models/icon/%s_%s.png", stModels[model].model, skin));
                if (!*h) {
                    *h = trap_R_RegisterShaderNoMip(va("models/players/%s/icon_%s", stModels[model].model, skin));
                }
                if (!*h) {
                    *h = -1;
                }
            }
            return *h > 0 ? *h : 0;
        }
    }
    return 0;
}

static int ST_ParseModel(const char* value, char* skin, int size) {
    char base[MAX_QPATH];
    const char* slash = strchr(value, '/');
    int len = slash ? (int)(slash - value) + 1 : (int)sizeof(base);
    int model = ST_DEFAULT_MODEL;
    int k;

    Q_strncpyz(base, value, len < (int)sizeof(base) ? len : (int)sizeof(base));
    for (k = 0; k < ST_NUM_MODELS; k++) {
        if (!Q_stricmp(stModels[k].model, base)) {
            model = k;
            break;
        }
    }
    skin[0] = '\0';
    if (slash) {
        for (k = 0; k < ST_MAX_SKINS && stModels[model].skins[k]; k++) {
            if (!Q_stricmp(stModels[model].skins[k], slash + 1)) {
                Q_strncpyz(skin, stModels[model].skins[k], size);
                break;
            }
        }
    }
    return model;
}

static int ST_SkinRowFor(int i) {
    const char* want = NULL;
    int k;

    if (!Q_stricmp(stCvars[i].cvar, "cg_forceteammodel")) {
        want = "cg_forceteamskin";
    } else if (!Q_stricmp(stCvars[i].cvar, "cg_forceenemymodel")) {
        want = "cg_forceenemyskin";
    }
    for (k = 0; want && k < ST_NUM_CVARS; k++) {
        if (stCvars[k].cvar && !Q_stricmp(stCvars[k].cvar, want)) {
            return k;
        }
    }
    return -1;
}

static int ST_PickSkinCount(void) {
    int k;

    if (st.pickSkinRow >= 0) {
        return stCvars[st.pickSkinRow].numOptions;
    }
    for (k = 0; k < ST_MAX_SKINS && stModels[st.pickModel].skins[k]; k++) {
    }
    return k;
}

static const char* ST_PickSkinValue(int k) {
    if (st.pickSkinRow >= 0) {
        return stCvars[st.pickSkinRow].options[k].value;
    }
    return stModels[st.pickModel].skins[k];
}

static void ST_OpenChooser(int i) {
    char skin[MAX_QPATH];
    int k;

    st.model = i;
    st.pickModel = ST_ParseModel(st.values[i], skin, sizeof(skin));
    st.pickSkinRow = stCvars[i].widget == ST_MODEL ? ST_SkinRowFor(i) : -1;
    st.pickSkin = 0;
    if (st.pickSkinRow >= 0 && st.values[st.pickSkinRow][0]) {
        Q_strncpyz(skin, st.values[st.pickSkinRow], sizeof(skin));
    }
    for (k = 0; k < ST_PickSkinCount(); k++) {
        if (skin[0] && !Q_stricmp(ST_PickSkinValue(k), skin)) {
            st.pickSkin = k;
            break;
        }
    }
    st.modelShown[0] = '\0';
}

static void ST_ConfirmChooser(void) {
    const char* model = stModels[st.pickModel].model;

    if (stCvars[st.model].widget == ST_MODELSKIN) {
        ST_Set(st.model, va("%s/%s", model, ST_PickSkinValue(st.pickSkin)));
    } else {
        ST_Set(st.model, model);
    }
    st.model = -1;
}

static void ST_DrawModelButton(int i, float x, float y, const smRect_t* clip) {
    const char* value = st.values[i][0] ? st.values[i] : "None";
    qboolean narrow = SM_Narrow();
    qboolean over = SM_Over(ST_HIT_MODEL, i) || st.model == i;
    float w = ST_ControlW(i), h = SM_Len(48.0f);
    float pad = SM_Len(narrow ? 1.1f : 5.5f);
    float tx = x + SM_Len(10.0f), base;
    int lead = SM_Px(SM_Len(38.0f));
    int ascent = SM_Px(SM_Ascent(FONT_SANS, 11)), descent = SM_Px(SM_Descent(FONT_SANS, 11));
    int above = (lead - ascent - descent) / 2 + ascent, below = lead - above;
    int iconH = 0, iconAbove = 0;
    qhandle_t icon = 0;
    char upper[64];

    if (st.values[i][0]) {
        char skin[MAX_QPATH];
        int model = ST_ParseModel(st.values[i], skin, sizeof(skin));

        icon = ST_IconFor(model, skin[0] ? skin : "default");
    }
    if (icon) {
        int box;

        iconH = SM_Px(SM_Len(narrow ? 24.0f : 48.0f));
        box = iconH + (narrow ? SM_Px(SM_Len(4.0f)) : 0);
        iconAbove = box / 2 + (int)floorf(SM_Px(11.0f) * 0.535f + 0.5f) / 2;
        above = MAX(above, iconAbove);
        below = MAX(below, box - iconAbove);
    }
    base = y + ((SM_Px(h) - above - below) / 2 + above) / smScale;

    SM_Fill(x, y, w, h, over ? strSelectHover : strSelect, clip);
    SM_Border(x, y, w, h, SM_LenBorder(1.0f), over ? strBorderHi : strBorder, clip);
    if (icon) {
        SM_Pic(tx, base - iconAbove / smScale, iconH / smScale, iconH / smScale, icon, clip);
        tx += iconH / smScale;
    } else {
        tx += pad;
    }
    tx += 2 * pad + SM_AdvanceBold(FONT_SANS, 11, " ", 1, qtrue) + SM_LetterSpacing(1.0f);
    Q_strncpyz(upper, value, sizeof(upper));
    Q_strupr(upper);
    if (SM_TextInside(base, 11, clip)) {
        SM_SpacedText(tx, base, FONT_SANS, 11, over ? strYellow : smText, upper, 1.0f, qtrue);
    }
    SM_Hit(x, y, w, h, ST_HIT_MODEL, i, clip);
}

static void ST_DrawChooserPreview(float x, float y, float w, float h) {
    const char* cvar = stCvars[st.model].cvar;
    const char* skin = ST_PickSkinValue(st.pickSkin);
    char composed[MAX_QPATH];

    Com_sprintf(composed, sizeof(composed), "%s/%s", stModels[st.pickModel].model, skin[0] ? skin : "default");
    if (Q_stricmp(composed, st.modelShown)) {
        Q_strncpyz(st.modelShown, composed, sizeof(st.modelShown));
        SM_BuildPlayer(&st.modelInfo, composed, 150, WP_MACHINEGUN);
    }
    st.modelInfo.customColor = qfalse;
    if (!Q_stricmp(cvar, "cg_forceteammodel")) {
        st.modelInfo.customColor = qtrue;
        st.modelInfo.headColor = ST_ModelTint("cg_teamHeadColor");
        st.modelInfo.torsoColor = ST_ModelTint("cg_teamUpperColor");
        st.modelInfo.legsColor = ST_ModelTint("cg_teamLowerColor");
    } else if (!Q_stricmp(cvar, "cg_forceenemymodel")) {
        st.modelInfo.customColor = qtrue;
        st.modelInfo.headColor = ST_ModelTint("cg_enemyHeadColor");
        st.modelInfo.torsoColor = ST_ModelTint("cg_enemyUpperColor");
        st.modelInfo.legsColor = ST_ModelTint("cg_enemyLowerColor");
    }
    SM_DrawPlayerIn(&st.modelInfo, x, y, w, h);
}

static smRect_t ST_DrawDialog(float height, float side, int panel) {
    static const vec4_t dim = {0.0f, 0.0f, 0.0f, 0.64f};
    float h = SM_Len(height);
    float top = SM_Percent(smBottom, 50.0f) - SM_Len(height * 0.5f);
    float x = SM_Percent(smVW, side);
    float w = (float)(SM_Px(smVW) - 2 * SM_Px(x)) / smScale;
    float pad = SM_Len(15.0f);
    float edge = SM_LenBorder(1.0f);

    SM_Fill(-smVW, -SM_VIEW_H, 3 * smVW, 3 * SM_VIEW_H, dim, NULL);
    SM_Hit(-smVW, -SM_VIEW_H, 3 * smVW, 3 * SM_VIEW_H, ST_HIT_BLOCK, 0, NULL);
    SM_Fill(x - edge, top - edge, w + 2 * edge, h + 2 * edge, strBorder, NULL);
    SM_Fill(x, top, w, h, strDialog, NULL);
    SM_Fill(x + edge, top + edge, w - 2 * edge, 1.0f / smScale, strEdge, NULL);
    SM_Hit(0, top, smVW, h, panel, 0, NULL);
    return SM_R(x + pad, top + pad, w - 2 * pad, h - 2 * pad);
}

static void ST_DrawActions(const smRect_t* c, int count, const char* const* labels, const int* hits) {
    float x = c->x + c->w;
    float y = c->y + c->h - SM_WEB_BUTTON_H;
    float space = SM_Advance(FONT_SANS, 15, " ", 1);
    int k;

    for (k = count - 1; k >= 0; k--) {
        float bw = SM_WebButtonWidth(labels[k]);

        x -= bw;
        SM_WebButton(x, y, bw, labels[k], qfalse, SM_Over(hits[k], 0), NULL);
        SM_Hit(x, y, bw, SM_WEB_BUTTON_H, hits[k], 0, NULL);
        x -= space;
    }
}

static void ST_DialogTitle(float x, float y, float w, const char* title, qboolean center) {
    float indent = SM_Len(6.4f);

    SM_SetSpacing(SM_SPACING_H1);
    if (center) {
        x += SM_Center(w - indent, SM_Advance(FONT_DEFAULT, 32, title, -1));
    }
    SM_Text(x + indent, SM_Baseline(FONT_DEFAULT, 32, y + SM_H1_PAD, SM_H1_LINE), FONT_DEFAULT, 32, smText, title, -1,
            qfalse);
    SM_SetSpacing(0);
}

static qhandle_t ST_BodyFor(const char* model, const char* skin) {
    char path[MAX_QPATH];
    char head[16];

    Com_sprintf(path, sizeof(path), "webui/img/models/body/%s_%s.png", model, skin);
    if (Q_stricmp(path, st.bodyShown)) {
        Q_strncpyz(st.bodyShown, path, sizeof(st.bodyShown));
        st.body = 0;
        st.bodyW = st.bodyH = 0;
        if (trap_WebPakExcerpt(path, "IHDR", head, sizeof(head)) >= 12) {
            const byte* b = (const byte*)head + 4;

            st.bodyW = (b[0] << 24) | (b[1] << 16) | (b[2] << 8) | b[3];
            st.bodyH = (b[4] << 24) | (b[5] << 16) | (b[6] << 8) | b[7];
            if (st.bodyW > 0 && st.bodyH > 0) {
                st.body = trap_R_RegisterShaderNoMip(path);
            }
        }
    }
    return st.body;
}

static float ST_DrawIcons(float x, float y, float w, int count, int selected, qboolean center, int model, int hit) {
    float icon = SM_Len(62.0f);
    float line = icon + SM_StrutBelow(15, STR_TEXT_LINE);
    float outline = SM_LenBorder(2.0f);
    float selX = 0, selY = 0;
    int perRow = SM_Px(w) / SM_Px(icon);
    int k;

    if (perRow < 1) {
        perRow = 1;
    }
    for (k = 0; k < count; k++) {
        int inRow = MIN(perRow, count - k / perRow * perRow);
        float rowX = center ? x + SM_Center(w, inRow * icon) : x;
        float cx = rowX + (k % perRow) * icon;
        float cy = y + (k / perRow) * line;
        qhandle_t pic;

        if (model < 0) {
            pic = ST_IconFor(k, "default");
        } else {
            const char* value = ST_PickSkinValue(k);

            pic = ST_IconFor(model, value[0] ? value : "default");
        }
        if (pic) {
            SM_Pic(cx, cy, icon, icon, pic, NULL);
        }
        if (k == selected) {
            selX = cx;
            selY = cy;
        }
        SM_Hit(cx, cy, icon, icon, hit, k, NULL);
    }
    if (selected >= 0 && selected < count) {
        SM_Border(selX - outline, selY - outline, icon + 2 * outline, icon + 2 * outline, outline, strYellow, NULL);
    }
    return count > 0 ? ((count + perRow - 1) / perRow) * line : 0;
}

static void ST_DrawModelChooser(void) {
    smRect_t c = ST_DrawDialog(600, 15, ST_HIT_MODELPANE);
    float listW = SM_Percent(c.w, 30.6666667f);
    float paneX = c.x + listW + SM_Percent(c.w, 4.0f);
    float paneW = SM_Percent(c.w, 65.3333333f);
    qboolean skins = stCvars[st.model].widget == ST_MODELSKIN;
    qboolean clear = stCvars[st.model].widget == ST_MODEL;
    const stModel_t* picked = &stModels[st.pickModel];
    float y = c.y + SM_TITLE_H;
    float bodyH = SM_Len(425.0f);
    const char* skin = "default";
    qhandle_t body;

    ST_DrawIcons(c.x, c.y, listW, ST_NUM_MODELS, st.pickModel, qtrue, -1, ST_HIT_MODELITEM);
    ST_DialogTitle(paneX, c.y, paneW, picked->name, qfalse);
    if (skins) {
        y += ST_DrawIcons(paneX, y, paneW, ST_PickSkinCount(), st.pickSkin, qfalse, st.pickModel, ST_HIT_SKINITEM);
        if (ST_PickSkinValue(st.pickSkin)[0]) {
            skin = ST_PickSkinValue(st.pickSkin);
        }
    }
    body = ST_BodyFor(picked->model, skin);
    if (body) {
        int hPx = SM_Px(bodyH);
        int wPx = (int)floorf((float)st.bodyW * hPx / st.bodyH + 0.5f);

        SM_Pic(paneX, y, wPx / smScale, hPx / smScale, body, NULL);
    } else {
        ST_DrawChooserPreview(paneX, y, paneW, bodyH);
    }

    {
        static const char* const labels[3] = {"Clear", "Cancel", "OK"};
        static const int hits[3] = {ST_HIT_MODELCLEAR, ST_HIT_MODELCANCEL, ST_HIT_MODELOK};

        ST_DrawActions(&c, clear ? 3 : 2, clear ? labels : labels + 1, clear ? hits : hits + 1);
    }
}

static int ST_OptionCount(int i);

static float ST_MenuLayout(int i, float w, float* cellW, float* cellH, int* perRow, float* view) {
    int widget = stCvars[i].widget, count = ST_OptionCount(i);
    float most = (widget == ST_SELECT || widget == ST_AUDIODEVICE) ? STR_MENU_H : SM_Len(300.0f);
    float strut = SM_StrutBelow(15, STR_TEXT_LINE);
    float full = 0;
    int pass;

    for (pass = 0; pass < 2; pass++) {
        float room = pass ? w - SM_Len(STR_BAR) : w;

        if (widget == ST_PALETTE) {
            *cellW = SM_Len(32.0f);
            *cellH = 2 * SM_Len(4.0f) + SM_Len(21.0f) + strut;
        } else if (widget == ST_CROSSHAIR) {
            *cellW = 2 * SM_Len(10.0f) + SM_Len(64.0f);
            *cellH = SM_Len(8.0f) + SM_Len(64.0f) + strut + SM_Len(8.0f);
        } else {
            *cellW = room;
            *cellH = STR_OPTION_H;
        }
        *perRow = MAX(1, SM_Px(room) / MAX(1, SM_Px(*cellW)));
        full = ((count + *perRow - 1) / *perRow) * *cellH;
        if (full <= most) {
            break;
        }
    }
    *view = MIN(full, most);
    return full;
}

static int ST_OptionCount(int i) {
    if (ST_IsRefreshCvar(&stCvars[i])) {
        return st.refreshCount > 1 ? st.refreshCount : stCvars[i].numOptions;
    }
    switch (stCvars[i].widget) {
        case ST_PALETTE:
            if (stCvars[i].cvar && (!Q_stricmp(stCvars[i].cvar, "color1") || !Q_stricmp(stCvars[i].cvar, "color2"))) {
                return 27;
            }
            return 26;
        case ST_CROSSHAIR:
            return NUM_CROSSHAIRS;
        case ST_AUDIODEVICE:
            return ST_AudioDeviceOptionCount();
        default:
            return stCvars[i].numOptions;
    }
}

static void ST_DrawDropdown(void) {
    const stCvar_t* cv = &stCvars[st.select];
    float x = st.selectControl.x, y = st.selectControl.y + st.selectControl.h - SM_LenBorder(1.0f);
    float w = st.selectControl.w;
    float cellW, cellH, view;
    int perRow;
    float full = ST_MenuLayout(st.select, w, &cellW, &cellH, &perRow, &view);
    float room = full > view ? w - SM_Len(STR_BAR) : w;
    float pad = SM_Len(4.0f);
    int count = ST_OptionCount(st.select);
    smRect_t box;
    int k;

    if (y + view > smBottom - 30) {
        y = st.selectControl.y - view + SM_LenBorder(1.0f);
    }
    if (st.selectScroll > full - view) {
        st.selectScroll = full - view;
    }
    if (st.selectScroll < 0) {
        st.selectScroll = 0;
    }
    box = SM_R(x, y, w, view);
    SM_Fill(x, y, w, view, strDialog, NULL);
    SM_Hit(x, y, w, view, ST_HIT_MENU, st.select, NULL);
    for (k = 0; k < count; k++) {
        int row = k / perRow, inRow = MIN(perRow, count - row * perRow);
        float ox = x + (k % perRow) * cellW +
                   ((cv->widget == ST_SELECT || cv->widget == ST_AUDIODEVICE) ? 0 : SM_Center(room, inRow * cellW));
        float oy = y + row * cellH - st.selectScroll;

        if (oy + cellH < y || oy > y + view) {
            continue;
        }
        if (SM_Over(ST_HIT_OPTION, k)) {
            st.selectFocus = k;
        }
        if (k == st.selectFocus) {
            SM_Fill(ox, oy, cellW, cellH, strOptionFocus, &box);
        }
        if (cv->widget == ST_PALETTE) {
            ST_DrawSwatch(ox + pad, oy + pad, cellW - 2 * pad, k + 1, &box);
        } else if (cv->widget == ST_CROSSHAIR) {
            if (k > 0) {
                SM_Pic(ox + SM_Len(10.0f), oy, SM_Len(64.0f), SM_Len(64.0f), uiInfo.uiDC.Assets.crosshairShader[k],
                       &box);
            }
        } else if (SM_TextInside(SM_Baseline(FONT_SANS, 15, oy + 8, 24), 15, &box)) {
            const char* label = ST_OptionLabel(st.select, k);

            if (k == st.selectFocus) {
                SM_Fill(ox, oy, SM_Len(2.0f), cellH, strYellow, &box);
            }
            SM_Text(x + 10, SM_Baseline(FONT_SANS, 15, oy + 8, 24), FONT_SANS, 15,
                    k == st.selectFocus ? strSelectValue : strOption, label, SM_Fit(FONT_SANS, 15, label, room - 20),
                    qfalse);
        }
        SM_Hit(ox, oy, cellW, cellH, ST_HIT_OPTION, k, &box);
    }
    SM_Border(x, y, w, view, SM_LenBorder(1.0f), strBorderHi, NULL);
    if (full > view) {
        float len = view * view / full;

        SM_Fill(x + room, y + st.selectScroll * (view - len) / (full - view), SM_Len(STR_BAR), len, strMenuThumb,
                NULL);
    }
}

static void ST_DrawRGBPicker(void) {
    smRect_t c = ST_DrawDialog(300, 30, ST_HIT_RGBPANEL);
    float leftW = SM_Percent(c.w, 65.3333333f);
    float margin = SM_Len(5.0f), h = SM_Len(32.0f);
    float border = SM_LenBorder(1.0f);
    float thumbW = SM_Len(16.0f);
    float y = c.y + SM_TITLE_H;
    int innerW = SM_Px(leftW) - 2 * SM_Px(border), innerH = SM_Px(h) - 2 * SM_Px(border);
    vec4_t color;
    int k;

    ST_DialogTitle(c.x, c.y, leftW, "Choose color", qfalse);
    for (k = 0; k < 3; k++) {
        vec4_t tint = {0, 0, 0, 1};
        float sy = y + margin;
        int tx = (int)(st.rgbPick[k] / 255.0f * (innerW - SM_Px(thumbW)));
        int ty = (innerH - SM_Px(h)) / 2;

        tint[k] = st.rgbPick[k] / 255.0f;
        st.rgbSlider[k] = SM_R(c.x, sy, leftW, h);
        SM_Fill(c.x, sy, leftW, h, tint, NULL);
        SM_Border(c.x, sy, leftW, h, border, strBorder, NULL);
        SM_Fill(c.x + border + tx / smScale, sy + border + ty / smScale, thumbW, h - 2 * border, strYellow, NULL);
        SM_Hit(c.x, sy, leftW, h, ST_HIT_RGBSLIDER, k, NULL);
        y += margin + h + SM_StrutBelow(15, STR_TEXT_LINE);
    }
    color[0] = st.rgbPick[0] / 255.0f;
    color[1] = st.rgbPick[1] / 255.0f;
    color[2] = st.rgbPick[2] / 255.0f;
    color[3] = 1.0f;
    SM_Fill(c.x + leftW + SM_Percent(c.w, 4.0f) - border, c.y + SM_Len(15.0f) - border, SM_Len(200.0f) + 2 * border,
            SM_Len(200.0f) + 2 * border, strBorder, NULL);
    SM_Fill(c.x + leftW + SM_Percent(c.w, 4.0f), c.y + SM_Len(15.0f), SM_Len(200.0f), SM_Len(200.0f), color, NULL);

    {
        static const char* const labels[2] = {"Cancel", "OK"};
        static const int hits[2] = {ST_HIT_RGBCANCEL, ST_HIT_RGBOK};

        ST_DrawActions(&c, 2, labels, hits);
    }
}

static void ST_DrawRow(int i, float y, const smRect_t* clip) {
    const stCvar_t* cv = &stCvars[i];
    float x = stLayout[i].x;
    float w = stLayout[i].w;
    float h = stLayout[i].h;
    float cx = ST_ControlX(i);
    float base = SM_Baseline(FONT_SANS, 15, y + STR_ROW_PAD + SM_Len(6.0f), STR_TEXT_LINE);
    smRect_t row = SM_R(x, y, w, h);
    qboolean hovered;

    if (cv->widget == ST_BREAK) {
        return;
    }
    if (cv->widget == ST_TEXT) {
        int starts[SM_MAX_LINES], lens[SM_MAX_LINES];
        int lines = SM_Wrap(FONT_SANS, 15, cv->title, w, starts, lens);
        int k;

        for (k = 0; k < lines; k++) {
            float tb = SM_Baseline(FONT_SANS, 15, y + k * STR_TEXT_LINE, STR_TEXT_LINE);

            if (SM_TextInside(tb, 15, clip)) {
                SM_TextRaw(x, tb, FONT_SANS, 15, smTextSoft, cv->title + starts[k], lens[k], qfalse);
            }
        }
        return;
    }
    if (cv->widget == ST_HEADING) {
        float lineH = SM_LineHeight(17.0f, 1.25f);
        float top = y + (h - lineH) * 0.5f;
        float hb = SM_Baseline(FONT_SANS, 17, top, lineH);

        if (SM_TextInside(hb, 17, clip)) {
            SM_Fill(x + STR_SECTION_PAD, top + SM_Len(2.0f), SM_Len(2.0f), lineH - SM_Len(4.0f), smPrimary, clip);
            SM_Text(x + STR_SECTION_PAD + SM_Len(10.0f), hb, FONT_SANS, 17, smTextSoft, cv->title,
                    SM_Fit(FONT_SANS, 17, cv->title, w - STR_SECTION_PAD - SM_Len(12.0f)), qtrue);
        }
        return;
    }
    if (cv->widget == ST_BIND) {
        ST_DrawBind(i, y, clip);
        return;
    }
    hovered = SM_In(&row, smMX, smMY) && SM_In(clip, smMX, smMY) && st.select < 0 && st.rgb < 0 &&
              st.model < 0 && st.drag < 0 && st.previewDrag < 0;
    if (hovered && cv->tip && cv->tip[0]) {
        stTipRow = i;
        stTipX = x;
        stTipY = y;
        stTipW = w;
        stTipRowH = h;
    }
    {
        float hf = SM_Hover(ST_HIT_ROW, i);
        vec4_t rowFill;

        ST_MixColor(rowFill, stLayout[i].odd ? strRowOdd : strRowEven, strRowHover, hf);
        SM_Fill(x, y, w, h, rowFill, clip);
        if (hf > 0.01f) {
            vec4_t accent = {smPrimary[0], smPrimary[1], smPrimary[2], 0.75f * hf};

            SM_Fill(x, y, SM_Len(2.0f), h, accent, clip);
        }
    }
    if (SM_TextInside(base, 15, clip)) {
        float tw = cx - x - STR_ROW_PAD - 10;

        SM_Text(x + STR_ROW_PAD, base, FONT_SANS, 15, smText, cv->title, SM_Fit(FONT_SANS, 15, cv->title, tw), qfalse);
        if (hovered && cv->widget != ST_CODE) {
            float after = x + STR_ROW_PAD + SM_Advance(FONT_SANS, 15, va("%s ", cv->title), -1);

            SM_Text(after, base, FONT_SANS, 15, SM_Over(ST_HIT_RESET, i) ? strLinkHover : strLink, "(Reset)", -1,
                    qfalse);
            SM_Hit(after, y + STR_ROW_PAD + SM_Len(6.0f), SM_Advance(FONT_SANS, 15, "(Reset)", -1), STR_TEXT_LINE,
                   ST_HIT_RESET, i, clip);
        }
    }
    SM_Hit(x, y, w, h, ST_HIT_ROW, i, clip);

    switch (cv->widget) {
        case ST_BOOL:
            ST_DrawBool(i, cx, y + STR_ROW_PAD, clip);
            break;
        case ST_SELECT:
        case ST_AUDIODEVICE:
            ST_DrawSelect(i, cx, y + STR_ROW_PAD, clip);
            break;
        case ST_RANGE:
            ST_DrawRange(i, cx, y + STR_ROW_PAD + SM_Len(9.0f), clip);
            break;
        case ST_INPUT:
            ST_DrawInput(i, cx, y + STR_ROW_PAD, clip);
            break;
        case ST_PALETTE:
            ST_DrawPalette(i, cx, y + STR_ROW_PAD, clip);
            break;
        case ST_RGB:
            ST_DrawRGB(i, cx, y + STR_ROW_PAD, clip);
            break;
        case ST_MODEL:
        case ST_MODELSKIN:
            ST_DrawModelButton(i, cx, y + STR_ROW_PAD, clip);
            break;
        case ST_CROSSHAIR:
            ST_DrawCrosshair(i, cx, y + STR_ROW_PAD, clip);
            break;
        case ST_CODE:
            ST_DrawCode(i, cx, y + STR_ROW_PAD, clip);
            break;
        default:
            break;
    }
}

static void ST_DrawScrollbar(float x) {
    float thumbH = st.view * st.view / st.content;
    float thumbY;

    if (thumbH < 28) {
        thumbH = 28;
    }
    thumbY = st.top + (st.view - thumbH) * st.scroll[st.tab] / (st.content - st.view);
    SM_Hit(x, st.top, STR_BAR, st.view, ST_HIT_TRACK, 0, NULL);
    SM_Fill(x + SM_Len(2.0f), st.top, SM_Len(3.0f), st.view, strSelect, NULL);
    SM_Fill(x + SM_Len(2.0f), thumbY, SM_Len(3.0f), thumbH,
            SM_Over(ST_HIT_THUMB, 0) || st.scrollDrag ? strThumbHover : strThumb, NULL);
    SM_Hit(x, thumbY, STR_BAR, thumbH, ST_HIT_THUMB, 0, NULL);
}

static void ST_DrawSideNav(float x, float y, float w, float h) {
    static const vec4_t activeBg = {0.080f, 0.105f, 0.140f, 0.52f};
    static const vec4_t hoverBg = {0.055f, 0.072f, 0.098f, 0.34f};
    float pad = SM_Len(4.0f);
    float rowY = y + SM_Len(126.0f);
    int activeGroup = ST_GroupForTab(st.tab);
    int g;

    SM_Text(x + SM_Len(4.0f), SM_Baseline(FONT_SANS, 10.0f, y, SM_Len(16.0f)), FONT_SANS, 10.0f, smPrimary,
            "SYSTEM // CONFIGURATION", -1, qtrue);
    SM_SetSpacing(SM_SPACING_H1);
    SM_Text(x, SM_Baseline(FONT_DEFAULT, 42.0f, y + SM_Len(22.0f), SM_Len(46.0f)), FONT_DEFAULT, 42.0f, smText,
            "Settings", -1, qtrue);
    SM_SetSpacing(0);
    SM_Fill(x + pad, y + SM_Len(84.0f), w - 2.0f * pad, SM_LenBorder(1.0f), strBorder, NULL);
    SM_Text(x + SM_Len(4.0f), SM_Baseline(FONT_SANS, 11.0f, y + SM_Len(94.0f), SM_Len(18.0f)), FONT_SANS, 11.0f,
            smMuted, st.fromIngame ? "Match menu // changes apply live" : "All changes apply immediately", -1, qfalse);

    for (g = 0; g < ST_NUM_GROUPS; g++) {
        qboolean on = (qboolean)(g == activeGroup);
        qboolean over = SM_Over(ST_HIT_GROUP, g);
        float hf = SM_Hover(ST_HIT_GROUP, g);
        float ry = rowY + g * (STR_GROUP_H + STR_GROUP_GAP);
        vec4_t labelColor;
        float accent;

        if (on || hf > 0.01f || over) {
            if (on) {
                SM_Fill(x, ry, w, STR_GROUP_H, activeBg, NULL);
            } else {
                vec4_t hoverFill = {hoverBg[0], hoverBg[1], hoverBg[2], hoverBg[3] * hf};

                if (hf > 0.01f) {
                    SM_Fill(x, ry, w, STR_GROUP_H, hoverFill, NULL);
                }
            }
        }
        stSideActive[g] = SM_Approach(stSideActive[g], on ? 1.0f : 0.0f, 14.0f);
        accent = stSideActive[g];
        if (accent > 0.01f) {
            vec4_t accentColor = {smPrimary[0], smPrimary[1], smPrimary[2], smPrimary[3] * accent};
            float barH = STR_GROUP_H * accent;

            SM_Fill(x, ry + (STR_GROUP_H - barH) * 0.5f, SM_Len(2.0f), barH, accentColor, NULL);
        }
        ST_MixColor(labelColor, smMuted, on ? smText : smTextSoft, on ? 1.0f : hf);
        SM_Text(x + SM_Len(18.0f), SM_Baseline(FONT_DEFAULT, 19.0f, ry, STR_GROUP_H), FONT_DEFAULT, 19.0f,
                labelColor, stGroups[g].label, -1, on);
        SM_Hit(x, ry, w, STR_GROUP_H, ST_HIT_GROUP, g, NULL);
    }

    SM_Fill(x + pad, y + h - SM_Len(58.0f), w - 2.0f * pad, SM_LenBorder(1.0f), strBorder, NULL);
    SM_Text(x + SM_Len(4.0f), SM_Baseline(FONT_SANS, 10.0f, y + h - SM_Len(48.0f), SM_Len(28.0f)), FONT_SANS, 10.0f,
            smSubtle, "ESC  BACK", -1, qtrue);
    SM_Text(x + w - SM_Len(4.0f) - SM_Advance(FONT_SANS, 10.0f, "SETTINGS", -1),
            SM_Baseline(FONT_SANS, 10.0f, y + h - SM_Len(48.0f), SM_Len(28.0f)), FONT_SANS, 10.0f, smSubtle,
            "SETTINGS", -1, qtrue);
}

static void ST_DrawHeaderButtons(float right, float y, const smRect_t* clip) {
    static const vec4_t accentHover = {0.58f, 0.82f, 1.0f, 1.0f};
    const char* action = ST_TabAction(st.tab);
    float doneW = SM_WebButtonWidth("Done");
    float doneX = right - doneW;
    float dx = doneX;
    qboolean over = SM_Over(ST_HIT_DONE, 0);
    float doneHf = SM_Hover(ST_HIT_DONE, 0);
    float actionHf = SM_Hover(ST_HIT_ACTION, 0);
    float base = SM_Baseline(FONT_SANS, 11, y, SM_WEB_BUTTON_H);
    float tw = SM_SpacedWidth(FONT_SANS, 11, "DONE", 1.0f, qtrue);
    vec4_t doneFill;

    (void)over;
    if (action) {
        float aw = SM_WebButtonWidth(action);
        float ax = doneX - SM_Len(10.0f) - aw;

        if (actionHf > 0.01f) {
            vec4_t glow = {smPrimary[0], smPrimary[1], smPrimary[2], 0.32f * actionHf};

            SM_Border(ax - SM_Len(2.0f), y - SM_Len(2.0f), aw + SM_Len(4.0f), SM_WEB_BUTTON_H + SM_Len(4.0f),
                      SM_LenBorder(1.0f), glow, clip);
        }
        SM_WebButton(ax, y, aw, action, qfalse, SM_Over(ST_HIT_ACTION, 0), clip);
        SM_Hit(ax, y, aw, SM_WEB_BUTTON_H, ST_HIT_ACTION, 0, clip);
    }
    if (doneHf > 0.01f) {
        vec4_t glow = {smPrimary[0], smPrimary[1], smPrimary[2], 0.32f * doneHf};

        SM_Border(dx - SM_Len(2.0f), y - SM_Len(2.0f), doneW + SM_Len(4.0f), SM_WEB_BUTTON_H + SM_Len(4.0f),
                  SM_LenBorder(1.0f), glow, clip);
    }
    ST_MixColor(doneFill, smPrimary, accentHover, doneHf);
    SM_Fill(dx, y, doneW, SM_WEB_BUTTON_H, doneFill, clip);
    if (SM_TextInside(base, 11, clip)) {
        SM_SpacedText(dx + SM_Center(doneW, tw), base, FONT_SANS, 11, smOnPrimary, "DONE", 1.0f, qtrue);
    }
    SM_Hit(dx, y, doneW, SM_WEB_BUTTON_H, ST_HIT_DONE, 0, clip);
}

static void ST_DrawPaneHeader(void) {
    static const vec4_t accentSoft = {0.49f, 0.75f, 1.0f, 0.80f};
    int group = ST_GroupForTab(st.tab);
    int shown = ST_GroupShownCount(group);
    float x = stPanelX + STR_PANE_PAD_X;
    float y = stPanelY + STR_PANE_PAD_Y;
    float right = stPanelX + stPanelW - STR_PANE_PAD_X;
    int i;

    SM_SpacedText(x, SM_Baseline(FONT_SANS, 10.0f, y, SM_Len(16.0f)), FONT_SANS, 10.0f, accentSoft, "SETTINGS", 1.4f,
                  qtrue);
    SM_SpacedText(x + SM_Len(86.0f), SM_Baseline(FONT_SANS, 10.0f, y, SM_Len(16.0f)), FONT_SANS, 10.0f, smSubtle,
                  "//", 1.0f, qfalse);
    SM_Text(x + SM_Len(112.0f), SM_Baseline(FONT_SANS, 10.0f, y, SM_Len(16.0f)), FONT_SANS, 10.0f, smMuted,
            ST_TabLabel(st.tab), SM_Fit(FONT_SANS, 10.0f, ST_TabLabel(st.tab), right - x - SM_Len(400.0f)), qfalse);
    SM_SetSpacing(SM_SPACING_H1);
    SM_Text(x, SM_Baseline(FONT_DEFAULT, 32.0f, y + SM_Len(20.0f), SM_Len(38.0f)), FONT_DEFAULT, 32.0f, smText,
            stGroups[group].label, -1, qtrue);
    SM_SetSpacing(0);
    ST_DrawHeaderButtons(right, y + SM_Len(14.0f), NULL);
    SM_Fill(x, y + SM_Len(64.0f), right - x, SM_LenBorder(1.0f), strBorder, NULL);
    SM_Fill(x, y + SM_Len(64.0f), SM_Len(42.0f), SM_LenBorder(2.0f), smPrimary, NULL);

    if (shown > 1) {
        float tx = x;
        float ty = stSubY;
        float th = SM_Len(30.0f);

        for (i = 0; i < (int)ARRAY_LEN(stGroups[group].tabs) && stGroups[group].tabs[i] >= 0; i++) {
            int tab = stGroups[group].tabs[i];
            const char* label;
            float tw, lw;

            if (!ST_TabShown(tab)) {
                continue;
            }
            label = ST_TabLabel(tab);
            lw = SM_Advance(FONT_SANS, 12.0f, label, -1);
            tw = lw + SM_Len(24.0f);
            {
                float tabHf = SM_Hover(ST_HIT_TAB, tab);
                vec4_t tabText;

                if (tab == st.tab) {
                    SM_Fill(tx, ty, tw, th, strSelectHover, NULL);
                    SM_Fill(tx, ty + th - SM_Len(2.0f), tw, SM_Len(2.0f), smPrimary, NULL);
                } else if (tabHf > 0.01f) {
                    vec4_t tabFill = {strHover[0], strHover[1], strHover[2], strHover[3] * tabHf};

                    SM_Fill(tx, ty, tw, th, tabFill, NULL);
                }
                ST_MixColor(tabText, smMuted, smTextSoft, tab == st.tab ? 1.0f : tabHf);
                SM_Text(tx + SM_Len(12.0f), SM_Baseline(FONT_SANS, 12.0f, ty, th), FONT_SANS, 12.0f,
                        tab == st.tab ? smText : tabText, label, -1, tab == st.tab);
            }
            SM_Hit(tx, ty, tw, th, ST_HIT_TAB, tab, NULL);
            tx += tw + SM_Len(6.0f);
        }
    }
}

static void ST_DrawTip(void) {
    int starts[SM_MAX_LINES], lens[SM_MAX_LINES];
    int lines, k;
    float pad = SM_Len(10.0f), edge = SM_LenBorder(1.0f);
    float x, y, w, h;
    const char* tip;

    if (stTipRow != stTipShownRow) {
        stTipShownRow = stTipRow;
        stTipSince = uiInfo.uiDC.realTime;
    }
    if (stTipRow < 0 || st.binding >= 0 || uiInfo.uiDC.realTime - stTipSince < 350) {
        return;
    }
    tip = stCvars[stTipRow].tip;
    w = stTipW;
    lines = SM_Wrap(FONT_SANS, 15, tip, w - 2 * pad, starts, lens);
    if (lines <= 0) {
        return;
    }
    h = lines * STR_TEXT_LINE + 2 * pad;
    x = stTipX;
    y = stTipY + stTipRowH + edge;
    if (y + h > smBottom - 10) {
        y = stTipY - h - edge;
    }
    SM_Fill(x - edge, y - edge, w + 2 * edge, h + 2 * edge, strBorder, NULL);
    SM_Fill(x, y, w, h, strDialog, NULL);
    SM_Fill(x, y, SM_Len(2.0f), h, smPrimary, NULL);
    for (k = 0; k < lines; k++) {
        float tb = SM_Baseline(FONT_SANS, 15, y + pad + k * STR_TEXT_LINE, STR_TEXT_LINE);

        SM_TextRaw(x + pad, tb, FONT_SANS, 15, smText, tip + starts[k], lens[k], qfalse);
    }
}

static void ST_DrawPage(void) {
    float frameX, frameY, frameW, frameH, bottom;
    float headerTop, scrollTop;
    smRect_t clip;
    int i;
    int group, shown;

    stTipRow = -1;

    if (st.fromIngame) {
        UI_Theme_Backdrop(qtrue);
    } else {
        UI_Home_Backdrop();
    }
    UI_Home_PageTop(HM_NAV_SETTINGS);
    if (!ST_TabShown(st.tab)) {
        st.tab = ST_TAB_BASIC;
    }

    frameX = UI_Home_Left();
    frameY = STR_FRAME_TOP;
    frameW = HM_CONTAINER_W;
    bottom = UI_Home_FrameBottom() - (UI_Home_InMatch() ? 38.0f : 0.0f);
    frameH = bottom - frameY;

    stPanelX = frameX + STR_SIDE_W + STR_SIDE_GAP;
    stPanelY = frameY;
    stPanelW = frameW - STR_SIDE_W - STR_SIDE_GAP;
    stPanelH = frameH;

    group = ST_GroupForTab(st.tab);
    shown = ST_GroupShownCount(group);
    headerTop = stPanelY + STR_PANE_PAD_Y;
    stSubY = headerTop + SM_Len(72.0f);
    scrollTop = headerTop + (shown > 1 ? SM_Len(110.0f) : SM_Len(80.0f));

    stViewX = stPanelX + STR_PANE_PAD_X;
    stViewY = scrollTop;
    stViewW = stPanelW - 2.0f * STR_PANE_PAD_X;
    stViewH = stPanelY + stPanelH - STR_PANE_PAD_Y - stViewY;
    st.left = stViewX;
    st.top = stViewY;
    st.view = stViewH;

    ST_Layout();
    st.listTop = stViewY;
    st.content = st.listBottom + 2.0f * STR_SECTION_PAD + SM_Len(8.0f);
    st.scroll[st.tab] = ST_ClampScroll(st.scroll[st.tab]);

    ST_DrawSideNav(frameX, frameY, STR_SIDE_W, frameH);
    UI_Theme_Panel(stPanelX, stPanelY, stPanelW, stPanelH, NULL);
    ST_DrawPaneHeader();

    clip = SM_R(stViewX, stViewY, stViewW, stViewH);
    if (st.crosshairPreviewRow >= 0) {
        int preview = st.crosshairPreviewRow;
        float previewY = ST_RowY(preview);
        float previewH = stLayout[preview].h;
        float previewTop = stViewY + STR_SECTION_PAD;

        ST_DrawCrosshairPanel(stLayout[preview].x, MAX(previewY, previewTop), stLayout[preview].w, previewH, &clip);
        if (previewY <= previewTop) {
            clip.y += STR_SECTION_PAD + previewH;
            clip.h -= STR_SECTION_PAD + previewH;
        }
    }

    for (i = 0; i < ST_NUM_CVARS; i++) {
        float ry;

        if (i == st.crosshairPreviewRow || !ST_InTab(i)) {
            continue;
        }
        ry = ST_RowY(i);
        if (ry + stLayout[i].h <= clip.y || ry >= clip.y + clip.h) {
            continue;
        }
        ST_DrawRow(i, ry, &clip);
    }

    if (st.tab == ST_TAB_TEAM) {
        int k;

        for (k = 0; k < 2; k++) {
            float my = st.listTop + stModelBox[k].y - st.scroll[st.tab];

            if (stModelBox[k].h <= 0 || my < clip.y - 1 || my + stModelBox[k].h > clip.y + clip.h + 1) {
                continue;
            }
            ST_DrawTeamPreview(k, stModelBox[k].x, my, stModelBox[k].w, stModelBox[k].h);
        }
    }

    if (st.content > st.view) {
        ST_DrawScrollbar(stViewX + stViewW - STR_BAR);
    }
}

static void ST_DrawBindDialog(void) {
    static const char* const notes[2] = {"ESC to exit", "BACKSPACE to unbind"};
    smRect_t c = ST_DrawDialog(300, 15, ST_HIT_BLOCK);
    float keyLine = SM_LineHeight(24, 1.25f), noteLine = SM_LineHeight(21.3333f, 1.6f);
    float y = c.y + SM_TITLE_H;
    float gap, width = 0, x;
    char keys[128];
    const char* p;
    int k;

    ST_DialogTitle(c.x, c.y, c.w, va("Press any key to bind %s", stCvars[st.binding].title), qtrue);
    ST_BindKeys(st.binding, keys, sizeof(keys));

    SM_SetSpacing(SM_SPACING_H1);
    gap = SM_Advance(FONT_SANS, 24, " ", 1) + SM_LetterSpacing(8.0f);
    for (p = keys; *p;) {
        const char* end = strchr(p, ' ');
        int len = end ? (int)(end - p) : (int)strlen(p);

        width += SM_Advance(FONT_SANS, 24, p, len) + (end ? gap : 0);
        p += len + (end ? 1 : 0);
    }
    x = c.x + SM_Center(c.w, width);
    for (p = keys; *p;) {
        const char* end = strchr(p, ' ');
        int len = end ? (int)(end - p) : (int)strlen(p);

        SM_Text(x, SM_Baseline(FONT_SANS, 24, y, keyLine), FONT_SANS, 24, strYellow, p, len, qfalse);
        x += SM_Advance(FONT_SANS, 24, p, len) + gap;
        p += len + (end ? 1 : 0);
    }
    SM_SetSpacing(0);
    y += keyLine + SM_Rem(20.0f);

    for (k = 0; k < 2; k++) {
        SM_Text(c.x + SM_Center(c.w, SM_Advance(FONT_SANS, 21.3333f, notes[k], -1)),
                SM_Baseline(FONT_SANS, 21.3333f, y, noteLine), FONT_SANS, 21.3333f, smTextSoft, notes[k], -1, qfalse);
        y += noteLine;
    }
}

static void ST_OpenSelect(int i) {
    const stCvar_t* cv = &stCvars[i];
    int k, chosen = -1;

    st.select = i;
    st.selectScroll = 0;
    if (cv->widget == ST_AUDIODEVICE) {
        ST_RefreshAudioDevices();
    }
    if (ST_IsRefreshCvar(cv)) {
        ST_RefreshDisplayRates();
    }
    if (cv->widget == ST_PALETTE) {
        chosen = atoi(st.values[i]) - 1;
    } else if (cv->widget == ST_CROSSHAIR) {
        chosen = atoi(st.values[i]);
    } else if (cv->widget == ST_AUDIODEVICE) {
        const char* value = st.values[i][0] ? st.values[i] : "default";
        int count = ST_AudioDeviceOptionCount();

        for (k = 0; k < count; k++) {
            if (!Q_stricmp(ST_OptionValue(i, k), value)) {
                chosen = k;
            }
        }
    } else {
        int count = ST_OptionCount(i);

        for (k = 0; k < count; k++) {
            if (!Q_stricmp(ST_OptionValue(i, k), st.values[i])) {
                chosen = k;
                break;
            }
        }
    }
    st.selectFocus = chosen >= 0 && chosen < ST_OptionCount(i) ? chosen : 0;
}

static void ST_DragRange(int i) {
    const stCvar_t* cv = &stCvars[i];
    float bx = ST_ControlX(i) + ST_ControlW(i) * 0.2f;
    float bw = ST_ControlW(i) * 0.8f;
    float frac = (smMX - bx - 1 - 8) / (bw - 2 - 16);
    char text[32];

    if (frac < 0) {
        frac = 0;
    } else if (frac > 1) {
        frac = 1;
    }
    ST_FormatStep(cv, ST_Snap(cv, cv->min + frac * (cv->max - cv->min)), text, sizeof(text));
    if (strcmp(text, st.values[i])) {
        ST_Set(i, text);
    }
}

static void ST_DragRGB(int channel) {
    const smRect_t* r = &st.rgbSlider[channel];
    float border = SM_LenBorder(1.0f), thumbW = SM_Len(16.0f);
    float frac = (smMX - r->x - border - thumbW * 0.5f) / (r->w - 2 * border - thumbW);

    if (frac < 0) {
        frac = 0;
    } else if (frac > 1) {
        frac = 1;
    }
    st.rgbPick[channel] = (int)(frac * 255.0f + 0.5f);
}

static void ST_Step(int i, int delta) {
    int shape = atoi(st.values[i]) + delta;
    char text[16];

    if (shape < 0) {
        shape = NUM_CROSSHAIRS - 1;
    } else if (shape >= NUM_CROSSHAIRS) {
        shape = 0;
    }
    Com_sprintf(text, sizeof(text), "%i", shape);
    ST_Set(i, text);
    uiInfo.currentCrosshair = shape;
}

static int ST_CaretInRun(const char* value, int from, int to, float mx) {
    float prev = 0, adv;
    int n;

    for (n = from; n < to; n++) {
        adv = SM_AdvanceRaw(FONT_SANS, 15, value + from, n + 1 - from, qfalse);
        if (mx < (prev + adv) * 0.5f) {
            return n;
        }
        prev = adv;
    }
    return to;
}

static int ST_CaretAt(int i, float textX, float textY) {
    const char* value = st.values[i];
    int starts[ST_INPUT_LINES], lens[ST_INPUT_LINES];
    int lines = ST_InputLines(i, starts, lens);
    int l = (int)floor((smMY - textY) / SM_NormalLine(FONT_SANS, 15));

    if (!ST_InputWraps(i)) {
        return ST_CaretInRun(value, st.edit == i ? st.editStart : 0, (int)strlen(value), smMX - textX);
    }
    if (l < 0) {
        l = 0;
    }
    if (l >= lines) {
        l = lines - 1;
    }
    return ST_CaretInRun(value, starts[l], starts[l] + lens[l], smMX - textX);
}

static qboolean ST_WordChar(char c) {
    return c != ' ' && c != ';' && c != '\0';
}

static int ST_WordStart(const char* value, int pos) {
    while (pos > 0 && !ST_WordChar(value[pos - 1])) {
        pos--;
    }
    while (pos > 0 && ST_WordChar(value[pos - 1])) {
        pos--;
    }
    return pos;
}

static int ST_WordEnd(const char* value, int pos) {
    while (value[pos] && !ST_WordChar(value[pos])) {
        pos++;
    }
    while (ST_WordChar(value[pos])) {
        pos++;
    }
    return pos;
}

static void ST_EditPress(int i, float textX, float textY) {
    const char* value = st.values[i];
    int pos = ST_CaretAt(i, textX, textY);
    int now = uiInfo.uiDC.realTime;

    if (now - st.editClickTime < ST_DOUBLE_CLICK && pos == st.editClickPos) {
        st.editClicks++;
    } else {
        st.editClicks = 1;
    }
    st.editClickTime = now;
    st.editClickPos = pos;
    st.editTime = now;
    if (st.editClicks == 2) {
        int a = pos;

        while (a > 0 && ST_WordChar(value[a - 1])) {
            a--;
        }
        st.editAnchor = a;
        st.editCursor = pos;
        while (ST_WordChar(value[st.editCursor])) {
            st.editCursor++;
        }
        return;
    }
    if (st.editClicks >= 3) {
        st.editAnchor = 0;
        st.editCursor = (int)strlen(value);
        return;
    }
    st.editCursor = pos;
    if (!trap_Key_IsDown(K_SHIFT)) {
        st.editAnchor = pos;
    }
    st.editDrag = qtrue;
}

static void ST_ClosePopups(void) {
    st.select = -1;
    st.rgb = -1;
    st.edit = -1;
    st.binding = -1;
}

static void ST_Click(void) {
    const smHit_t* hit = SM_HitAt(smMX, smMY);
    int type = hit ? hit->type : ST_HIT_NONE;
    int index = hit ? hit->index : 0;

    if (st.model >= 0) {
        switch (type) {
            case ST_HIT_MODELITEM:
                if (st.pickSkinRow < 0) {
                    st.pickSkin = 0;
                }
                st.pickModel = index;
                break;
            case ST_HIT_SKINITEM:
                st.pickSkin = index;
                break;
            case ST_HIT_MODELOK:
                ST_ConfirmChooser();
                break;
            case ST_HIT_MODELCLEAR:
                ST_Set(st.model, "");
                st.model = -1;
                break;
            case ST_HIT_MODELPANE:
                break;
            default:
                st.model = -1;
                break;
        }
        return;
    }

    if (st.select >= 0) {
        if (type == ST_HIT_OPTION) {
            if (stCvars[st.select].widget == ST_CROSSHAIR) {
                ST_Set(st.select, va("%i", index));
            } else if (stCvars[st.select].widget == ST_PALETTE) {
                ST_Set(st.select, va("%i", index + 1));
            } else if (stCvars[st.select].widget == ST_AUDIODEVICE) {
                if (index >= 0 && index < ST_AudioDeviceOptionCount()) {
                    ST_Set(st.select, ST_OptionValue(st.select, index));
                }
            } else if (ST_IsRefreshCvar(&stCvars[st.select])) {
                if (index >= 0 && index < ST_OptionCount(st.select)) {
                    ST_Set(st.select, ST_OptionValue(st.select, index));
                }
            } else if (index >= 0 && index < stCvars[st.select].numOptions) {
                ST_Set(st.select, stCvars[st.select].options[index].value);
            }
            st.select = -1;
            return;
        }
        if (type == ST_HIT_MENU) {
            return;
        }
        if (type == ST_HIT_SELECT && index == st.select) {
            st.select = -1;
            return;
        }
        st.select = -1;
    }
    if (st.rgb >= 0) {
        if (type == ST_HIT_RGBSLIDER) {
            st.rgbDrag = index;
            ST_DragRGB(index);
            return;
        }
        if (type == ST_HIT_RGBPANEL) {
            return;
        }
        if (type == ST_HIT_RGBOK) {
            ST_SetRGB(st.rgb, st.rgbPick);
        }
        st.rgb = -1;
        return;
    }
    if (st.edit >= 0 && !(type == ST_HIT_INPUT && index == st.edit)) {
        ST_Set(st.edit, st.values[st.edit]);
        st.edit = -1;
    }
    if (st.binding >= 0) {
        st.binding = -1;
    }

    if (!st.fromIngame && UI_Home_NavClick()) {
        return;
    }
    if (st.fromIngame && UI_Home_NavClick()) {
        return;
    }

    switch (type) {
        case ST_HIT_TAB:
            st.tab = index;
            ST_ClosePopups();
            break;
        case ST_HIT_GROUP:
            if (ST_GroupForTab(st.tab) != index) {
                st.tab = ST_GroupFirstShown(index);
            }
            ST_ClosePopups();
            break;
        case ST_HIT_ACTION:
            ST_DoTabAction(st.tab);
            break;
        case ST_HIT_DONE:
            UI_Settings_Close();
            break;
        case ST_HIT_SELECT:
            ST_OpenSelect(index);
            break;
        case ST_HIT_BOOL:
            ST_Set(index, atoi(st.values[index]) ? "0" : "1");
            break;
        case ST_HIT_CODECOPY:
            trap_Cmd_ExecuteText(EXEC_APPEND, "crosshair_code\n");
            break;
        case ST_HIT_CODEPASTE:
            trap_Cmd_ExecuteText(EXEC_APPEND, "crosshair_apply\n");
            break;
        case ST_HIT_RANGE:
            st.drag = index;
            ST_DragRange(index);
            break;
        case ST_HIT_INPUT:
            if (st.edit != index) {
                st.edit = index;
                st.editStart = 0;
                st.editClicks = 0;
                st.editClickTime = 0;
                st.editAnchor = 0;
            }
            ST_EditPress(index, hit->r.x + SM_LenBorder(1.0f) + SM_Len(8.0f) + 1.0f / smScale,
                         hit->r.y + SM_LenBorder(1.0f) + SM_Len(8.0f));
            break;
        case ST_HIT_RESET:
            if (stCvars[index].cvar) {
                if (!Q_stricmp(stCvars[index].cvar, "r_videoPreset")) {
                    ST_ApplyVideoPreset(0);
                } else {
                    trap_Cvar_Reset(stCvars[index].cvar);
                    ST_ReadAll();
                    ST_ReadVideoPresetRow();
                }
            }
            break;
        case ST_HIT_RGB:
            st.rgb = index;
            ST_ParseRGB(st.values[index], st.rgbPick);
            break;
        case ST_HIT_MODEL:
            ST_OpenChooser(index);
            break;
        case ST_HIT_PREV:
            ST_Step(index, -1);
            break;
        case ST_HIT_NEXT:
            ST_Step(index, 1);
            break;
        case ST_HIT_BIND:
            st.binding = index;
            break;
        case ST_HIT_PREVIEW:
            st.previewDrag = index;
            st.previewGrab = smMX;
            break;
        case ST_HIT_THUMB:
            st.scrollDrag = qtrue;
            st.scrollGrab = smMY;
            break;
        default:
            break;
    }
}

static void ST_Wheel(float amount) {
    if (st.model >= 0) {
        return;
    }
    if (st.select >= 0) {
        float cellW, cellH, view;
        int perRow;

        ST_MenuLayout(st.select, st.selectControl.w, &cellW, &cellH, &perRow, &view);
        st.selectScroll += amount > 0 ? 2 * cellH : -2 * cellH;
        return;
    }
    if (st.rgb >= 0) {
        return;
    }
    st.scroll[st.tab] = ST_ClampScroll(st.scroll[st.tab] + amount);
}

static void ST_Bind(int i, int key) {
    const char* command = stCvars[i].cvar;
    int k;

    if (key == K_BACKSPACE) {
        for (k = 0; k < K_LAST_KEY; k++) {
            char buf[MAX_STRING_CHARS];

            trap_Key_GetBindingBuf(k, buf, sizeof(buf));
            if (buf[0] && !Q_stricmp(buf, command)) {
                trap_Key_SetBinding(k, "");
            }
        }
    } else {
        trap_Key_SetBinding(key, command);
    }
    ST_Read(i);
}

static qboolean ST_EditMarked(void) {
    return st.editAnchor != st.editCursor;
}

static void ST_EditDeleteMarked(void) {
    char* buffer = st.values[st.edit];
    int a = MIN(st.editAnchor, st.editCursor), b = MAX(st.editAnchor, st.editCursor);

    memmove(buffer + a, buffer + b, strlen(buffer + b) + 1);
    st.editCursor = a;
    st.editAnchor = a;
}

static void ST_EditCopy(void) {
    char text[ST_MAX_INPUT + 1];
    int a = MIN(st.editAnchor, st.editCursor), b = MAX(st.editAnchor, st.editCursor);
    int n = MIN(b - a, ST_MAX_INPUT);

    if (n <= 0) {
        return;
    }
    memcpy(text, st.values[st.edit] + a, n);
    text[n] = '\0';
    trap_SetClipboardData(text);
}

static void ST_EditMove(int pos) {
    st.editCursor = pos;
    if (!trap_Key_IsDown(K_SHIFT)) {
        st.editAnchor = pos;
    }
}

static void ST_EditMoveLine(int dir) {
    const char* value = st.values[st.edit];
    int starts[ST_INPUT_LINES], lens[ST_INPUT_LINES];
    int lines = ST_InputLines(st.edit, starts, lens);
    int l = lines - 1;
    float mx;
    int k;

    for (k = 0; k < lines - 1; k++) {
        if (st.editCursor < starts[k + 1]) {
            l = k;
            break;
        }
    }
    if (l + dir < 0 || l + dir >= lines) {
        return;
    }
    mx = SM_AdvanceRaw(FONT_SANS, 15, value + starts[l], st.editCursor - starts[l], qfalse);
    l += dir;
    ST_EditMove(ST_CaretInRun(value, starts[l], starts[l] + lens[l], mx));
}

static void ST_Paste(void) {
    char clip[1024];
    char* buffer = st.values[st.edit];
    int len, room;
    int i, n = 0;

    if (ST_EditMarked()) {
        ST_EditDeleteMarked();
    }
    len = (int)strlen(buffer);
    room = MIN(ST_MAX_INPUT, (int)sizeof(st.values[0]) - 1) - len;
    trap_GetClipboardData(clip, sizeof(clip));
    for (i = 0; clip[i] && n < room; i++) {
        if ((unsigned char)clip[i] >= ' ') {
            clip[n++] = clip[i];
        }
    }
    if (n <= 0) {
        return;
    }
    memmove(buffer + st.editCursor + n, buffer + st.editCursor, len - st.editCursor + 1);
    memcpy(buffer + st.editCursor, clip, n);
    st.editCursor += n;
    st.editAnchor = st.editCursor;
}

static void ST_EditNext(int dir) {
    int i;

    ST_Set(st.edit, st.values[st.edit]);
    for (i = st.edit + dir; i >= 0 && i < ST_NUM_CVARS; i += dir) {
        if (ST_InTab(i) && stCvars[i].widget == ST_INPUT) {
            st.edit = i;
            st.editAnchor = 0;
            st.editCursor = (int)strlen(st.values[i]);
            st.editStart = 0;
            return;
        }
    }
    st.edit = -1;
}

static qboolean ST_EditKey(int key) {
    char* buffer = st.values[st.edit];
    int len = (int)strlen(buffer);

    st.editTime = uiInfo.uiDC.realTime;
    if (key & K_CHAR_FLAG) {
        int c = key & ~K_CHAR_FLAG;

        if (c == 'v' - 'a' + 1) {
            ST_Paste();
            return qtrue;
        }
        if (c == 'a' - 'a' + 1) {
            st.editAnchor = 0;
            st.editCursor = len;
            return qtrue;
        }
        if (c == 'c' - 'a' + 1) {
            ST_EditCopy();
            return qtrue;
        }
        if (c == 'x' - 'a' + 1) {
            ST_EditCopy();
            ST_EditDeleteMarked();
            return qtrue;
        }
        if (c == 'h' - 'a' + 1) {
            if (ST_EditMarked()) {
                ST_EditDeleteMarked();
            } else if (st.editCursor > 0) {
                memmove(buffer + st.editCursor - 1, buffer + st.editCursor, len - st.editCursor + 1);
                st.editCursor--;
                st.editAnchor = st.editCursor;
            }
            return qtrue;
        }
        if (c < 32) {
            return qtrue;
        }
        if (ST_EditMarked()) {
            ST_EditDeleteMarked();
            len = (int)strlen(buffer);
        }
        if (len >= ST_MAX_INPUT || len >= (int)sizeof(st.values[0]) - 1) {
            return qtrue;
        }
        memmove(buffer + st.editCursor + 1, buffer + st.editCursor, len - st.editCursor + 1);
        buffer[st.editCursor++] = (char)c;
        st.editAnchor = st.editCursor;
        return qtrue;
    }
    switch (key) {
        case K_BACKSPACE:
            return qtrue;
        case K_DEL:
            if (ST_EditMarked()) {
                ST_EditDeleteMarked();
            } else if (st.editCursor < len) {
                memmove(buffer + st.editCursor, buffer + st.editCursor + 1, len - st.editCursor);
            }
            return qtrue;
        case K_LEFTARROW:
            if (trap_Key_IsDown(K_CTRL)) {
                ST_EditMove(ST_WordStart(buffer, st.editCursor));
            } else if (ST_EditMarked() && !trap_Key_IsDown(K_SHIFT)) {
                ST_EditMove(MIN(st.editAnchor, st.editCursor));
            } else if (st.editCursor > 0) {
                ST_EditMove(st.editCursor - 1);
            }
            return qtrue;
        case K_RIGHTARROW:
            if (trap_Key_IsDown(K_CTRL)) {
                ST_EditMove(ST_WordEnd(buffer, st.editCursor));
            } else if (ST_EditMarked() && !trap_Key_IsDown(K_SHIFT)) {
                ST_EditMove(MAX(st.editAnchor, st.editCursor));
            } else if (st.editCursor < len) {
                ST_EditMove(st.editCursor + 1);
            }
            return qtrue;
        case K_UPARROW:
            ST_EditMoveLine(-1);
            return qtrue;
        case K_DOWNARROW:
            ST_EditMoveLine(1);
            return qtrue;
        case K_HOME:
            ST_EditMove(0);
            return qtrue;
        case K_END:
            ST_EditMove(len);
            return qtrue;
        case K_INS:
            if (trap_Key_IsDown(K_SHIFT)) {
                ST_Paste();
            }
            return qtrue;
        case K_TAB:
            ST_EditNext(trap_Key_IsDown(K_SHIFT) ? -1 : 1);
            return qtrue;
        case K_ENTER:
        case K_KP_ENTER:
        case K_ESCAPE:
            ST_Set(st.edit, buffer);
            st.edit = -1;
            return qtrue;
        default:
            return qfalse;
    }
}

void UI_Settings_Open(void) {
    menuDef_t* menu;
    itemDef_t* item;

    if (!st.loaded) {
        st.tab = ST_TAB_GAME;
        st.previewYaw[0] = 150;
        st.previewYaw[1] = 210;
        st.loaded = qtrue;
    }
    menu = Menus_FindByName("settings_ingame");
    st.fromIngame = menu && (menu->window.flags & WINDOW_VISIBLE);
    ST_ClosePopups();
    st.drag = -1;
    st.rgbDrag = -1;
    st.model = -1;
    st.previewDrag = -1;
    st.scrollDrag = qfalse;
    ST_RefreshAudioDevices();
    ST_RefreshDisplayRates();
    ST_ReadAll();

    if (!st.fromIngame) {
        menu = Menus_FindByName("settings");
    }
    item = menu ? Menu_FindItemByName(menu, "settings") : NULL;
    if (item) {
        item->window.flags |= WINDOW_HASFOCUS;
    }
}

void UI_Settings_Paint(void) {
    qboolean held;

    SM_BeginFrame();
    SM_SetLook(SM_LOOK_RETAIL);
    if (!st.loaded) {
        UI_Settings_Open();
    }

    held = trap_Key_IsDown(K_MOUSE1);
    if (st.editDrag) {
        if (held && st.edit >= 0) {
            st.editCursor = ST_CaretAt(st.edit, st.editX, st.editY);
            st.editTime = uiInfo.uiDC.realTime;
        } else {
            st.editDrag = qfalse;
        }
    }
    if (st.drag >= 0) {
        if (held) {
            ST_DragRange(st.drag);
        } else {
            st.drag = -1;
        }
    }
    if (st.rgbDrag >= 0) {
        if (held && st.rgb >= 0) {
            ST_DragRGB(st.rgbDrag);
        } else {
            st.rgbDrag = -1;
        }
    }
    if (st.previewDrag >= 0) {
        if (held) {
            st.previewYaw[st.previewDrag] += (smMX - st.previewGrab) * 0.9f;
            st.previewGrab = smMX;
        } else {
            st.previewDrag = -1;
        }
    }
    if (st.scrollDrag) {
        if (!held) {
            st.scrollDrag = qfalse;
        } else if (st.content > st.view) {
            float thumbH = st.view * st.view / st.content;

            if (thumbH < 28) {
                thumbH = 28;
            }
            st.scroll[st.tab] = ST_ClampScroll(st.scroll[st.tab] +
                                               (smMY - st.scrollGrab) * (st.content - st.view) / (st.view - thumbH));
            st.scrollGrab = smMY;
        }
    }
    if (st.edit < 0 && st.binding < 0 && st.drag < 0 && st.rgbDrag < 0) {
        ST_ReadAll();
    }

    ST_DrawPage();
    ST_DrawTip();
    if (st.select >= 0) {
        ST_DrawDropdown();
    }
    if (st.binding >= 0) {
        ST_DrawBindDialog();
    }
    if (st.rgb >= 0) {
        ST_DrawRGBPicker();
    }
    if (st.model >= 0) {
        ST_DrawModelChooser();
    }
    SM_SetLook(SM_LOOK_RETAIL);
    UI_Home_Banner();
    SM_EndFrame();
}

qboolean UI_Settings_HandleKey(int key) {
    if (st.binding >= 0) {
        if (key == K_ESCAPE) {
            st.binding = -1;
            return qtrue;
        }
        if (!(key & K_CHAR_FLAG)) {
            ST_Bind(st.binding, key);
            st.binding = -1;
        }
        return qtrue;
    }
    if (st.edit >= 0 && ST_EditKey(key)) {
        return qtrue;
    }
    if (key & K_CHAR_FLAG) {
        return qtrue;
    }
    switch (key) {
        case K_MOUSE1:
            ST_Click();
            return qtrue;
        case K_MWHEELUP:
            ST_Wheel(-120);
            return qtrue;
        case K_MWHEELDOWN:
            ST_Wheel(120);
            return qtrue;
        case K_ENTER:
        case K_KP_ENTER:
            if (st.model >= 0) {
                ST_ConfirmChooser();
                return qtrue;
            }
            if (st.rgb >= 0) {
                ST_SetRGB(st.rgb, st.rgbPick);
                st.rgb = -1;
                return qtrue;
            }
            return qfalse;
        case K_ESCAPE:
            if (st.model >= 0) {
                st.model = -1;
                return qtrue;
            }
            if (st.rgb >= 0 || st.select >= 0) {
                st.rgb = -1;
                st.select = -1;
                return qtrue;
            }
            return qfalse;
        default:
            return qfalse;
    }
}

void UI_Settings_Close(void) {
    qboolean fromIngame = st.fromIngame;

    if (st.edit >= 0) {
        ST_Set(st.edit, st.values[st.edit]);
        st.edit = -1;
    }
    Menus_CloseByName("settings");
    Menus_CloseByName("settings_ingame");
    st.fromIngame = qfalse;
    if (fromIngame) {
        Menus_ActivateByName("ingame");
        Menus_ActivateByName("ingame_about");
    } else {
        Menus_CloseAll();
        Menus_ActivateByName("main");
    }
}
