// H5GGEventCatalog.h — 由 lua事件详细.md (v0.15.0, 1337 事件) 抽取的常用事件目录
// 每条含 name + 参数列表(name/type/default)，桥接页据此生成可编辑事件模板。
#ifndef H5GGEventCatalog_h
#define H5GGEventCatalog_h

@interface H5GGEventParam : NSObject
@property (nonatomic, copy) NSString* name;
@property (nonatomic, copy) NSString* type;
@property (nonatomic, copy) NSString* defValue;
@end
@implementation H5GGEventParam
@end

@interface H5GGEventEntry : NSObject
@property (nonatomic, copy) NSString* name;
@property (nonatomic, strong) NSArray<H5GGEventParam*>* params;
@end
@implementation H5GGEventEntry
@end

static inline NSArray<H5GGEventEntry*>* H5GGCommonEvents(void) {
    NSMutableArray* out = [NSMutableArray array];
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"AvatarChargeEnergy";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"addAmount"; p.type=@"float"; p.defValue=@"0.0"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"chargeBreath"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"chargeRate"; p.type=@"float"; p.defValue=@"0.0"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"duration"; p.type=@"float"; p.defValue=@""; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"glow"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"onlyChargeWhenNotUsing"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"SetAvatarMinYSpeed";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"forceTakeoff"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"minYSpeed"; p.type=@"float"; p.defValue=@"0"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"fireOnce"; p.type=@"bool"; p.defValue=@"true"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"AvatarSetStance";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"sleep"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"sit"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"instant"; p.type=@"bool"; p.defValue=@"true"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"fireOnce"; p.type=@"bool"; p.defValue=@"true"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"avatarState"; p.type=@"AvatarState"; p.defValue=@"AvatarState_Default"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"overwriteAttitude"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"stand"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"attitude"; p.type=@"Attitude"; p.defValue=@"kAttitude_Neutral"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"overwriteState"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"AvatarPlayEmote";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"AvatarShrinkGrow";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"AvatarSetOutfitDye";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"ignoreIfNone"; p.type=@"bool"; p.defValue=@"true) //If true, no logic will fire if the input dye color is 'none'. ('Remove Dye' overrides this."; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"PlayPurchaseFX";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"stuffType"; p.type=@"PurchaseStuffType"; p.defValue=@"kPurchaseStuffType_None"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"SpawnMotes";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"number"; p.type=@"uint32_t"; p.defValue=@"4"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"transform"; p.type=@"Matrix4"; p.defValue=@""; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"color"; p.type=@"Color"; p.defValue=@"( 1.0f, 0.575f, 0.15f )"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"useColorInstead"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"insectType"; p.type=@"MoteModelType"; p.defValue=@"kMoteModelType_Butterfly"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"time"; p.type=@"float"; p.defValue=@"0.5f"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"vel"; p.type=@"float"; p.defValue=@"2.2f"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"reproducible"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"params"; p.type=@"MoteParams"; p.defValue=@""; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"FireworkRocket";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"StarBlingFx";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"TriggerLevelLink";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"levelLink"; p.type=@"LevelLink"; p.defValue=@""; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"SummonStreamLevelLink";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"streamLevelLink"; p.type=@"StreamLevelLink"; p.defValue=@""; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"ChangeLevelToHome";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"ChangeLevelWithFade";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"levelName"; p.type=@"TgcString"; p.defValue=@""; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"isLevelComplete"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"fadeOutDuration"; p.type=@"float"; p.defValue=@"2.0f"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"fadeInDuration"; p.type=@"float"; p.defValue=@"0.5f"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"fadeTexture"; p.type=@"TgcString"; p.defValue=@"White"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"fadeHoldDuration"; p.type=@"float"; p.defValue=@"0.0f"; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"SocialTeleportToLevel";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"SocialGift";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"SocialChat";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"SocialBeacon";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"SetFlame";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"duration"; p.type=@"float"; p.defValue=@""; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"delay"; p.type=@"float"; p.defValue=@""; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"lit"; p.type=@"bool"; p.defValue=@""; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"PlayMusic";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"netSync"; p.type=@"bool"; p.defValue=@"true"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"prevFadeOutTime"; p.type=@"float"; p.defValue=@"1.0"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"fadeTime"; p.type=@"float"; p.defValue=@"1.0"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"syncToGameTime"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"continueIfSame"; p.type=@"bool"; p.defValue=@"true"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"volume"; p.type=@"float"; p.defValue=@"0.7"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"foreground"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"music"; p.type=@"TgcString"; p.defValue=@""; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"setVolume"; p.type=@"bool"; p.defValue=@"true"; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"SetWind";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"useWindTarget"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"windDir"; p.type=@"Vector3"; p.defValue=@""; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"windForce"; p.type=@"float"; p.defValue=@"5.0"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"useWindRegions"; p.type=@"bool"; p.defValue=@""; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"fireOnce"; p.type=@"bool"; p.defValue=@"true"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"windTarget"; p.type=@"Marker"; p.defValue=@""; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"SetEmitterMult";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"useAttractMult"; p.type=@"bool"; p.defValue=@""; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"scaleMult"; p.type=@"float"; p.defValue=@"1.0"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"useSpdMult"; p.type=@"bool"; p.defValue=@""; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"colorStartMult"; p.type=@"Color"; p.defValue=@""; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"useRateMult"; p.type=@"bool"; p.defValue=@""; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"useColorEndMult"; p.type=@"bool"; p.defValue=@""; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"radiusMult"; p.type=@"float"; p.defValue=@"1.0"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"useColorStartMult"; p.type=@"bool"; p.defValue=@""; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"rateMult"; p.type=@"float"; p.defValue=@"1.0"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"totalForceMult"; p.type=@"float"; p.defValue=@"1.0"; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"Npc_BreakHandHold";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"isClearHint"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"getUpAfterBreak"; p.type=@"bool"; p.defValue=@"true"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"npc"; p.type=@"Npc"; p.defValue=@""; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"rpcNetworked"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"HintCam";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"avatarScreenSizeUpdate"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"ignoreMeshCollision"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"duration"; p.type=@"float"; p.defValue=@"-1.0f"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"pitchUpdate"; p.type=@"bool"; p.defValue=@"true"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"orientationStrength"; p.type=@"float"; p.defValue=@"1.0f"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"minDist"; p.type=@"float"; p.defValue=@"1.0f"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"fovUpdate"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"avatarScreenY"; p.type=@"float"; p.defValue=@"0.0f"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"avatarScreenSize"; p.type=@"float"; p.defValue=@"0.25f"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"orientationUpdate"; p.type=@"bool"; p.defValue=@"true"; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    { H5GGEventEntry* e = [H5GGEventEntry new]; e.name = @"ConstellationMenuLevelVars";
        NSMutableArray* ps = [NSMutableArray array];
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"autoStart"; p.type=@"bool"; p.defValue=@"false"; [ps addObject:p]; }
        { H5GGEventParam* p = [H5GGEventParam new]; p.name=@"starEmitter"; p.type=@"Emitter"; p.defValue=@""; [ps addObject:p]; }
        e.params = ps; [out addObject:e]; }
    return out;
}

#pragma mark - 模板生成
// 依据事件条目生成 Lua 代码模板（参数按文档默认值填好，用户可直接改）
static inline NSString* H5GGEventTemplate(H5GGEventEntry* entry) {
    if (!entry) return @"";
    NSMutableString* s = [NSMutableString stringWithFormat:@"local e = game:eventBarn():AddEventByMetaName(@\"%@\")\n", entry.name];
    for (H5GGEventParam* p in entry.params) {
        NSString* v = p.defValue.length ? p.defValue : @"";
        if ([p.type hasPrefix:@"bool"]) v = v.length ? v : @"false";
        else if ([p.type hasPrefix:@"float"] || [p.type hasPrefix:@"double"] || [p.type hasPrefix:@"int"]) v = v.length ? v : @"0";
        [s appendFormat:@"e:%@(%@)\n", p.name, v];
    }
    [s appendString:@"e:Start()"];
    return s;
}

#endif /* H5GGEventCatalog_h */
