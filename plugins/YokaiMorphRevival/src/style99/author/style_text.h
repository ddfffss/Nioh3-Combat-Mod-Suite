#pragma once
#include "style_lang.h"

static const char* StyleName(const char* en) {
    static const struct { const char *en, *zh; } names[] = {
        {"Hits", "命中"},
        {"Slow / Startup Bonus", "慢招起手加成"},
        {"Counters", "反击"},
        {"Blocked Hits", "攻击被防御"},
        {"I-Frame Dodges", "无敌帧闪避"},
        {"Deflects", "弹反"},
        {"Displacements", "化劲"},
        {"Ki Pulses", "残心"},
        {"Martial Arts", "武技"},
        {"Ninjutsu", "忍术"},
        {"Soul Cores", "魂核"},
        {"Guardian Spirit", "守护灵"},
        {"Weapon Switches", "切换武器"},
        {"Style Switches", "切换战斗风格"},
        {"Burst Breaks", "击破大招"},
        {"Combo Milestones", "连击奖励"},
        {"Variety Milestones", "招式多样性奖励"},
        {"Flux", "流转"},
        {"Grapples", "近身刺击"},
        {"Block Counters", "防御反击"},
        {"Realms Purified", "祓除常世"},
        {"Jump Dodges", "跳跃闪避"},
        {"Gap Closers", "突进"},
        {"Juggle Combos", "浮空连击"},
        {"Last-Second Dodges", "极限闪避"},
        {"Perfect Evades", "完美闪避"},
        {"Arts Proficiency Bonus", "技研磨加成"},
        {"Versatility Bonus", "多才多艺加成"},
        {"Meter Drain", "自然衰减"},
        {"Hits Taken", "受击"},
        {"Repetition", "重复招式"},
        {"Burst Break!", "击破大招！"},
        {"Perfect Evade!", "完美闪避！"},
        {"Counter!", "反击！"},
        {"Perfect Ki", "完美残心"},
        {"Ki Pulse", "残心"},
        {"Last-Second Dodge!", "极限闪避！"},
        {"I-Frame Dodge!", "无敌帧闪避！"},
        {"Jump Dodge!", "跳跃闪避！"},
        {"Air x2!", "空中二连！"},
        {"Gap Closer!", "突进！"},
        {"Juggle Combo!", "浮空连击！"},
        {"Deflect!", "弹反！"},
        {"Blocked", "被防御"},
        {"Block Counter!", "防御反击！"},
        {"Displacement!", "化劲！"},
        {"Displacement x3!", "化劲三连！"},
        {"Grapple!", "近身刺击！"},
        {"Purify!", "祓除！"},
        {"Soul Core", "魂核"},
        {"Style Switch", "切换风格"},
        {"Weapon Switch", "切换武器"},
        {"Martial Art", "武技"},
        {"Flux 2!", "流转二！"},
        {"Flux!", "流转！"},
        {"Repetitive!", "重复招式！"},
        {"Different Moves", "招式种类"},
        {"Burst Counters", "大招反击"},
        {"Flux 1", "流转一"},
        {"Flux 2", "流转二"},
        {"Hits Landed", "命中次数"},
        {"Best Combo", "最高连击"},
        {"Crouch Cancels", "蹲伏取消"},
        {"Inputs", "输入次数"},
        {"APM", "每分钟操作"},
        {"Arts Proficiency", "技研磨"},
        {"Longest Arts Proficiency Chain", "技研磨最长持续时间"},
        {"Total Arts Proficiency Time", "技研磨累计时间"},
        {"Final Points", "最终点数"},
        {"POINTS BREAKDOWN", "得分明细"},
        {"Earned", "获得点数"},
        {"Lost", "扣除点数"},
        {"Final Score", "最终得分"},
        {"Points Lost To", "扣分原因"},
    };
    if (StyleFace())
        for (size_t i = 0; i < sizeof names / sizeof names[0]; ++i)
            if (!strcmp(en, names[i].en)) return names[i].zh;
    return en;
}

// Translate only after the pop-up queue has merged matching English labels.
static const char* StylePopup(const char* en, char* buf, size_t cap) {
    static const struct { const char *en, *zh; } prefix[] = {
        {"Defense Versatility! ", "防御多样性！ "},
        {"Arts Proficiency ", "技研磨 "}, {"Variety ", "多样性 "}
    };
    if (StyleFace()) for (int i = 0; i < 3; ++i) {
        size_t n = strlen(prefix[i].en);
        if (!strncmp(en, prefix[i].en, n)) {
            snprintf(buf, cap, "%s%s", prefix[i].zh, en + n);
            return buf;
        }
    }
    return StyleName(en);
}

static const char* StyleNote(const char* note, char* buf, size_t cap) {
    if (StyleFace() && note[0] == '#' && note[1] && !strncmp(note + 2, " best, build ", 13)) {
        snprintf(buf, cap, "第%c名  版本 %s", note[1], note + 15);
        return buf;
    }
    return note;
}

// Keep legacy ANSI text (including the old single-byte dash) on the original English path.
static void StyleExtent(HDC dc, const char* s, SIZE* size) {
    wchar_t w[512];
    int n = StyleFace() ? MultiByteToWideChar(CP_UTF8, 0, s, -1, w, 512) : 0;
    if (n) GetTextExtentPoint32W(dc, w, n - 1, size);
    else if (!StyleFace()) GetTextExtentPoint32A(dc, s, (int)strlen(s), size);
}
static void StyleDraw(HDC dc, const char* s, RECT* r, UINT flags) {
    wchar_t w[512];
    if (!StyleFace()) DrawTextA(dc, s, -1, r, flags);
    else if (MultiByteToWideChar(CP_UTF8, 0, s, -1, w, 512)) DrawTextW(dc, w, -1, r, flags);
}
