#pragma once

// AUTO-GENERATED / SYNCED from soul_core_84_catalog.json + YokaiMorphRevival_soul_cores_84_v41.json (schema 4.1.0).
// DO NOT EDIT BY HAND.

#include <array>
#include <cstdint>

namespace yokai {

enum class CoreMode : uint8_t {
    Morph  = 0,
    Summon = 1,
};

struct DefaultSoulCoreEntry {
    uint16_t    row_index;
    uint32_t    soul_core_id;
    uint16_t    soul_core_hash_key;
    uint16_t    primary_item_id;
    uint16_t    yang_seal_item_id;
    uint32_t    summon_chara_id;
    bool        usable;
    CoreMode    mode;
    bool        sync_position;
    bool        allow_steer;
    uint32_t    reiryoku_cost;
    bool        is_refined;
    bool        has_kasha_life_drain;
    uint32_t    early_cancel_frame;
    uint32_t    unmorph_lead_frames;
    uint32_t    homing_frames;
    uint32_t    auto_unmorph_frame;
    uint32_t    impact_quake_frame;
    float       impact_quake_scale;
    const char* name_en;
    const char* name_zh;
    const char* summary_zh;
    uint16_t    proj_grace_frames = 0u;
};

inline constexpr std::size_t kSoulCoreCatalogCount = 84;

inline constexpr std::array<DefaultSoulCoreEntry, kSoulCoreCatalogCount> kDefaultSoulCores = {{
    { 0u,   0u, 0x4611u, 15782u, 44573u, 0x0001361Du, true , CoreMode::Morph , true , false, 35u, false, false, 12u,  3u, 10u,   0u,  34u, 0.90f, "Jailer Oni (Hellfire)", "狱卒鬼（焦热）", "狱卒鬼（焦热）（零帧瞬发通用版）"},
    { 1u,  10u, 0xDF99u, 37955u,  6345u, 0x000F2527u, true , CoreMode::Morph , true , false, 35u, false, false, 12u,  3u, 10u,   0u,  34u, 0.90f, "Jailer Oni (Cold Hells)", "狱卒鬼（八寒）", "狱卒鬼（八寒）（零帧瞬发通用版）"},
    { 2u,  24u, 0xAC24u, 46000u, 15116u, 0x000304FCu, true , CoreMode::Morph , true , false, 35u, false, false, 12u,  3u, 10u,   0u,  34u, 0.90f, "Jailer Oni (Needle)", "狱卒鬼（针山）", "狱卒鬼（针山）（零帧瞬发通用版）"},
    { 3u,  41u, 0xF19Bu,  9040u, 46765u, 0x00062147u, true , CoreMode::Morph , true , true , 45u, false, false, 12u,  3u,  0u,   0u,   0u, 0.00f, "Raiju", "雷兽", "雷兽（零帧瞬发通用版）"},
    { 4u,  47u, 0x1848u, 28243u, 27509u, 0x000E0E94u, true , CoreMode::Morph , true , true , 45u, false, false, 12u,  3u,  0u,   0u,   0u, 0.00f, "Yamainu", "山狗", "山狗（零帧瞬发通用版）"},
    { 5u,  55u, 0x2D8Cu, 21470u,  6036u, 0x0003D228u, true , CoreMode::Morph , true , true , 45u, false, false, 12u,  3u,  0u,   0u,   0u, 0.00f, "Nozuchi", "野槌", "野槌（零帧瞬发通用版）"},
    { 6u,  63u, 0x126Bu,  5769u, 43407u, 0x000F18BDu, true , CoreMode::Morph , true , false, 45u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Yagyo Soldier", "夜行兵", "夜行兵（零帧瞬发通用版）"},
    { 7u,  72u, 0x2851u, 62712u, 49780u, 0x000CA0F7u, true , CoreMode::Morph , true , false, 35u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Yamabiko", "山彦", "山彦（零帧瞬发通用版）"},
    { 8u,  81u, 0xDE0Fu, 47985u, 41401u, 0x000D4A71u, true , CoreMode::Morph , true , false, 45u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Sunakake-baba", "撒沙婆婆", "撒沙婆婆（零帧瞬发通用版）"},
    { 9u,  94u, 0x410Fu, 24284u, 65392u, 0x000B18D3u, true , CoreMode::Summon, false, false, 35u, false, false,  0u,  0u,  0u,   0u,   0u, 0.00f, "Crucible Wasp", "地狱蜂", "地狱蜂（零帧瞬发通用版）"},
    {10u, 106u, 0x58F0u, 15109u, 18790u, 0x000CA2E9u, true , CoreMode::Morph , true , false, 45u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Mermaid", "人鱼", "人鱼（零帧瞬发通用版）"},
    {11u, 113u, 0xBEA3u, 53754u, 43077u, 0x000C85BEu, true , CoreMode::Morph , true , false, 45u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Mikoshi Nyudo", "见越入道", "见越入道（零帧瞬发通用版）"},
    {12u, 121u, 0xA2D0u, 37158u, 45574u, 0x000B2C08u, true , CoreMode::Morph , true , false, 35u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Shunobon", "朱盆", "朱盆（零帧瞬发通用版）"},
    {13u, 130u, 0x46DAu,  4726u,  6850u, 0x000DB2B5u, true , CoreMode::Summon, false, false, 35u, false, false,  0u,  0u,  0u,   0u,   0u, 0.00f, "Gaki", "饿鬼", "饿鬼（零帧瞬发通用版）"},
    {14u, 135u, 0xAF23u, 11220u, 41414u, 0x000D839Bu, true , CoreMode::Summon, false, false, 35u, false, false,  0u,  0u,  0u,   0u,   0u, 0.00f, "Thorned Gaki", "棘饿鬼", "棘饿鬼（零帧瞬发通用版）"},
    {15u, 144u, 0xD92Cu,  5397u, 38979u, 0x00092E03u, true , CoreMode::Morph , true , false, 45u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Gaki Chief", "饿鬼大将", "饿鬼大将（零帧瞬发通用版）"},
    {16u, 160u, 0x39B5u, 62845u, 13485u, 0x00019C1Fu, true , CoreMode::Morph , true , false, 45u, false, false, 12u,  3u, 10u,   0u,  30u, 0.85f, "Yoki", "妖鬼", "妖鬼（零帧瞬发通用版）"},
    {17u, 166u, 0x48C2u, 27271u, 25736u, 0x0003B1ABu, true , CoreMode::Morph , true , false, 45u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Ninja Yoki", "忍者妖鬼", "忍者妖鬼（零帧瞬发通用版）"},
    {18u, 178u, 0x4CFAu, 33358u, 39903u, 0x0000C91Bu, true , CoreMode::Summon, false, false, 35u, false, false,  0u,  0u,  0u,   0u,   0u, 0.00f, "Skeleton Warrior", "亡骸武者", "亡骸武者（零帧瞬发通用版）"},
    {19u, 187u, 0x717Eu, 27034u, 62647u, 0x00054D10u, true , CoreMode::Morph , true , false, 45u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Kyokotsu", "狂骨", "狂骨（零帧瞬发通用版）"},
    {20u, 197u, 0x6866u, 45916u, 62462u, 0x00056359u, true , CoreMode::Morph , true , false, 35u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Dweller", "敷次郎", "敷次郎（零帧瞬发通用版）"},
    {21u, 208u, 0x0371u, 38242u,  1061u, 0x000ED8E5u, true , CoreMode::Summon, false, false, 25u, false, false,  0u,  0u,  0u,   0u,   0u, 0.00f, "Infernal Oni-bi", "鬼火（火）", "鬼火（火）（零帧瞬发通用版）"},
    {22u, 214u, 0xD619u, 48436u, 64671u, 0x000A2ACBu, true , CoreMode::Summon, false, false, 25u, false, false,  0u,  0u,  0u,   0u,   0u, 0.00f, "Maelstrom Oni-bi", "鬼火（水）", "鬼火（水）（零帧瞬发通用版）"},
    {23u, 226u, 0xB237u, 36913u, 15088u, 0x000CEF83u, true , CoreMode::Summon, false, false, 25u, false, false,  0u,  0u,  0u,   0u,   0u, 0.00f, "Thunderstorm Oni-bi", "鬼火（雷）", "鬼火（雷）（零帧瞬发通用版）"},
    {24u, 240u, 0x649Eu, 54892u, 47836u, 0x0003D384u, true , CoreMode::Summon, false, false, 25u, false, false,  0u,  0u,  0u,   0u,   0u, 0.00f, "Galestorm Oni-bi", "鬼火（风）", "鬼火（风）（零帧瞬发通用版）"},
    {25u, 251u, 0x25C5u, 42632u,   711u, 0x0004084Eu, true , CoreMode::Summon, false, false, 35u, false, false,  0u,  0u,  0u,   0u,   0u, 0.00f, "Lesser Umi-bozu", "小海坊主", "小海坊主（零帧瞬发通用版）"},
    {26u, 258u, 0x4507u, 15217u, 43763u, 0x00060B86u, true , CoreMode::Morph , true , false, 45u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Karasu Tengu", "乌鸦天狗", "乌鸦天狗（零帧瞬发通用版）"},
    {27u, 264u, 0xE895u, 51193u, 61990u, 0x0005216Eu, true , CoreMode::Morph , true , true , 40u, true , false, 12u,  3u,  0u,  98u,  21u, 0.85f, "Wheelmonk", "轮入道", "仁王2原版轮入道（20f瞬点火+无二次停顿连续火轮+13f干脆刹车）", 180u},
    {28u, 273u, 0x4932u, 37203u, 51190u, 0x000D15ACu, true , CoreMode::Morph , true , false, 50u, true , false, 12u,  3u, 10u,  66u,  41u, 1.20f, "Ippon-Datara", "独脚踏鞴", "仁王2原版独脚踏鞴重锤砸（消除常暗重启动画卡拍+强制硬直火池）"},
    {29u, 285u, 0xF512u, 11776u, 47381u, 0x000E268Eu, true , CoreMode::Morph , true , false, 35u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Bakegani", "妖蟹", "妖蟹（零帧瞬发通用版）"},
    {30u, 294u, 0x32BAu, 41820u, 21907u, 0x0003547Du, true , CoreMode::Morph , true , false, 35u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Nure-onna", "濡女", "濡女（零帧瞬发通用版）"},
    {31u, 303u, 0x3F6Cu, 43183u, 25791u, 0x000A65A1u, true , CoreMode::Morph , true , false, 35u, true , false, 12u,  3u, 14u,  96u,  62u, 0.90f, "Enki", "猿鬼", "仁王2原版猿鬼腾空投枪（23f瞬跳无敌+去除空中冗余+5f落地收招）", 100u},
    {32u, 308u, 0x7F9Fu, 58929u, 61810u, 0x000072FAu, true , CoreMode::Morph , true , false, 45u, false, false, 12u,  3u, 10u,   0u,  36u, 1.05f, "One-eyed Oni", "独眼鬼", "独眼鬼（零帧瞬发通用版）"},
    {33u, 312u, 0xB35Bu, 25807u,     0u, 0x00000000u, false, CoreMode::Summon, false, false,  0u, false, false,  0u,  0u,  0u,   0u,   0u, 0.00f, "Snowclops", "雪入道", "废案魂核（无召唤体，不可用）"},
    {34u, 322u, 0xD74Fu, 34872u, 44035u, 0x000BD4BFu, true , CoreMode::Morph , true , false, 45u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Sentry", "防人", "防人（零帧瞬发通用版）"},
    {35u, 331u, 0x1B2Cu, 22961u, 30522u, 0x0000493Bu, true , CoreMode::Morph , true , false, 45u, false, false, 12u,  3u, 10u,   0u,  40u, 1.10f, "Itsumade", "以津真天", "以津真天（零帧瞬发通用版）"},
    {36u, 340u, 0x8FB3u, 49046u,   792u, 0x000BE8D9u, true , CoreMode::Morph , true , false, 45u, false, false, 12u,  3u, 10u,   0u,  36u, 1.00f, "Konaki-Jiji", "子泣爷爷", "子泣爷爷（零帧瞬发通用版）"},
    {37u, 352u, 0x2349u, 38661u,  4081u, 0x00052B7Au, true , CoreMode::Morph , true , false, 35u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Yamanba", "山姥", "山姥（零帧瞬发通用版）"},
    {38u, 360u, 0xF11Eu, 41863u, 12974u, 0x00078F80u, true , CoreMode::Morph , true , true , 35u, false, false, 12u,  3u,  0u,   0u,   0u, 0.00f, "Waira", "猥裸", "猥裸（零帧瞬发通用版）"},
    {39u, 366u, 0x52B9u, 28426u, 40956u, 0x0009B2EDu, true , CoreMode::Morph , true , false, 45u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Koroka", "古笼火", "古笼火（零帧瞬发通用版）"},
    {40u, 374u, 0x35EEu, 31705u, 50308u, 0x000EF258u, true , CoreMode::Morph , true , false, 45u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Ubume", "姑获鸟", "姑获鸟（零帧瞬发通用版）"},
    {41u, 380u, 0x814Du, 48453u,  9757u, 0x000A4029u, true , CoreMode::Morph , true , false, 45u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Tsurara-onna", "冰柱女", "冰柱女（零帧瞬发通用版）"},
    {42u, 388u, 0x11EEu, 31544u, 30305u, 0x00030744u, true , CoreMode::Morph , true , false, 45u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Flying Bolt", "一反木棉", "一反木棉（零帧瞬发通用版）"},
    {43u, 399u, 0x8D46u, 42052u,  2174u, 0x000790C4u, true , CoreMode::Morph , true , true , 35u, false, false, 12u,  3u,  0u,   0u,   0u, 0.00f, "Karakasa Umbrella", "油伞妖", "油伞妖（零帧瞬发通用版）"},
    {44u, 408u, 0x855Au, 25284u,  1101u, 0x000C383Du, true , CoreMode::Morph , true , false, 50u, true , false, 12u,  3u, 12u, 114u,  49u, 0.95f, "Magatsu Warrior", "祸津武士", "仁王2原版祸津剑气（去除冗余循环与僵直+双体同步瞬发剑气）", 100u},
    {45u, 421u, 0x83AAu, 24567u, 55920u, 0x00015109u, true , CoreMode::Morph , true , false, 45u, false, false, 12u,  3u, 10u,   0u,  36u, 1.00f, "Nuppeppo", "肉瘤怪", "肉瘤怪（零帧瞬发通用版）"},
    {46u, 433u, 0xD51Au, 57339u, 49309u, 0x0005B402u, true , CoreMode::Morph , true , false, 45u, true , false, 12u,  3u, 12u, 112u,  36u, 0.90f, "Yasha", "夜叉", "仁王2原版夜叉水刃波（彻底去除仁3前置连段+直出净水波+90f干脆收招）", 100u},
    {47u, 439u, 0x41FAu, 52763u, 12189u, 0x0004F63Cu, true , CoreMode::Summon, false, false, 45u, false, false,  0u,  0u,  0u,   0u,   0u, 0.00f, "Aberrant Soldier", "外道兵", "外道兵（零帧瞬发通用版）"},
    {48u, 445u, 0xEC8Eu, 50190u, 32180u, 0x00080D5Fu, true , CoreMode::Morph , true , false, 60u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Jakotsu-baba", "蛇骨婆", "蛇骨婆（零帧瞬发通用版）"},
    {49u, 455u, 0xF9DAu, 61171u, 13650u, 0x000F1F7Fu, true , CoreMode::Morph , true , false, 60u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Great Tengu", "大天狗", "大天狗（零帧瞬发通用版）"},
    {50u, 462u, 0x79D2u, 15600u,  3951u, 0x0002B9A8u, true , CoreMode::Morph , true , false, 60u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Otoroshi", "惧鬼", "惧鬼（零帧瞬发通用版）"},
    {51u, 471u, 0x59C4u, 60256u, 39940u, 0x0005129Bu, true , CoreMode::Morph , true , false, 60u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Ibaraki Doji", "茨木童子", "茨木童子（零帧瞬发通用版）"},
    {52u, 483u, 0xE8B0u,  2669u, 42923u, 0x00044A82u, true , CoreMode::Morph , true , false, 60u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Nuribotoke", "涂佛", "涂佛（零帧瞬发通用版）"},
    {53u, 494u, 0x8B0Cu, 55206u, 51434u, 0x000ADC1Bu, true , CoreMode::Morph , true , false, 60u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Demon of Pride", "傲岸鬼", "傲岸鬼（零帧瞬发通用版）"},
    {54u, 503u, 0x69EBu, 41960u,  9716u, 0x000A9583u, true , CoreMode::Morph , true , false, 60u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Demon of Envy", "冒疾鬼", "冒疾鬼（零帧瞬发通用版）"},
    {55u, 515u, 0x0016u, 17919u, 50801u, 0x0003A6A2u, true , CoreMode::Morph , true , false, 60u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Demon of Obsession", "执心鬼", "执心鬼（零帧瞬发通用版）"},
    {56u, 526u, 0x1165u, 11074u, 60071u, 0x0000A42Du, true , CoreMode::Morph , true , false, 65u, true , false, 12u,  3u, 10u,  88u,  54u, 1.20f, "Mezuki", "马头鬼", "仁王2原版马头鬼巨锯横扫（跳过前摇+36f挥斩+86f干脆收招）"},
    {57u, 533u, 0xE877u, 36989u, 19128u, 0x0003E117u, true , CoreMode::Morph , true , true , 65u, true , false, 14u,  3u, 12u, 138u,  18u, 1.25f, "Gozuki", "牛头鬼", "仁王2原版牛头猛撞（15f起手直冲+接触顶飞+削精核弹干脆收招）"},
    {58u, 540u, 0x93D3u, 30568u,  5737u, 0x0001DCD1u, true , CoreMode::Morph , true , true , 60u, false, false, 12u,  3u,  0u,   0u,   0u, 0.00f, "Kamaitachi", "镰鼬", "镰鼬（零帧瞬发通用版）"},
    {59u, 551u, 0x75A6u,  5659u, 58941u, 0x0003A8BEu, true , CoreMode::Morph , true , false, 60u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Hino-enma", "飞缘魔", "飞缘魔（零帧瞬发通用版）"},
    {60u, 560u, 0xD986u, 22697u, 38870u, 0x0008D402u, true , CoreMode::Morph , true , true , 60u, false, false, 12u,  3u,  0u,   0u,   0u, 0.00f, "Enenra", "烟烟罗", "烟烟罗（零帧瞬发通用版）"},
    {61u, 567u, 0x1BDCu, 54609u, 28387u, 0x000CF875u, true , CoreMode::Morph , true , true , 65u, true , false, 16u,  3u,  0u, 166u,  65u, 1.10f, "Ryomen Sukuna", "两面宿傩", "仁王2原版两面宿傩水火龙卷（1:1节奏+双副体同步+单发稳上混沌）"},
    {62u, 581u, 0xD948u,  4639u, 16792u, 0x000B0A08u, true , CoreMode::Morph , true , false, 60u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Joro-gumo", "女郎蜘蛛", "女郎蜘蛛（零帧瞬发通用版）"},
    {63u, 589u, 0x8D36u, 28790u, 33806u, 0x00078A8Du, true , CoreMode::Summon, false, false, 65u, true , true ,  0u,  0u,  0u,   0u,  41u, 0.95f, "Kasha", "火车", "仁王2原版火车（跳过起手直出火轮+极速追踪灼烧+命中吸血）"},
    {64u, 595u, 0xA095u, 49798u, 11743u, 0x00072E4Fu, true , CoreMode::Morph , true , false, 60u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Onmoraki", "阴摩罗鬼", "阴摩罗鬼（零帧瞬发通用版）"},
    {65u, 604u, 0xD67Cu, 22035u, 25494u, 0x0002F4F8u, true , CoreMode::Morph , true , false, 45u, true , false, 12u,  3u, 10u, 126u,  18u, 1.30f, "Onryoki", "怨灵鬼", "仁王2原版怨灵鬼铁球旋风（17f瞬转解围+强制硬直+123f干脆收招）"},
    {66u, 612u, 0x7F38u, 27958u, 48092u, 0x00016127u, true , CoreMode::Morph , true , false, 60u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Bloodedge Demon", "血刀修罗", "血刀修罗（零帧瞬发通用版）"},
    {67u, 627u, 0xE232u, 40713u, 43422u, 0x000D4FCEu, true , CoreMode::Morph , true , true , 35u, false, false, 12u,  3u,  0u,   0u,   0u, 0.00f, "Red Kappa", "赤河童", "赤河童（零帧瞬发通用版）"},
    {68u, 636u, 0x2635u, 39083u,  7877u, 0x00055141u, true , CoreMode::Morph , true , true , 35u, false, false, 12u,  3u,  0u,   0u,   0u, 0.00f, "Kappa", "河童", "河童（零帧瞬发通用版）"},
    {69u, 642u, 0xF263u, 18077u, 19038u, 0x000DCDABu, true , CoreMode::Summon, false, false, 25u, false, false,  0u,  0u,  0u,   0u,   0u, 0.00f, "Biwa Boku-boku", "琵琶牧牧", "琵琶牧牧（零帧瞬发通用版）"},
    {70u, 655u, 0xF698u, 24625u, 42899u, 0x000ABFA0u, true , CoreMode::Morph , true , false, 35u, false, false, 12u,  3u, 10u,   0u,  34u, 1.05f, "Nurikabe", "泥墙", "泥墙（零帧瞬发通用版）"},
    {71u, 664u, 0x106Au, 53492u, 17316u, 0x0008D11Du, true , CoreMode::Summon, false, false, 25u, false, false,  0u,  0u,  0u,   0u,   0u, 0.00f, "Mujina", "貉", "貉（零帧瞬发通用版）"},
    {72u, 671u, 0x8BB0u, 30821u, 13196u, 0x0008BBB0u, true , CoreMode::Summon, false, false, 25u, false, false,  0u,  0u,  0u,   0u,   0u, 0.00f, "Chijiko", "千千古", "千千古（零帧瞬发通用版）"},
    {73u, 679u, 0x9F8Du, 48665u, 63792u, 0x000E7421u, true , CoreMode::Summon, false, false, 25u, false, false,  0u,  0u,  0u,   0u,   0u, 0.00f, "Kodama", "木灵", "木灵（零帧瞬发通用版）"},
    {74u, 686u, 0xB870u, 48491u, 14906u, 0x00037D60u, true , CoreMode::Summon, false, false, 25u, false, false,  0u,  0u,  0u,   0u,   0u, 0.00f, "Sudama", "魑魅", "魑魅（零帧瞬发通用版）"},
    {75u, 693u, 0xCDA8u, 53310u, 43676u, 0x0000F389u, true , CoreMode::Summon, false, false, 25u, false, false,  0u,  0u,  0u,   0u,   0u, 0.00f, "Scampuss", "善擦", "善擦（零帧瞬发通用版）"},
    {76u, 704u, 0x3D40u, 50350u, 44952u, 0x000BEF02u, true , CoreMode::Morph , true , false, 60u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Hiruko", "比留呼", "比留呼（零帧瞬发通用版）"},
    {77u, 713u, 0x6EF6u, 31726u,  4887u, 0x00061863u, true , CoreMode::Summon, false, false, 45u, false, false,  0u,  0u,  0u,   0u,   0u, 0.00f, "Daidara Bocchi", "大太法师", "大太法师（零帧瞬发通用版）"},
    {78u, 727u, 0xFAB6u, 13110u, 23810u, 0x0005D5B8u, true , CoreMode::Morph , true , false, 35u, false, false, 12u,  3u, 10u,   0u,  34u, 0.90f, "Jailer Oni (Hell Wind)", "狱卒鬼（业风）", "狱卒鬼（业风）（零帧瞬发通用版）"},
    {79u, 742u, 0xA232u, 20413u, 34590u, 0x0009062Cu, true , CoreMode::Morph , true , false, 35u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Gamatsuki", "蛤蟆附身", "蛤蟆附身（零帧瞬发通用版）"},
    {80u, 749u, 0xD4BCu, 49342u,  5086u, 0x000E358Fu, true , CoreMode::Morph , true , false, 35u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Tesso", "铁鼠", "铁鼠（零帧瞬发通用版）"},
    {81u, 755u, 0xAB28u, 56028u, 18086u, 0x000D0A40u, true , CoreMode::Morph , true , false, 35u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Akaname", "垢尝", "垢尝（零帧瞬发通用版）"},
    {82u, 763u, 0x3E3Eu, 36404u, 54642u, 0x0008452Au, true , CoreMode::Morph , true , false, 45u, false, false, 12u,  3u, 10u,   0u,   0u, 0.00f, "Ichimokuren", "一目连", "一目连（零帧瞬发通用版）"},
    {83u, 775u, 0xB20Fu, 12196u, 35247u, 0x000E9256u, true , CoreMode::Morph , true , false, 60u, false, false, 12u,  3u, 10u,   0u,  40u, 1.15f, "Giant Toad", "大蛤蟆", "大蛤蟆（零帧瞬发通用版）"},
}};

inline constexpr std::size_t kDefaultUsableCoreCount    = 83;
inline constexpr std::size_t kDefaultMorphCoreCount     = 65;
inline constexpr std::size_t kDefaultSummonCoreCount    = 18;
inline constexpr std::size_t kDefaultSteerableCoreCount = 12;
inline constexpr std::size_t kDefaultRefinedCoreCount   = 10;

} // namespace yokai
