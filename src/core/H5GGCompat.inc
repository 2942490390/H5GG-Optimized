//
//  H5GGCompat.inc
//  H5GG v0.0.1 — GameGuardian-compatible native primitives (implementation fragment)
//
//  Included by Tweak.mm right after h5gg.h, so it shares the single translation
//  unit and all app globals (same pattern as H5GGNativeUI.h).
//
//  Design:
//    · Public JS API (argument validation / overloads / errors) lives in
//      web/h5gg-api.js.
//    · This fragment only exposes narrow, typed native primitives. No argument
//      guessing, no UI, no silent "true" stubs.
//    · Capabilities that cannot be implemented faithfully on iOS (speedhack,
//      disasm, encrypted search...) are intentionally not exposed as fake APIs.
//

#include <limits.h>
#include <signal.h>
#include <math.h>
#include <dispatch/dispatch.h>

// Methods implemented in h5gg.h's @implementation (not declared in the public interface).
@interface h5ggEngine (H5GGCompatPrivate)
-(NSString*)jjtype2ggtype:(int)jjtype;
-(NSString*)formartValue:(void*)value byType:(NSString*)type;
@end

// ---------------------------------------------------------------------------
// Static helpers
// ---------------------------------------------------------------------------

static inline NSString* H5GGTrim(NSString* s) {
    return s ? [s stringByTrimmingCharactersInSet:
                [NSCharacterSet whitespaceAndNewlineCharacterSet]] : @"";
}

static NSString* H5GGTypeUpper(NSString* t) {
    return H5GGTrim(t).uppercaseString;
}

static int H5GGJJForType(NSString* t) {
    NSString* u = H5GGTypeUpper(t);
    int jj = H5GGFastGGType(u);
    if (jj > 0 && jj < JJ_Search_Type_Max) return jj;
    return 0;
}

static NSString* H5GGTypeForJJ(int jj) {
    switch (jj) {
        case JJ_Search_Type_SByte:  return @"I8";
        case JJ_Search_Type_UByte:  return @"U8";
        case JJ_Search_Type_SShort: return @"I16";
        case JJ_Search_Type_UShort: return @"U16";
        case JJ_Search_Type_SInt:   return @"I32";
        case JJ_Search_Type_UInt:   return @"U32";
        case JJ_Search_Type_SLong:  return @"I64";
        case JJ_Search_Type_ULong:  return @"U64";
        case JJ_Search_Type_Float:  return @"F32";
        case JJ_Search_Type_Double: return @"F64";
        default: return @"";
    }
}

// Parse a scalar value string (decimal, 0x... or 123h) into raw little-endian bytes.
static BOOL H5GGParseScalar(NSString* raw, NSString* type, uint8_t out[8]) {
    int jj = H5GGJJForType(type);
    if (!jj) return NO;
    memset(out, 0, 8);
    NSString* s = H5GGTrim(raw);
    if (!s.length) return NO;

    if (jj == JJ_Search_Type_Float || jj == JJ_Search_Type_Double) {
        const char* c = s.UTF8String;
        char* end = NULL;
        errno = 0;
        double d = strtod(c, &end);
        if (end == c || (end && *end) || errno == ERANGE) return NO;
        if (jj == JJ_Search_Type_Float) {
            float f = (float)d;
            memcpy(out, &f, 4);
        } else {
            memcpy(out, &d, 8);
        }
        return YES;
    }

    BOOL hex = NO;
    if ([s hasPrefix:@"0x"] || [s hasPrefix:@"0X"]) {
        hex = YES;
        s = [s substringFromIndex:2];
    } else if ([s hasSuffix:@"h"] || [s hasSuffix:@"H"]) {
        hex = YES;
        s = [s substringToIndex:s.length - 1];
    }
    if (!s.length) return NO;

    const char* c = s.UTF8String;
    char* end = NULL;
    errno = 0;
    int base = hex ? 16 : 10;
    uint64_t rawBits = 0;
    int len = JJ_Search_Type_Len[jj];
    BOOL isSigned = (jj == JJ_Search_Type_SByte || jj == JJ_Search_Type_SShort ||
                     jj == JJ_Search_Type_SInt || jj == JJ_Search_Type_SLong);
    if (isSigned) {
        long long v = strtoll(c, &end, base);
        if (end == c || (end && *end) || errno == ERANGE) return NO;
        // range check to the target width
        long long lo = 0, hi = 0;
        switch (jj) {
            case JJ_Search_Type_SByte:  lo = -128; hi = 127; break;
            case JJ_Search_Type_SShort: lo = -32768; hi = 32767; break;
            case JJ_Search_Type_SInt:   lo = -2147483648LL; hi = 2147483647LL; break;
            default: lo = LLONG_MIN; hi = LLONG_MAX; break;
        }
        if (v < lo || v > hi) return NO;
        rawBits = (uint64_t)v;
    } else {
        unsigned long long v = strtoull(c, &end, base);
        if (end == c || (end && *end) || errno == ERANGE) return NO;
        unsigned long long hi = 0;
        switch (jj) {
            case JJ_Search_Type_UByte:  hi = 0xFFULL; break;
            case JJ_Search_Type_UShort: hi = 0xFFFFULL; break;
            case JJ_Search_Type_UInt:   hi = 0xFFFFFFFFULL; break;
            default: hi = ULLONG_MAX; break;
        }
        if (v > hi) return NO;
        rawBits = (uint64_t)v;
    }
    if (len < 1 || len > 8) return NO;
    memcpy(out, &rawBits, (size_t)len);
    return YES;
}

static BOOL H5GGParsePatternBytes(NSString* value, NSString* type, uint8_t out[16], int* outJJ) {
    int jj = H5GGJJForType(type);
    if (!jj) return NO;
    int len = JJ_Search_Type_Len[jj];
    if (len <= 0) return NO;
    NSString* s = value ?: @"";
    NSRange r1 = [s rangeOfString:@"~"];
    NSRange r2 = [s rangeOfString:@"～"];
    NSRange sep = r1.location != NSNotFound ? r1 : r2;
    if (sep.location == NSNotFound) {
        if (!H5GGParseScalar(s, type, out)) return NO;
        memcpy(out + len, out, (size_t)len);
        *outJJ = jj;
        return YES;
    }
    // Only a single separator is allowed.
    NSString* left = [s substringToIndex:sep.location];
    NSString* right = [s substringFromIndex:sep.location + sep.length];
    if ([left rangeOfString:@"~"].location != NSNotFound || [left rangeOfString:@"～"].location != NSNotFound ||
        [right rangeOfString:@"~"].location != NSNotFound || [right rangeOfString:@"～"].location != NSNotFound) return NO;
    if (!H5GGParseScalar(left, type, out)) return NO;
    if (!H5GGParseScalar(right, type, out + len)) return NO;
    *outJJ = jj;
    return YES;
}

static BOOL H5GGTypeBounds(NSString* type, NSString** lo, NSString** hi) {
    NSString* t = H5GGTypeUpper(type);
    if ([t isEqualToString:@"I8"])  { *lo = @"-128"; *hi = @"127"; return YES; }
    if ([t isEqualToString:@"U8"])  { *lo = @"0"; *hi = @"255"; return YES; }
    if ([t isEqualToString:@"I16"]) { *lo = @"-32768"; *hi = @"32767"; return YES; }
    if ([t isEqualToString:@"U16"]) { *lo = @"0"; *hi = @"65535"; return YES; }
    if ([t isEqualToString:@"I32"]) { *lo = @"-2147483648"; *hi = @"2147483647"; return YES; }
    if ([t isEqualToString:@"U32"]) { *lo = @"0"; *hi = @"4294967295"; return YES; }
    if ([t isEqualToString:@"I64"]) { *lo = @"-9223372036854775808"; *hi = @"9223372036854775807"; return YES; }
    if ([t isEqualToString:@"U64"]) { *lo = @"0"; *hi = @"18446744073709551615"; return YES; }
    if ([t isEqualToString:@"F32"]) { *lo = @"-3.402823466e38"; *hi = @"3.402823466e38"; return YES; }
    if ([t isEqualToString:@"F64"]) { *lo = @"-1.7976931348623157e308"; *hi = @"1.7976931348623157e308"; return YES; }
    return NO;
}

static double H5GGValueAsDouble(const uint8_t* buf, int jj) {
    switch (jj) {
        case JJ_Search_Type_SByte:  { int8_t v; memcpy(&v, buf, 1); return (double)v; }
        case JJ_Search_Type_UByte:  { uint8_t v; memcpy(&v, buf, 1); return (double)v; }
        case JJ_Search_Type_SShort: { int16_t v; memcpy(&v, buf, 2); return (double)v; }
        case JJ_Search_Type_UShort: { uint16_t v; memcpy(&v, buf, 2); return (double)v; }
        case JJ_Search_Type_SInt:   { int32_t v; memcpy(&v, buf, 4); return (double)v; }
        case JJ_Search_Type_UInt:   { uint32_t v; memcpy(&v, buf, 4); return (double)v; }
        case JJ_Search_Type_SLong:  { int64_t v; memcpy(&v, buf, 8); return (double)v; }
        case JJ_Search_Type_ULong:  { uint64_t v; memcpy(&v, buf, 8); return (double)v; }
        case JJ_Search_Type_Float:  { float v; memcpy(&v, buf, 4); return (double)v; }
        case JJ_Search_Type_Double: { double v; memcpy(&v, buf, 8); return v; }
        default: return 0;
    }
}

static int H5GGCompareBytes(const uint8_t* a, const uint8_t* b, int jj) {
    switch (jj) {
        case JJ_Search_Type_SByte:  { int8_t x, y; memcpy(&x,a,1); memcpy(&y,b,1); return x<y?-1:(x>y?1:0); }
        case JJ_Search_Type_UByte:  { uint8_t x, y; memcpy(&x,a,1); memcpy(&y,b,1); return x<y?-1:(x>y?1:0); }
        case JJ_Search_Type_SShort: { int16_t x, y; memcpy(&x,a,2); memcpy(&y,b,2); return x<y?-1:(x>y?1:0); }
        case JJ_Search_Type_UShort: { uint16_t x, y; memcpy(&x,a,2); memcpy(&y,b,2); return x<y?-1:(x>y?1:0); }
        case JJ_Search_Type_SInt:   { int32_t x, y; memcpy(&x,a,4); memcpy(&y,b,4); return x<y?-1:(x>y?1:0); }
        case JJ_Search_Type_UInt:   { uint32_t x, y; memcpy(&x,a,4); memcpy(&y,b,4); return x<y?-1:(x>y?1:0); }
        case JJ_Search_Type_SLong:  { int64_t x, y; memcpy(&x,a,8); memcpy(&y,b,8); return x<y?-1:(x>y?1:0); }
        case JJ_Search_Type_ULong:  { uint64_t x, y; memcpy(&x,a,8); memcpy(&y,b,8); return x<y?-1:(x>y?1:0); }
        case JJ_Search_Type_Float:  {
            float x, y; memcpy(&x,a,4); memcpy(&y,b,4);
            double dx = x, dy = y, tol = 1e-6 * (1.0 + fmax(fabs(dx), fabs(dy)));
            if (fabs(dx - dy) <= tol) return 0;
            return dx < dy ? -1 : 1;
        }
        case JJ_Search_Type_Double: {
            double dx, dy; memcpy(&dx,a,8); memcpy(&dy,b,8);
            double tol = 1e-9 * (1.0 + fmax(fabs(dx), fabs(dy)));
            if (fabs(dx - dy) <= tol) return 0;
            return dx < dy ? -1 : 1;
        }
        default: return 1;
    }
}

static BOOL H5GGSignMatches(int cmp, NSString* sign) {
    if ([sign isEqualToString:@"="])  return cmp == 0;
    if ([sign isEqualToString:@"!="]) return cmp != 0;
    if ([sign isEqualToString:@"<"])  return cmp < 0;
    if ([sign isEqualToString:@"<="]) return cmp <= 0;
    if ([sign isEqualToString:@">"])  return cmp > 0;
    if ([sign isEqualToString:@">="]) return cmp >= 0;
    return NO;
}

static BOOL H5GGParseAddressString(NSString* s, uint64_t* out) {
    if (!out) return NO;
    *out = 0;
    NSString* t = H5GGTrim(s);
    if (!t.length) return NO;
    const char* c = t.UTF8String;
    char* end = NULL;
    errno = 0;
    int base = ([t hasPrefix:@"0x"] || [t hasPrefix:@"0X"]) ? 16 : 10;
    unsigned long long v = strtoull(c, &end, base);
    if (end == c || (end && *end) || errno == ERANGE) return NO;
    *out = (uint64_t)v;
    return YES;
}

static BOOL H5GGParsePattern(NSString* text, std::vector<uint8_t>& bytes, std::vector<uint8_t>& mask) {
    bytes.clear(); mask.clear();
    NSString* s = [(text ?: @"") stringByReplacingOccurrencesOfString:@"," withString:@" "];
    s = [s stringByReplacingOccurrencesOfString:@"0x" withString:@""];
    s = [s stringByReplacingOccurrencesOfString:@"0X" withString:@""];
    NSArray* tokens = [s componentsSeparatedByCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
    for (NSString* tok in tokens) {
        if (!tok.length) continue;
        if ([tok isEqualToString:@"?"] || [tok isEqualToString:@"??"] || [tok isEqualToString:@"**"]) {
            bytes.push_back(0); mask.push_back(0);
            continue;
        }
        if (tok.length > 2) return NO;
        unsigned int v = 0;
        NSScanner* sc = [NSScanner scannerWithString:tok];
        if (![sc scanHexInt:&v] || !sc.isAtEnd) return NO;
        bytes.push_back((uint8_t)v);
        mask.push_back(0xFF);
    }
    return !bytes.empty() && bytes.size() <= 64;
}

// ---------------------------------------------------------------------------
// Fuzzy search snapshot state (engine is a process-wide singleton in H5GG).
// ---------------------------------------------------------------------------
static std::unordered_map<uint64_t, uint64_t> gH5GGFuzzySnap;
static int gH5GGFuzzyType = 0;
static pid_t gH5GGFuzzyPid = 0;

// ---------------------------------------------------------------------------
// Saved-list freeze timer
// ---------------------------------------------------------------------------
static NSMutableArray* gH5GGFreezeItems = nil;
static NSLock* gH5GGFreezeLock = nil;
static dispatch_source_t gH5GGFreezeTimer = nil;
static __weak h5ggEngine* gH5GGFreezeEngine = nil;

static BOOL gH5GGProcessPaused = NO;
static pid_t gH5GGPausedPid = 0;

static void H5GGFreezeStopTimer(void) {
    if (gH5GGFreezeTimer) {
        dispatch_source_cancel(gH5GGFreezeTimer);
        gH5GGFreezeTimer = nil;
    }
}

@implementation h5ggEngine (H5GGCompat)

// ---------------------------------------------------------------------------
// Extended number search: sign / limit / refine / encrypted(unsupported -> -1)
// Returns: >=0 result count, <0 error code.
// ---------------------------------------------------------------------------
-(int)searchNumberSigned:(NSString*)value param2:(NSString*)type param3:(NSString*)sign
                      param4:(NSString*)memoryFrom param5:(NSString*)memoryTo
                      param6:(int)limit param7:(BOOL)refine
{
    if (!self.engine) return -10;
    NSString* t = H5GGTypeUpper(type);
    int jj = H5GGJJForType(t);
    if (!jj) return -11;
    if (![value isKindOfClass:NSString.class] || H5GGTrim(value).length == 0) return -12;
    NSString* sg = H5GGTrim(sign);
    if (!sg.length) sg = @"=";
    NSString* v = H5GGTrim(value);
    BOOL hasRange = ([v rangeOfString:@"~"].location != NSNotFound || [v rangeOfString:@"～"].location != NSNotFound);
    if (hasRange && ![sg isEqualToString:@"="]) return -13;
    if (!hasRange && !([sg isEqualToString:@"="] || [sg isEqualToString:@"!="] || [sg isEqualToString:@"<"] ||
                       [sg isEqualToString:@"<="] || [sg isEqualToString:@">"] || [sg isEqualToString:@">="])) return -14;

    NSString* query = v;
    if (!hasRange && ![sg isEqualToString:@"="]) {
        NSString* lo = nil, *hi = nil;
        if (!H5GGTypeBounds(t, &lo, &hi)) return -15;
        if ([sg isEqualToString:@"<"] || [sg isEqualToString:@"<="]) query = [NSString stringWithFormat:@"%@~%@", lo, v];
        else if ([sg isEqualToString:@">"] || [sg isEqualToString:@">="]) query = [NSString stringWithFormat:@"%@~%@", v, hi];
        else /* != */ query = [NSString stringWithFormat:@"%@~%@", lo, hi];
    }

    uint8_t buf[16] = {0};
    int parsedJJ = 0;
    if (!H5GGParsePatternBytes(query, t, buf, &parsedJJ) || parsedJJ != jj) return -16;

    AddrRange range = [self resolvedRange:memoryFrom to:memoryTo];
    @try {
        if (refine && self.firstSearchDone) self.engine->JJRefineMemory(range, buf, jj);
        else self.engine->JJScanMemory(range, buf, jj);
    } @catch (...) {
        return -17;
    }
    self.firstSearchDone = YES;
    self.lastSearchType = t;

    if (!hasRange && ![sg isEqualToString:@"="]) {
        // Enforce strict / non-equality semantics on the candidate set.
        int r = [self filterResults:v type:t sign:sg];
        if (r < 0) return -18;
    }
    if (limit > 0 && self.engine->getResultsCount() > (size_t)limit) {
        [self truncateResults:limit];
    }
    return (int)self.engine->getResultsCount();
}

// -1: invalid args, else remaining count
-(int)filterResults:(NSString*)value type:(NSString*)type sign:(NSString*)sign
{
    if (!self.engine) return -1;
    NSString* t = H5GGTypeUpper(type);
    int jj = H5GGJJForType(t);
    if (!jj) return -1;
    uint8_t target[8] = {0};
    if (!H5GGParseScalar(value, t, target)) return -1;
    NSString* sg = H5GGTrim(sign);
    if (!sg.length) sg = @"=";

    std::vector<JJResultItem> items = self.engine->getResultsVector(4000000, 0);
    std::vector<uint64_t> keepAddr;
    std::vector<int> keepTypes;
    keepAddr.reserve(items.size());
    keepTypes.reserve(items.size());
    int len = JJ_Search_Type_Len[jj];
    for (size_t i = 0; i < items.size(); i++) {
        uint64_t a = (uint64_t)items[i].address;
        uint8_t cur[8] = {0};
        if (!self.engine->JJReadBlock(cur, a, (size_t)len)) continue;
        int cmp = H5GGCompareBytes(cur, target, jj);
        if (H5GGSignMatches(cmp, sg)) {
            keepAddr.push_back(a);
            keepTypes.push_back(items[i].type ? items[i].type : jj);
        }
    }
    self.engine->JJSetResults(keepAddr.data(), keepTypes.data(), keepAddr.size());
    if (keepAddr.empty()) self.firstSearchDone = NO;
    return (int)keepAddr.size();
}

// ---------------------------------------------------------------------------
// Address-pattern search
// ---------------------------------------------------------------------------
-(int)searchAddress:(NSString*)pattern param2:(NSString*)memoryFrom param3:(NSString*)memoryTo
{
    if (!self.engine) return -1;
    std::vector<uint8_t> bytes, mask;
    if (!H5GGParsePattern(pattern, bytes, mask)) return -2;
    for (size_t i = 0; i < mask.size(); i++) {
        if (mask[i] != 0xFF) return -3;   // wildcard new search unsupported (use refineAddress)
    }
    AddrRange range = [self resolvedRange:memoryFrom to:memoryTo];
    @try {
        self.engine->JJScanString(range, bytes.data(), bytes.size(), true);
    } @catch (...) {
        return -4;
    }
    self.firstSearchDone = YES;
    self.lastSearchType = @"I8";
    return (int)self.engine->getResultsCount();
}

-(int)refineAddress:(NSString*)pattern
{
    if (!self.engine) return -1;
    std::vector<uint8_t> bytes, mask;
    if (!H5GGParsePattern(pattern, bytes, mask)) return -2;
    if (self.engine->getResultsCount() == 0) return -3;

    std::vector<JJResultItem> items = self.engine->getResultsVector(4000000, 0);
    std::vector<uint64_t> keepAddr;
    std::vector<int> keepTypes;
    keepAddr.reserve(items.size());
    keepTypes.reserve(items.size());
    uint8_t tmp[64];
    for (size_t i = 0; i < items.size(); i++) {
        uint64_t a = (uint64_t)items[i].address;
        if (!self.engine->JJReadBlock(tmp, a, bytes.size())) continue;
        BOOL ok = YES;
        for (size_t k = 0; k < bytes.size(); k++) {
            if (mask[k] && ((tmp[k] ^ bytes[k]) & mask[k])) { ok = NO; break; }
        }
        if (ok) {
            keepAddr.push_back(a);
            keepTypes.push_back(items[i].type ? items[i].type : JJ_Search_Type_UByte);
        }
    }
    self.engine->JJSetResults(keepAddr.data(), keepTypes.data(), keepAddr.size());
    if (keepAddr.empty()) self.firstSearchDone = NO;
    return (int)keepAddr.size();
}

// ---------------------------------------------------------------------------
// Fuzzy search (snapshot current result set)
// ---------------------------------------------------------------------------
-(int)startFuzzy:(NSString*)type
{
    if (!self.engine) return -1;
    NSString* src = type;
    if (!src.length) src = self.lastSearchType;
    int jj = H5GGJJForType(src);
    if (!jj) return -2;
    gH5GGFuzzySnap.clear();
    gH5GGFuzzyType = jj;
    gH5GGFuzzyPid = self.targetpid;

    std::vector<JJResultItem> items = self.engine->getResultsVector(4000000, 0);
    int len = JJ_Search_Type_Len[jj];
    for (size_t i = 0; i < items.size(); i++) {
        uint64_t a = (uint64_t)items[i].address;
        uint8_t buf[8] = {0};
        if (!self.engine->JJReadBlock(buf, a, (size_t)len)) continue;
        uint64_t raw = 0;
        memcpy(&raw, buf, (size_t)len);
        gH5GGFuzzySnap[a] = raw;
    }
    return (int)gH5GGFuzzySnap.size();
}

-(int)searchFuzzy:(double)difference param2:(NSString*)sign
{
    if (!self.engine) return -1;
    if (gH5GGFuzzySnap.empty() || gH5GGFuzzyType <= 0) return -2;
    if (gH5GGFuzzyPid != self.targetpid) return -3;
    if (difference < 0 || isnan(difference) || isinf(difference)) return -4;
    NSString* sg = H5GGTrim(sign);
    if (!sg.length) sg = @"=";
    if (!([sg isEqualToString:@"="] || [sg isEqualToString:@"!="] || [sg isEqualToString:@"<"] || [sg isEqualToString:@">"])) return -5;

    int len = JJ_Search_Type_Len[gH5GGFuzzyType];
    std::vector<uint64_t> keepAddr;
    std::vector<int> keepTypes;
    std::vector<uint64_t> drop;
    for (std::unordered_map<uint64_t, uint64_t>::iterator it = gH5GGFuzzySnap.begin();
         it != gH5GGFuzzySnap.end(); ++it) {
        uint64_t a = it->first;
        uint8_t oldBuf[8] = {0}, newBuf[8] = {0};
        memcpy(oldBuf, &it->second, (size_t)len);
        if (!self.engine->JJReadBlock(newBuf, a, (size_t)len)) { drop.push_back(a); continue; }
        double oldV = H5GGValueAsDouble(oldBuf, gH5GGFuzzyType);
        double newV = H5GGValueAsDouble(newBuf, gH5GGFuzzyType);
        double delta = newV - oldV;
        BOOL hit = NO;
        if ([sg isEqualToString:@"="]) hit = fabs(delta) <= difference;
        else if ([sg isEqualToString:@"!="]) hit = fabs(delta) > difference;
        else if ([sg isEqualToString:@"<"]) hit = delta < -difference;
        else if ([sg isEqualToString:@">"]) hit = delta > difference;
        if (hit) {
            keepAddr.push_back(a);
            keepTypes.push_back(gH5GGFuzzyType);
            uint64_t raw = 0;
            memcpy(&raw, newBuf, (size_t)len);
            it->second = raw;
        } else {
            drop.push_back(a);
        }
    }
    for (size_t i = 0; i < drop.size(); i++) gH5GGFuzzySnap.erase(drop[i]);
    self.engine->JJSetResults(keepAddr.data(), keepTypes.data(), keepAddr.size());
    self.firstSearchDone = !keepAddr.empty();
    self.lastSearchType = H5GGTypeForJJ(gH5GGFuzzyType);
    return (int)keepAddr.size();
}

-(int)searchPointer:(int)maxOffset
{
    if (!self.engine) return -1;
    if (maxOffset < 0) maxOffset = 0;
    if (maxOffset > 0x100000) maxOffset = 0x100000;
    std::vector<JJResultItem> items = self.engine->getResultsVector(20000, 0);
    if (items.empty()) return -2;
    std::vector<uint64_t> targets;
    targets.reserve(items.size());
    for (size_t i = 0; i < items.size(); i++) targets.push_back((uint64_t)items[i].address);

    JJPointerScanner scanner(self.engine->TaskPort());
    std::vector<std::pair<uint64_t, uint64_t> > regions;
    AddrRange all = {0, 0x7FFFFFFFFFFFFFFFULL};
    scanner.collectRegions(all, regions, true);
    std::vector<JJPointerHit> hits;
    scanner.scan(targets, maxOffset, hits, 200000, regions, NULL);
    std::vector<uint64_t> addrs;
    std::vector<int> types;
    addrs.reserve(hits.size());
    types.reserve(hits.size());
    for (size_t i = 0; i < hits.size(); i++) {
        addrs.push_back(hits[i].where);
        types.push_back(JJ_Search_Type_SLong);
    }
    self.engine->JJSetResults(addrs.data(), types.data(), addrs.size());
    self.firstSearchDone = !addrs.empty();
    self.lastSearchType = @"I64";
    return (int)addrs.size();
}

// ---------------------------------------------------------------------------
// Result set editing
// ---------------------------------------------------------------------------
-(int)loadResults:(NSArray*)items
{
    if (!self.engine || ![items isKindOfClass:NSArray.class]) return -1;
    std::vector<uint64_t> addrs;
    std::vector<int> types;
    addrs.reserve(items.count);
    types.reserve(items.count);
    BOOL anyStr = NO;
    for (id obj in items) {
        if (![obj isKindOfClass:NSDictionary.class]) continue;
        NSDictionary* d = obj;
        id addrObj = d[@"address"];
        if (!addrObj) continue;
        uint64_t addr = 0;
        if (![addrObj isKindOfClass:NSString.class] || !H5GGParseAddressString(addrObj, &addr)) {
            if ([addrObj isKindOfClass:NSNumber.class]) addr = [addrObj unsignedLongLongValue];
            else continue;
        }
        if (!addr) continue;
        NSString* type = d[@"type"] ?: d[@"flags"] ?: self.lastSearchType;
        if ([type isKindOfClass:NSString.class] && [type.uppercaseString isEqualToString:@"STR"]) {
            anyStr = YES;
            addrs.push_back(addr);
            types.push_back(0);
            continue;
        }
        int jj = H5GGJJForType([type isKindOfClass:NSString.class] ? type : @"");
        if (!jj) jj = JJ_Search_Type_SInt;
        addrs.push_back(addr);
        types.push_back(jj);
    }
    self.engine->JJSetResults(addrs.data(), types.data(), addrs.size());
    self.firstSearchDone = !addrs.empty();
    if (anyStr) self.lastSearchType = @"STR";
    return (int)addrs.size();
}

-(int)removeResults:(NSArray*)items
{
    if (!self.engine || ![items isKindOfClass:NSArray.class]) return -1;
    size_t before = self.engine->getResultsCount();
    if (!before) return 0;
    std::vector<JJResultItem> all = self.engine->getResultsVector((int)before, 0);

    // Normalize removal targets: NSNumber => 0-based index; NSString => address; NSDictionary => address.
    std::unordered_map<uint64_t, bool> wantAddr;
    std::unordered_map<int, bool> wantIndex;
    for (id obj in items) {
        if ([obj isKindOfClass:NSNumber.class]) {
            int idx = [obj intValue];
            if (idx >= 0) wantIndex[idx] = true;
        } else if ([obj isKindOfClass:NSString.class]) {
            uint64_t a = 0;
            if (H5GGParseAddressString(obj, &a)) wantAddr[a] = true;
        } else if ([obj isKindOfClass:NSDictionary.class]) {
            id a = ((NSDictionary*)obj)[@"address"];
            uint64_t addr = 0;
            if ([a isKindOfClass:NSString.class] && H5GGParseAddressString(a, &addr)) wantAddr[addr] = true;
            else if ([a isKindOfClass:NSNumber.class]) { addr = [a unsignedLongLongValue]; wantAddr[addr] = true; }
        }
    }
    std::vector<uint64_t> keepAddr;
    std::vector<int> keepTypes;
    keepAddr.reserve(all.size());
    keepTypes.reserve(all.size());
    for (size_t i = 0; i < all.size(); i++) {
        uint64_t a = (uint64_t)all[i].address;
        if (wantIndex.find((int)i) != wantIndex.end()) continue;
        if (wantAddr.find(a) != wantAddr.end()) continue;
        keepAddr.push_back(a);
        keepTypes.push_back(all[i].type ? all[i].type : JJ_Search_Type_SInt);
    }
    self.engine->JJSetResults(keepAddr.data(), keepTypes.data(), keepAddr.size());
    self.firstSearchDone = !keepAddr.empty();
    return (int)(before - keepAddr.size());
}

-(int)truncateResults:(int)count
{
    if (!self.engine) return -1;
    if (count < 0) return -1;
    size_t total = self.engine->getResultsCount();
    if ((size_t)count >= total) return (int)total;
    std::vector<JJResultItem> all = self.engine->getResultsVector((int)total, 0);
    std::vector<uint64_t> keepAddr;
    std::vector<int> keepTypes;
    keepAddr.reserve(count);
    keepTypes.reserve(count);
    for (int i = 0; i < count && i < (int)all.size(); i++) {
        keepAddr.push_back((uint64_t)all[i].address);
        keepTypes.push_back(all[i].type ? all[i].type : JJ_Search_Type_SInt);
    }
    self.engine->JJSetResults(keepAddr.data(), keepTypes.data(), keepAddr.size());
    self.firstSearchDone = !keepAddr.empty();
    return (int)keepAddr.size();
}

// Filtered getResults (address / value / type / fractional filters)
-(NSArray*)getResultsFiltered:(int)maxCount skip:(int)skipCount
                    addressMin:(NSString*)addrMinS addressMax:(NSString*)addrMaxS
                      valueMin:(NSString*)valueMinS valueMax:(NSString*)valueMaxS
                          type:(NSString*)typeFilter fractional:(BOOL)fractional
{
    NSMutableArray* out = [NSMutableArray array];
    if (!self.engine) return out;
    size_t total = self.engine->getResultsCount();
    if (!total) return out;
    if (skipCount < 0) skipCount = 0;
    if (skipCount >= (int)total) return out;

    uint64_t addrMin = 0, addrMax = 0;
    BOOL hasAddrMin = addrMinS.length && H5GGParseAddressString(addrMinS, &addrMin);
    BOOL hasAddrMax = addrMaxS.length && H5GGParseAddressString(addrMaxS, &addrMax);
    double valMin = 0, valMax = 0;
    BOOL hasValMin = valueMinS.length != 0;
    BOOL hasValMax = valueMaxS.length != 0;
    if (hasValMin) { valMin = [valueMinS doubleValue]; }
    if (hasValMax) { valMax = [valueMaxS doubleValue]; }

    NSString* ft = H5GGTypeUpper(typeFilter);
    int filterJJ = 0;
    BOOL filterSTR = [ft isEqualToString:@"STR"];
    if (ft.length && !filterSTR) {
        filterJJ = H5GGJJForType(ft);
        if (!filterJJ) return out;
    }

    std::vector<JJResultItem> items = self.engine->getResultsVector((int)total, 0);
    int matched = 0, emitted = 0;
    for (size_t i = 0; i < items.size(); i++) {
        int jj = items[i].type;
        if (!jj) {
            jj = H5GGJJForType(self.lastSearchType);
        }
        BOOL isStr = (items[i].type == 0 && [self.lastSearchType isEqualToString:@"STR"]);
        if (filterSTR && !isStr) continue;
        if (filterJJ && (isStr || jj != filterJJ)) continue;

        uint64_t addr = (uint64_t)items[i].address;
        if (hasAddrMin && addr < addrMin) continue;
        if (hasAddrMax && addrMax && addr > addrMax) continue;

        UInt8 buf[8] = {0};
        NSString* valueStr = @"";
        int outJJ = jj;
        if (isStr) {
            char sbuf[256] = {0};
            size_t n = self.engine->JJReadString(sbuf, addr, 64);
            valueStr = n ? ([[NSString alloc] initWithBytes:sbuf length:n encoding:NSUTF8StringEncoding] ?: @"") : @"";
        } else {
            if (!jj) continue;
            if (!self.engine->JJReadMemory(buf, addr, jj)) continue;
            if (hasValMin || hasValMax || fractional) {
                double v = H5GGValueAsDouble(buf, jj);
                if (hasValMin && v < valMin) continue;
                if (hasValMax && v > valMax) continue;
                if (fractional) {
                    if (jj != JJ_Search_Type_Float && jj != JJ_Search_Type_Double) continue;
                    if (v == floor(v)) continue;
                }
            }
            valueStr = [self formartValue:buf byType:H5GGTypeForJJ(jj)] ?: @"";
        }

        matched++;
        if (matched <= skipCount) continue;
        if (maxCount > 0 && emitted >= maxCount) break;
        [out addObject:@{
            @"address": [NSString stringWithFormat:@"0x%llX", addr],
            @"value": valueStr ?: @"",
            @"type": isStr ? @"STR" : H5GGTypeForJJ(outJJ),
        }];
        emitted++;
    }
    return out;
}

// ---------------------------------------------------------------------------
// Process / target info
// ---------------------------------------------------------------------------
-(NSDictionary*)getTargetInfo
{
    pid_t pid = self.targetpid;
    NSMutableDictionary* d = [NSMutableDictionary dictionary];
    d[@"pid"] = @(pid);
    d[@"x64"] = @YES;
    d[@"pointerSize"] = @8;
    d[@"arch"] = @"arm64";

    char pathBuf[PATH_MAX] = {0};
    NSString* path = @"";
    if (pid > 0 && proc_pidpath(pid, pathBuf, sizeof(pathBuf)) > 0) {
        path = [NSString stringWithUTF8String:pathBuf] ?: @"";
    }
    NSString* name = path.lastPathComponent ?: @"";
    NSString* bundleId = @"";
    NSString* versionName = @"";
    NSString* build = @"";

    if (pid == getpid()) {
        NSBundle* b = [NSBundle mainBundle];
        if (!name.length) name = b.infoDictionary[@"CFBundleName"] ?: b.bundlePath.lastPathComponent;
        bundleId = b.bundleIdentifier ?: @"";
        versionName = b.infoDictionary[@"CFBundleShortVersionString"] ?: @"";
        build = b.infoDictionary[@"CFBundleVersion"] ?: @"";
    } else if (path.length) {
        NSString* bundlePath = path.stringByDeletingLastPathComponent;
        NSBundle* b = [NSBundle bundleWithPath:bundlePath];
        if (b) {
            bundleId = b.bundleIdentifier ?: @"";
            versionName = b.infoDictionary[@"CFBundleShortVersionString"] ?: @"";
            build = b.infoDictionary[@"CFBundleVersion"] ?: @"";
            if (!name.length) name = b.infoDictionary[@"CFBundleName"] ?: bundlePath.lastPathComponent;
        }
    }
    if (!name.length) {
        NSArray* procs = getRunningProcess();
        for (NSDictionary* p in procs) {
            if ([p[@"pid"] intValue] == pid) { name = p[@"name"] ?: @""; break; }
        }
    }
    d[@"name"] = name.length ? name : @"unknown";
    d[@"processName"] = name.length ? name : @"unknown";
    d[@"packageName"] = bundleId;
    d[@"bundleId"] = bundleId;
    d[@"versionName"] = versionName;
    d[@"versionCode"] = build;
    d[@"executablePath"] = path;
    d[@"inProcess"] = @(pid == getpid());
    return d;
}

-(NSString*)getTargetPackage
{
    NSDictionary* info = [self getTargetInfo];
    return info[@"packageName"] ?: @"";
}

-(NSString*)getLocale
{
    return [NSLocale currentLocale].localeIdentifier ?: @"en_US";
}

-(void)sleep:(double)ms
{
    if (ms <= 0) return;
    [NSThread sleepForTimeInterval:(ms / 1000.0)];
}

-(void)copyText:(NSString*)text
{
    dispatch_async(dispatch_get_main_queue(), ^{
        UIPasteboard.generalPasteboard.string = text ?: @"";
    });
}

-(BOOL)isPackageInstalled:(NSString*)package
{
    if (![package isKindOfClass:NSString.class] || !package.length) return NO;
    NSDictionary* info = [self getTargetInfo];
    if ([info[@"packageName"] isEqualToString:package]) return YES;
    NSString* own = NSBundle.mainBundle.bundleIdentifier;
    if (own && [own isEqualToString:package]) return YES;
    Class wsClass = NSClassFromString(@"LSApplicationWorkspace");
    if (!wsClass) return NO;
    id ws = [wsClass performSelector:@selector(defaultWorkspace)];
    SEL sel = NSSelectorFromString(@"applicationIsInstalled:");
    if (ws && [ws respondsToSelector:sel]) {
        BOOL (*fn)(id, SEL, id) = (BOOL (*)(id, SEL, id))[ws methodForSelector:sel];
        if (fn) return fn(ws, sel, package);
    }
    return NO;
}

// ---------------------------------------------------------------------------
// Process pause / resume / kill
// ---------------------------------------------------------------------------
-(BOOL)isSameProcessTarget
{
    return (self.targetpid == getpid() || self.targetport == mach_task_self());
}

-(BOOL)processPause
{
    if (!self.targetport || [self isSameProcessTarget]) return NO;
    BOOL ok = task_suspend(self.targetport) == KERN_SUCCESS;
    if (ok) { gH5GGProcessPaused = YES; gH5GGPausedPid = self.targetpid; }
    return ok;
}

-(BOOL)processResume
{
    if (!self.targetport || [self isSameProcessTarget]) return NO;
    BOOL ok = task_resume(self.targetport) == KERN_SUCCESS;
    if (ok) { gH5GGProcessPaused = NO; gH5GGPausedPid = 0; }
    return ok;
}

-(BOOL)processToggle
{
    if (gH5GGProcessPaused && gH5GGPausedPid == self.targetpid) return [self processResume];
    return [self processPause];
}

-(BOOL)processKill
{
    if (self.targetpid <= 0 || self.targetpid == getpid()) return NO;
    return kill(self.targetpid, SIGKILL) == 0;
}

-(BOOL)isProcessPaused
{
    return gH5GGProcessPaused && gH5GGPausedPid == self.targetpid;
}

// ---------------------------------------------------------------------------
// Memory utilities
// ---------------------------------------------------------------------------
-(BOOL)copyMemory:(NSString*)from to:(NSString*)to bytes:(int)bytes
{
    if (!self.targetport || bytes <= 0 || bytes > (64 << 20)) return NO;
    uint64_t src = 0, dst = 0;
    if (!H5GGParseAddressString(from, &src) || !H5GGParseAddressString(to, &dst)) return NO;
    std::vector<uint8_t> buf((size_t)bytes);
    vm_size_t got = 0;
    kern_return_t kr = vm_read_overwrite(self.targetport, (vm_address_t)src, (vm_size_t)bytes,
                                         (vm_address_t)buf.data(), &got);
    if (kr != KERN_SUCCESS || got == 0) return NO;
    kr = vm_write(self.targetport, (vm_address_t)dst, (vm_offset_t)buf.data(), (mach_msg_type_number_t)got);
    return kr == KERN_SUCCESS;
}

-(NSString*)dumpMemory:(NSString*)from to:(NSString*)to dir:(NSString*)dir
{
    if (!self.targetport) return @"";
    uint64_t start = 0, end = 0;
    if (!H5GGParseAddressString(from, &start) || !H5GGParseAddressString(to, &end) || end <= start) return @"";
    uint64_t bytes = end - start;
    if (bytes == 0 || bytes > (256ULL << 20)) return @"";
    std::vector<uint8_t> buf((size_t)bytes);
    vm_size_t got = 0;
    kern_return_t kr = vm_read_overwrite(self.targetport, (vm_address_t)start, (vm_size_t)bytes,
                                         (vm_address_t)buf.data(), &got);
    if (kr != KERN_SUCCESS || got == 0) return @"";

    NSString* base = H5GGTrim(dir);
    if (!base.length) base = [NSString stringWithFormat:@"%@/Documents", NSHomeDirectory()];
    else if (!base.isAbsolutePath) base = [NSString stringWithFormat:@"%@/Documents/%@", NSHomeDirectory(), base];
    // Restrict writes to the app sandbox or /var/tmp (same as makeTweak).
    NSString* home = NSHomeDirectory();
    if (![base hasPrefix:home] && ![base hasPrefix:@"/var/tmp"] && ![base hasPrefix:@"/tmp"]) return @"";
    [[NSFileManager defaultManager] createDirectoryAtPath:base withIntermediateDirectories:YES attributes:nil error:nil];

    NSString* path = [base stringByAppendingPathComponent:
                      [NSString stringWithFormat:@"dump_0x%llX.bin", start]];
    NSData* data = [NSData dataWithBytes:buf.data() length:got];
    if (![data writeToFile:path atomically:YES]) return @"";
    return path;
}

-(NSString*)allocatePage:(int)mode address:(NSString*)address
{
    if (!self.targetport) return @"";
    uint64_t want = 0;
    if (address.length && !H5GGParseAddressString(address, &want)) return @"";
    vm_address_t addr = (vm_address_t)want;
    kern_return_t kr;
    if (addr) {
        kr = vm_allocate(self.targetport, &addr, 4096, 0);
    } else {
        kr = vm_allocate(self.targetport, &addr, 4096, VM_FLAGS_ANYWHERE);
    }
    if (kr != KERN_SUCCESS) return @"";
    vm_prot_t prot = VM_PROT_NONE;
    if (mode & 1) prot |= VM_PROT_READ;
    if (mode & 2) prot |= VM_PROT_WRITE;
    if (mode & 4) prot |= VM_PROT_EXECUTE;
    if (prot == VM_PROT_NONE && mode == 0) prot = VM_PROT_READ | VM_PROT_EXECUTE;
    vm_protect(self.targetport, addr, 4096, FALSE, prot);
    return [NSString stringWithFormat:@"0x%llX", (unsigned long long)addr];
}

// ---------------------------------------------------------------------------
// Saved-list freeze
// ---------------------------------------------------------------------------
-(void)freezeSetItems:(NSArray*)items
{
    if (!gH5GGFreezeLock) gH5GGFreezeLock = [[NSLock alloc] init];
    NSArray* copy = [items isKindOfClass:NSArray.class] ? [items copy] : @[];
    [gH5GGFreezeLock lock];
    gH5GGFreezeItems = copy.mutableCopy;
    gH5GGFreezeEngine = self;
    [gH5GGFreezeLock unlock];

    if (copy.count == 0) {
        H5GGFreezeStopTimer();
        return;
    }
    if (gH5GGFreezeTimer) return;

    dispatch_queue_t q = dispatch_queue_create("com.h5gg.freeze", DISPATCH_QUEUE_SERIAL);
    gH5GGFreezeTimer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, q);
    if (!gH5GGFreezeTimer) return;
    dispatch_source_set_timer(gH5GGFreezeTimer,
                              dispatch_time(DISPATCH_TIME_NOW, 0),
                              100ull * NSEC_PER_MSEC,
                              20ull * NSEC_PER_MSEC);
    __weak h5ggEngine* weakEngine = self;
    dispatch_source_set_event_handler(gH5GGFreezeTimer, ^{
        h5ggEngine* eng = weakEngine;
        if (!eng || !eng.engine) return;
        NSArray* snapshot = nil;
        [gH5GGFreezeLock lock];
        snapshot = [gH5GGFreezeItems copy];
        [gH5GGFreezeLock unlock];
        for (NSDictionary* it in snapshot) {
            NSString* addrS = it[@"address"];
            NSString* typeS = it[@"type"];
            NSString* valS = it[@"value"];
            uint64_t addr = 0;
            if (![addrS isKindOfClass:NSString.class] || !H5GGParseAddressString(addrS, &addr)) continue;
            int jj = H5GGJJForType(typeS);
            if (!jj) continue;
            uint8_t buf[8] = {0};
            if (!H5GGParseScalar(valS, typeS, buf)) continue;
            eng.engine->JJWriteMemory((void*)addr, buf, jj);
        }
    });
    dispatch_resume(gH5GGFreezeTimer);
}

-(void)freezeClear
{
    if (gH5GGFreezeLock) [gH5GGFreezeLock lock];
    gH5GGFreezeItems = nil;
    gH5GGFreezeEngine = nil;
    if (gH5GGFreezeLock) [gH5GGFreezeLock unlock];
    H5GGFreezeStopTimer();
}

@end
